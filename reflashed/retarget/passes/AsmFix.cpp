// Pass plugin "arm-asm-fix": replace the ARM inline assembly snippets AIR's player code uses with plain IR
// (see docs/NOTES.md, Session 63). Snippets not handled here are left alone (llc then reports them).
//   opt -load-pass-plugin=./AsmFix.so -passes=arm-asm-fix in.bc -o out.bc       (before freeze-layout)
#include "llvm/IR/PassManager.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/IntrinsicsWebAssembly.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/Utils/Local.h"
#include "llvm/Analysis/ConstantFolding.h"
#include <map>
#include <set>
#include "A64Graft.h"
#include <string>
using namespace llvm;

namespace {
// drop whitespace so tabs/spaces in the snippets don't matter
static std::string squash(StringRef s) {
  std::string o;
  for (char c : s) {
    if (c != ' ' && c != '\t' && c != '\n') {
      o += c;
    }
  }
  return o;
}

struct AsmFix : PassInfoMixin<AsmFix> {
  std::map<std::string, unsigned> fixed, left;

  // build a struct return value from its fields
  static Value *pack(IRBuilder<> &B, Type *T, ArrayRef<Value *> F) {
    Value *R = PoisonValue::get(T);
    for (unsigned i = 0; i < F.size(); i++) {
      R = B.CreateInsertValue(R, F[i], i);
    }
    return R;
  }

  // one llvm.arm.neon.* call -> equivalent IR (nullptr: not handled)
  static Value *lowerNeon(CallInst *C) {
    StringRef n = C->getCalledFunction()->getName().drop_front(strlen("llvm.arm.neon."));
    StringRef op = n.split('.').first;
    IRBuilder<> B(C);
    Type *RT = C->getType();
    auto arg = [&](unsigned i) { return C->getArgOperand(i); };
    auto alignOf = [&](unsigned i) -> Align {
      if (auto *K = dyn_cast<ConstantInt>(arg(i))) {
        if (K->getZExtValue()) {
          return Align(K->getZExtValue());
        }
      }
      return Align(1);
    };
    if (op == "vld1") {
      return B.CreateAlignedLoad(RT, arg(0), alignOf(1));
    }
    if (op == "vst1") {
      B.CreateAlignedStore(arg(1), arg(0), alignOf(2));
      return UndefValue::get(RT);
    }
    auto bin = [&](Intrinsic::ID id) { return B.CreateBinaryIntrinsic(id, arg(0), arg(1)); };
    bool fp = RT->isVectorTy() && cast<VectorType>(RT)->getElementType()->isFloatingPointTy();
    if (op == "vmaxs") {
      return fp ? bin(Intrinsic::maximum) : bin(Intrinsic::smax);
    }
    if (op == "vmins") {
      return fp ? bin(Intrinsic::minimum) : bin(Intrinsic::smin);
    }
    if (op == "vmaxu") {
      return bin(Intrinsic::umax);
    }
    if (op == "vminu") {
      return bin(Intrinsic::umin);
    }
    if (op == "vmulls" || op == "vmullu") {  // widening multiply
      bool s = op == "vmulls";
      Value *a = s ? B.CreateSExt(arg(0), RT) : B.CreateZExt(arg(0), RT),
            *b = s ? B.CreateSExt(arg(1), RT) : B.CreateZExt(arg(1), RT);
      return B.CreateMul(a, b);
    }
    if (op == "vqdmulh") {  // saturating doubling multiply, high half: min((a*b) >> (bits-1), max)
      auto *VT = cast<VectorType>(RT);
      unsigned bits = VT->getScalarSizeInBits();
      if (bits == 16 && cast<FixedVectorType>(VT)->getNumElements() == 8) {
        // 8 x i16: two 4 x i32 halves (i32x4.extmul) shifted, then i16x8.narrow_i32x4_s, which saturates
        auto *V4 = FixedVectorType::get(B.getInt32Ty(), 4);
        auto half = [&](Value *v, bool hi) {
          SmallVector<int, 4> m;
          for (int i = 0; i < 4; i++) {
            m.push_back(hi ? 4 + i : i);
          }
          return B.CreateSExt(B.CreateShuffleVector(v, v, m), V4);
        };
        Value *lo = B.CreateAShr(B.CreateMul(half(arg(0), false), half(arg(1), false)),
                                 ConstantInt::get(V4, 15));
        Value *hi = B.CreateAShr(B.CreateMul(half(arg(0), true), half(arg(1), true)),
                                 ConstantInt::get(V4, 15));
        return B.CreateIntrinsic(Intrinsic::wasm_narrow_signed, {RT, V4}, {lo, hi});
      }
      Type *W = VectorType::get(B.getIntNTy(bits * 2), VT->getElementCount());
      Value *p = B.CreateMul(B.CreateSExt(arg(0), W), B.CreateSExt(arg(1), W));
      Value *h = B.CreateAShr(p, ConstantInt::get(W, bits - 1));
      h = B.CreateBinaryIntrinsic(Intrinsic::smin, h, ConstantInt::get(W, (1ull << (bits - 1)) - 1));
      return B.CreateTrunc(h, RT);
    }
    if (op == "vpadd") {  // pairwise add: [a0+a1, ..., b0+b1, ...]
      auto *VT = cast<FixedVectorType>(RT);
      unsigned k = VT->getNumElements();
      SmallVector<int, 16> ev, od;
      for (unsigned i = 0; i < k; i++) {
        ev.push_back(2 * i);
        od.push_back(2 * i + 1);
      }
      Value *e = B.CreateShuffleVector(arg(0), arg(1), ev), *o = B.CreateShuffleVector(arg(0), arg(1), od);
      return fp ? B.CreateFAdd(e, o) : B.CreateAdd(e, o);
    }
    if (op == "vrecpe" && fp) {
      return B.CreateFDiv(ConstantFP::get(RT, 1.0), arg(0));
    }
    if (op == "vrsqrte" && fp) {
      return B.CreateFDiv(ConstantFP::get(RT, 1.0), B.CreateUnaryIntrinsic(Intrinsic::sqrt, arg(0)));
    }
    // per-lane shift by a signed amount: left when >= 0, right otherwise
    if (op == "vshifts" || op == "vshiftu") {
      auto *VT = cast<VectorType>(RT);
      unsigned bits = VT->getScalarSizeInBits();
      Value *a = arg(0), *s = arg(1);
      // NEON uses the low byte
      Value *s8 = B.CreateSExt(B.CreateTrunc(s, VectorType::get(B.getInt8Ty(), VT->getElementCount())), RT);
      Value *neg = B.CreateICmpSLT(s8, ConstantInt::get(RT, 0));
      // (negative: huge, unused)
      Value *ls = B.CreateBinaryIntrinsic(Intrinsic::umin, s8, ConstantInt::get(RT, bits));
      Value *l = B.CreateSelect(
          B.CreateICmpUGE(ls, ConstantInt::get(RT, bits)), ConstantInt::get(RT, 0),
          B.CreateShl(a, B.CreateBinaryIntrinsic(Intrinsic::umin, ls, ConstantInt::get(RT, bits - 1))));
      Value *rs = B.CreateBinaryIntrinsic(Intrinsic::umin, B.CreateNeg(s8), ConstantInt::get(RT, bits - 1));
      Value *r = op == "vshifts"
                     ? B.CreateAShr(a, rs)
                     : B.CreateSelect(B.CreateICmpUGE(B.CreateNeg(s8), ConstantInt::get(RT, bits)),
                                      ConstantInt::get(RT, 0), B.CreateLShr(a, rs));
      return B.CreateSelect(neg, r, l);
    }
    if (op == "vrshiftn") {  // rounding shift right (by -shift, a constant splat) and narrow
      auto *SV = dyn_cast<Constant>(arg(1));
      if (!SV || !SV->getSplatValue()) {
        return nullptr;
      }
      int64_t sh = -cast<ConstantInt>(SV->getSplatValue())->getSExtValue();
      if (sh <= 0) {
        return nullptr;
      }
      Type *WT = arg(0)->getType();
      Value *r = B.CreateAShr(B.CreateAdd(arg(0), ConstantInt::get(WT, 1ull << (sh - 1))),
                              ConstantInt::get(WT, sh));
      return B.CreateTrunc(r, RT);
    }
    return nullptr;
  }

  // whether lowerNeon handles this llvm.arm.* call (names only: it must not build anything)
  static bool neonOK(CallInst *C) {
    StringRef n = C->getCalledFunction()->getName();
    if (!n.consume_front("llvm.arm.neon.")) {
      return false;
    }
    StringRef op = n.split('.').first;
    Type *RT = C->getType();
    bool fp = RT->isVectorTy() && cast<VectorType>(RT)->getElementType()->isFloatingPointTy();
    if (op == "vrecpe" || op == "vrsqrte") {
      return fp;
    }
    if (op == "vrshiftn") {
      auto *SV = dyn_cast<Constant>(C->getArgOperand(1));
      return SV && SV->getSplatValue() && cast<ConstantInt>(SV->getSplatValue())->getSExtValue() < 0;
    }
    static const char *ok[] = {"vld1",   "vst1",    "vmaxs", "vmins",   "vmaxu",   "vminu", "vmulls",
                               "vmullu", "vqdmulh", "vpadd", "vshifts", "vshiftu", nullptr};
    for (int i = 0; ok[i]; i++) {
      if (op == ok[i]) {
        return true;
      }
    }
    return false;
  }

  bool fix(CallInst *C) {
    auto *IA = cast<InlineAsm>(C->getCalledOperand());
    std::string s = squash(IA->getAsmString());
    IRBuilder<> B(C);
    Type *I32 = B.getInt32Ty(), *I64 = B.getInt64Ty();
    Module *M = C->getModule();
    Value *R = nullptr;
    if (s == "ftosis$0,$0fmrs$1,$0") {
      // VFP float -> int with the default round-to-nearest mode; saturating, NaN -> 0
      Value *x = C->getArgOperand(0);
      Value *r = B.CreateIntrinsic(Intrinsic::rint, {x->getType()}, {x});
      Value *i = B.CreateIntrinsic(Intrinsic::fptosi_sat, {I32, x->getType()}, {r});
      R = pack(B, C->getType(), {x, i});
    } else if (s == "smull$0,$1,$2,$3movs$0,$0,lsr#16adc$0,$0,$1,lsl#16") {
      // 16.16 fixed-point multiply, rounded: ((a*b) >> 16) + bit 15
      Value *p = B.CreateMul(B.CreateSExt(C->getArgOperand(0), I64), B.CreateSExt(C->getArgOperand(1), I64));
      Value *r = B.CreateAdd(B.CreateAShr(p, 16), B.CreateAnd(B.CreateLShr(p, 15), 1));
      R = pack(B, C->getType(), {B.CreateTrunc(r, I32), B.CreateTrunc(B.CreateAShr(p, 32), I32)});
    } else if (s == "mov$0,sp") {
      // the stack pointer: on wasm, the shadow stack pointer (where avmplus's stack-overflow limit is
      // measured)
      Value *sp = B.CreateIntrinsic(Intrinsic::stacksave, {B.getPtrTy()}, {});
      R = B.CreatePtrToInt(sp, C->getType());
    } else if (s == "vmov.f32s0,s0") {
      C->eraseFromParent();
      return true;
    } else if (s == "pkhbtr2,$1,$1,lsl#8pkhtbr3,$1,$1,asr#8uxtb16r2,r2uxtb16r3,r3,ror#8stmia$0!,{r2,r3}" ||
               s == "pkhbtr3,$1,$1,lsl#8pkhtbr4,$1,$1,asr#8uxtb16r3,r3uxtb16r4,r4,ror#8stmia$0,{r3,r4}") {
      // expand a 32-bit pixel b0 b1 b2 b3 into two words (b0 | b1<<16, b2 | b3<<16) at the pointer
      bool wb = s.find("$0!") != std::string::npos;
      // "=r,r,0": args (pixel, ptr); "=r,=r,0,1": args (ptr, pixel)
      Value *ptr = wb ? C->getArgOperand(1) : C->getArgOperand(0),
            *x = wb ? C->getArgOperand(0) : C->getArgOperand(1);
      Value *lo = B.CreateOr(B.CreateAnd(x, 0xff), B.CreateShl(B.CreateAnd(B.CreateLShr(x, 8), 0xff), 16));
      Value *hi = B.CreateOr(B.CreateAnd(B.CreateLShr(x, 16), 0xff), B.CreateShl(B.CreateLShr(x, 24), 16));
      B.CreateStore(lo, ptr);
      B.CreateStore(hi, B.CreateConstGEP1_32(B.getInt8Ty(), ptr, 4));
      Value *np = wb ? B.CreateConstGEP1_32(B.getInt8Ty(), ptr, 8) : ptr;
      if (C->getType()->isStructTy()) {
        R = pack(B, C->getType(), {np, x});
      } else {
        R = np;
      }
    } else if (s == "fldss0,[$0,#0]fldss1,[$0,#4]fsitoss0,s0fsitoss1,s1fmulss0,s0,s0fmacss0,s1,s1fsqrtss0,"
                    "s0ftosizss0,s0fmrs$1,s0") {
      // integer length of an int vector at ptr: (int)sqrtf(x*x + y*y), truncated
      Value *ptr = C->getArgOperand(0);
      Type *F = B.getFloatTy();
      Value *x = B.CreateSIToFP(B.CreateLoad(I32, ptr), F),
            *y = B.CreateSIToFP(B.CreateLoad(I32, B.CreateConstGEP1_32(B.getInt8Ty(), ptr, 4)), F);
      Value *q = B.CreateIntrinsic(Intrinsic::sqrt, {F},
                                   {B.CreateFAdd(B.CreateFMul(x, x), B.CreateFMul(y, y))});
      Value *i = B.CreateIntrinsic(Intrinsic::fptosi_sat, {I32, F}, {q});
      R = pack(B, C->getType(), {ptr, i});
    } else {
      return false;
    }
    (void)M;
    C->replaceAllUsesWith(R);
    C->eraseFromParent();
    return true;
  }

  PreservedAnalyses run(Module &M, ModuleAnalysisManager &) {
    // A few AIR modules were built at -O0: optnone would make later passes (lowerinvoke) skip them.
    for (Function &F : M) {
      if (F.hasFnAttribute(Attribute::OptimizeNone)) {
        F.removeFnAttr(Attribute::OptimizeNone);
      }
    }
    // NEON paths are chosen at run time by the gUseNEON flag (raster.cpp sets it on ARM). In a function whose
    // NEON path has inline asm with no port, or an ARM intrinsic lowerNeon does not handle, the flag is
    // pinned to 0 and the branches folded, so the plain C path is what runs there. Elsewhere (AIR_NEON=1) the
    // flag stays, starting on: the NEON path, lowered to wasm SIMD128, runs. Without AIR_NEON every function
    // is pinned (the C paths only).
    if (GlobalVariable *G = M.getGlobalVariable("gUseNEON")) {
      bool keep = getenv("AIR_NEON") && *getenv("AIR_NEON") == '1';
      std::set<Function *> pin;
      if (keep) {
        std::vector<CallInst *> asms;
        for (Function &F : M) {
          for (BasicBlock &BB : F) {
            for (Instruction &I : BB) {
              if (auto *C = dyn_cast<CallInst>(&I)) {
                if (isa<InlineAsm>(C->getCalledOperand())) {
                  asms.push_back(C);
                }
              }
            }
          }
        }
        // functions with asm that has no port (they become traps or arm64 grafts)
        std::set<Function *> bad;
        for (CallInst *C : asms) {
          Function *F = C->getFunction();
          if (!fix(C)) {
            pin.insert(F);
            bad.insert(F);
          }
        }
        // and the routines that exist only as ARM assembly (AIR_ASMONLY list, or a *_NEON / *_Neon
        // declaration)
        std::set<std::string> asmonly;
        if (const char *ao = getenv("AIR_ASMONLY")) {
          if (auto buf = MemoryBuffer::getFile(ao)) {
            SmallVector<StringRef, 64> ls;
            (*buf)->getBuffer().split(ls, '\n', -1, false);
            for (StringRef l : ls) {
              if (!l.trim().empty()) {
                asmonly.insert(l.trim().str());
              }
            }
          }
        }
        for (Function &F : M) {
          if (F.isDeclaration() && !F.isIntrinsic() &&
              (asmonly.count(F.getName().str()) || F.getName().contains("_NEON") ||
               F.getName().contains("_Neon"))) {
            bad.insert(&F);
          }
        }
        // their callers' NEON paths
        for (Function &F : M) {
          for (BasicBlock &BB : F) {
            for (Instruction &I : BB) {
              if (auto *C = dyn_cast<CallInst>(&I)) {
                if (Function *Cal = C->getCalledFunction()) {
                  if (bad.count(Cal)) {
                    pin.insert(&F);
                  }
                }
              }
            }
          }
        }
        for (Function &F : M) {
          for (BasicBlock &BB : F) {
            for (Instruction &I : BB) {
              if (auto *C = dyn_cast<CallInst>(&I)) {
                if (Function *Cal = C->getCalledFunction()) {
                  if (Cal->getName().starts_with("llvm.arm.") && !neonOK(C)) {
                    pin.insert(&F);
                  }
                }
              }
            }
          }
        }
        if (G->hasInitializer()) {
          G->setInitializer(ConstantInt::get(G->getValueType(), 1));
        }
      }
      std::vector<Instruction *> dead;
      for (User *U : G->users()) {
        auto *I = dyn_cast<Instruction>(U);
        if (!I) {
          continue;
        }
        if (keep && !pin.count(I->getFunction())) {
          continue;
        }
        if (auto *L = dyn_cast<LoadInst>(I)) {
          L->replaceAllUsesWith(ConstantInt::get(L->getType(), 0));
          dead.push_back(L);
        } else if (isa<StoreInst>(I)) {
          dead.push_back(I);
        }
      }
      for (Instruction *I : dead) {
        I->eraseFromParent();
      }
      for (Function &F : M) {
        if (F.isDeclaration() || (keep && !pin.count(&F))) {
          continue;
        }
        bool ch = true;
        while (ch) {
          ch = false;
          for (BasicBlock &BB : F) {
            if (auto *Br = dyn_cast<BranchInst>(BB.getTerminator())) {
              if (Br->isConditional()) {
                if (auto *Cmp = dyn_cast<ICmpInst>(Br->getCondition())) {
                  if (auto *A = dyn_cast<Constant>(Cmp->getOperand(0))) {
                    if (auto *Bc = dyn_cast<Constant>(Cmp->getOperand(1))) {
                      if (Constant *C = ConstantFoldCompareInstOperands(Cmp->getPredicate(), A, Bc,
                                                                        M.getDataLayout())) {
                        Br->setCondition(C);
                        ch = true;
                      }
                    }
                  }
                }
              }
            }
            ch |= ConstantFoldTerminator(&BB);
          }
          ch |= removeUnreachableBlocks(F);
        }
      }
    }
    std::vector<CallInst *> calls;
    for (Function &F : M) {
      for (BasicBlock &BB : F) {
        for (Instruction &I : BB) {
          if (auto *C = dyn_cast<CallInst>(&I)) {
            if (isa<InlineAsm>(C->getCalledOperand())) {
              calls.push_back(C);
            }
          }
        }
      }
    }
    unsigned nf = 0, nl = 0, nfun = 0;
    // Snippets without a port yet become a call to reflashed_asm_trap(id) (the host reports the id,
    // the pass prints the text), so the module still links and the rest of it works.
    FunctionCallee Trap = M.getOrInsertFunction("reflashed_asm_trap", Type::getVoidTy(M.getContext()),
                                                Type::getInt32Ty(M.getContext()));
    std::vector<std::pair<CallInst *, Function *>> unfixed;
    std::set<Function *> needGraft;
    for (CallInst *C : calls) {
      if (fix(C)) {
        nf++;
        continue;
      }
      unfixed.push_back({C, C->getFunction()});
      needGraft.insert(C->getFunction());
    }
    // Functions calling AIR's assembly-only routines (no bitcode in the armv7 slice;
    // reflashed/retarget/assembly-only.txt) also take the arm64 body, which calls plain C versions.
    if (const char *ao = getenv("AIR_ASMONLY")) {
      std::set<std::string> names;
      if (auto buf = MemoryBuffer::getFile(ao)) {
        SmallVector<StringRef, 64> ls;
        (*buf)->getBuffer().split(ls, '\n', -1, false);
        for (StringRef l : ls) {
          if (!l.trim().empty()) {
            names.insert(l.trim().str());
          }
        }
      }
      // (also *_NEON routines defined here: their users take the arm64 body, which uses the C version)
      for (Function &F : M) {
        if (names.count(F.getName().str())) {  // calls, and stores of the routine into dispatch tables
                                               // (possibly inside constant vectors)
          std::vector<User *> work(F.user_begin(), F.user_end());
          while (!work.empty()) {
            User *U = work.back();
            work.pop_back();
            if (auto *I = dyn_cast<Instruction>(U)) {
              if (I->getFunction() != &F) {
                needGraft.insert(I->getFunction());
              }
            } else if (isa<Constant>(U) && !isa<GlobalValue>(U)) {
              work.insert(work.end(), U->user_begin(), U->user_end());
            } else {
              errs() << "arm-asm-fix: " << F.getName() << " used outside a function\n";
            }
          }
        }
      }
    }
    // AIR_A64=<dir of arm64-slice .bc>: take those functions' plain C bodies from the arm64 build instead
    unsigned ng = 0;
    std::set<Function *> grafted, emptied;
    if (const char *dir = getenv("AIR_A64"); dir && !needGraft.empty()) {
      std::string id = M.getModuleIdentifier();
      std::string base = id.substr(id.find_last_of('/') + 1);
      a64::Graft G(M, std::string(dir) + "/" + base);
      for (Function *F : needGraft) {
        if (G.graft(*F)) {
          grafted.insert(F);
          ng++;
        } else if (F->isDeclaration()) {
          emptied.insert(F);
        }
      }
    }
    for (auto [C, F] : unfixed) {
      if (grafted.count(F) || emptied.count(F)) {
        continue;
      }
      std::string full = squash(cast<InlineAsm>(C->getCalledOperand())->getAsmString());
      std::string s = full.substr(0, 24);
      nl++;
      left[s]++;
      uint32_t h = 2166136261u;
      for (char ch : full) {
        h ^= (uint8_t)ch;
        h *= 16777619u;
      }
      IRBuilder<> B(C);
      B.CreateCall(Trap, {B.getInt32(h & 0x7fffffff)});
      if (!C->getType()->isVoidTy()) {
        C->replaceAllUsesWith(PoisonValue::get(C->getType()));
      }
      errs() << "arm-asm-fix: trap id=" << (h & 0x7fffffff) << " in " << F->getName() << "\n";
      C->eraseFromParent();
    }
    for (Function *F : emptied) {  // graft failed after the body was dropped
      BasicBlock *BB = BasicBlock::Create(M.getContext(), "nograft", F);
      IRBuilder<> B(BB);
      B.CreateCall(Trap, {B.getInt32(2)});
      B.CreateUnreachable();
      nl++;
    }
    // ARM NEON intrinsics become plain vector IR (which llc lowers to wasm SIMD128): loads and stores,
    // min/max, widening and doubling-high multiplies, pairwise add, shifts, and the reciprocal (square root)
    // estimates, which here are exact. A function with any other llvm.arm.* intrinsic still becomes a trap as
    // a whole.
    unsigned nneon = 0;
    {
      std::vector<CallInst *> nc;
      for (Function &F : M) {
        for (BasicBlock &BB : F) {
          for (Instruction &I : BB) {
            if (auto *C = dyn_cast<CallInst>(&I)) {
              if (Function *G = C->getCalledFunction()) {
                if (G->getName().starts_with("llvm.arm.neon.")) {
                  nc.push_back(C);
                }
              }
            }
          }
        }
      }
      for (CallInst *C : nc) {
        if (Value *V = lowerNeon(C)) {
          if (!C->getType()->isVoidTy()) {
            C->replaceAllUsesWith(V);
          }
          C->eraseFromParent();
          nneon++;
        }
      }
    }
    // Functions still using ARM NEON intrinsics become a trap as a whole.
    for (Function &F : M) {
      if (F.isDeclaration()) {
        continue;
      }
      bool neon = false;
      for (BasicBlock &BB : F) {
        for (Instruction &I : BB) {
          if (auto *C = dyn_cast<CallInst>(&I)) {
            if (Function *G = C->getCalledFunction()) {
              if (G->getName().starts_with("llvm.arm.")) {
                neon = true;
              }
            }
          }
        }
      }
      if (!neon) {
        continue;
      }
      F.deleteBody();
      BasicBlock *BB = BasicBlock::Create(M.getContext(), "neon", &F);
      IRBuilder<> B(BB);
      B.CreateCall(Trap, {B.getInt32(1)});
      B.CreateUnreachable();
      F.setLinkage(GlobalValue::ExternalLinkage);
      nfun++;
    }
    if (nf || nl || nfun || ng || nneon) {
      errs() << "arm-asm-fix: fixed=" << nf << " grafted=" << ng << " trapped=" << nl
             << " neon-lowered=" << nneon << " neon-functions=" << nfun;
      for (auto &P : left) {
        errs() << " [" << P.first << " x" << P.second << "]";
      }
      errs() << "\n";
    }
    return PreservedAnalyses::none();
  }
};
}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "AsmFix", "0.1", [](PassBuilder &PB) {
            PB.registerPipelineParsingCallback(
                [](StringRef N, ModulePassManager &MPM, ArrayRef<PassBuilder::PipelineElement>) {
                  if (N == "arm-asm-fix") {
                    MPM.addPass(AsmFix());
                    return true;
                  }
                  return false;
                });
          }};
}
