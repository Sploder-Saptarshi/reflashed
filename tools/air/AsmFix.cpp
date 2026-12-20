// Pass plugin "arm-asm-fix": replace the ARM inline assembly snippets AIR's player code uses with plain IR
// (see NOTES Session 63). Snippets not handled here are left alone (llc then reports them).
//   opt -load-pass-plugin=./AsmFix.so -passes=arm-asm-fix in.bc -o out.bc       (before freeze-layout)
#include "llvm/IR/PassManager.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/Utils/Local.h"
#include "llvm/Analysis/ConstantFolding.h"
#include <map>
#include "A64Graft.h"
#include <string>
using namespace llvm;

namespace {
static std::string squash(StringRef s) {   // drop whitespace so tabs/spaces in the snippets don't matter
  std::string o; for (char c : s) if (c != ' ' && c != '\t' && c != '\n') o += c; return o;
}

struct AsmFix : PassInfoMixin<AsmFix> {
  std::map<std::string, unsigned> fixed, left;

  // build a struct return value from its fields
  static Value *pack(IRBuilder<> &B, Type *T, ArrayRef<Value *> F) {
    Value *R = PoisonValue::get(T);
    for (unsigned i = 0; i < F.size(); i++) R = B.CreateInsertValue(R, F[i], i);
    return R;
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
      // the stack pointer: on wasm, the shadow stack pointer (where avmplus's stack-overflow limit is measured)
      Value *sp = B.CreateIntrinsic(Intrinsic::stacksave, {B.getPtrTy()}, {});
      R = B.CreatePtrToInt(sp, C->getType());
    } else if (s == "vmov.f32s0,s0") {
      C->eraseFromParent(); return true;
    } else if (s == "pkhbtr2,$1,$1,lsl#8pkhtbr3,$1,$1,asr#8uxtb16r2,r2uxtb16r3,r3,ror#8stmia$0!,{r2,r3}" ||
               s == "pkhbtr3,$1,$1,lsl#8pkhtbr4,$1,$1,asr#8uxtb16r3,r3uxtb16r4,r4,ror#8stmia$0,{r3,r4}") {
      // expand a 32-bit pixel b0 b1 b2 b3 into two words (b0 | b1<<16, b2 | b3<<16) at the pointer
      bool wb = s.find("$0!") != std::string::npos;
      // "=r,r,0": args (pixel, ptr); "=r,=r,0,1": args (ptr, pixel)
      Value *ptr = wb ? C->getArgOperand(1) : C->getArgOperand(0), *x = wb ? C->getArgOperand(0) : C->getArgOperand(1);
      Value *lo = B.CreateOr(B.CreateAnd(x, 0xff), B.CreateShl(B.CreateAnd(B.CreateLShr(x, 8), 0xff), 16));
      Value *hi = B.CreateOr(B.CreateAnd(B.CreateLShr(x, 16), 0xff), B.CreateShl(B.CreateLShr(x, 24), 16));
      B.CreateStore(lo, ptr);
      B.CreateStore(hi, B.CreateConstGEP1_32(B.getInt8Ty(), ptr, 4));
      Value *np = wb ? B.CreateConstGEP1_32(B.getInt8Ty(), ptr, 8) : ptr;
      if (C->getType()->isStructTy()) R = pack(B, C->getType(), {np, x});
      else R = np;
    } else if (s == "fldss0,[$0,#0]fldss1,[$0,#4]fsitoss0,s0fsitoss1,s1fmulss0,s0,s0fmacss0,s1,s1fsqrtss0,s0ftosizss0,s0fmrs$1,s0") {
      // integer length of an int vector at ptr: (int)sqrtf(x*x + y*y), truncated
      Value *ptr = C->getArgOperand(0);
      Type *F = B.getFloatTy();
      Value *x = B.CreateSIToFP(B.CreateLoad(I32, ptr), F), *y = B.CreateSIToFP(B.CreateLoad(I32, B.CreateConstGEP1_32(B.getInt8Ty(), ptr, 4)), F);
      Value *q = B.CreateIntrinsic(Intrinsic::sqrt, {F}, {B.CreateFAdd(B.CreateFMul(x, x), B.CreateFMul(y, y))});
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
    for (Function &F : M) if (F.hasFnAttribute(Attribute::OptimizeNone)) F.removeFnAttr(Attribute::OptimizeNone);
    // NEON paths are chosen at run time by the gUseNEON flag (raster.cpp sets it on ARM). Pin it to 0
    // and fold the branches, so the NEON-only inline asm is dead and the plain C path is what runs.
    if (GlobalVariable *G = M.getGlobalVariable("gUseNEON")) {
      std::vector<Instruction *> dead;
      for (User *U : G->users()) {
        if (auto *L = dyn_cast<LoadInst>(U)) { L->replaceAllUsesWith(ConstantInt::get(L->getType(), 0)); dead.push_back(L); }
        else if (auto *S = dyn_cast<StoreInst>(U)) dead.push_back(S);
      }
      for (Instruction *I : dead) I->eraseFromParent();
      for (Function &F : M) {
        if (F.isDeclaration()) continue;
        bool ch = true;
        while (ch) {
          ch = false;
          for (BasicBlock &BB : F) {
            if (auto *Br = dyn_cast<BranchInst>(BB.getTerminator()))
              if (Br->isConditional())
                if (auto *Cmp = dyn_cast<ICmpInst>(Br->getCondition()))
                  if (auto *A = dyn_cast<Constant>(Cmp->getOperand(0))) if (auto *Bc = dyn_cast<Constant>(Cmp->getOperand(1)))
                  if (Constant *C = ConstantFoldCompareInstOperands(Cmp->getPredicate(), A, Bc, M.getDataLayout()))
                    { Br->setCondition(C); ch = true; }
            ch |= ConstantFoldTerminator(&BB);
          }
          ch |= removeUnreachableBlocks(F);
        }
      }
    }
    std::vector<CallInst *> calls;
    for (Function &F : M) for (BasicBlock &BB : F) for (Instruction &I : BB)
      if (auto *C = dyn_cast<CallInst>(&I)) if (isa<InlineAsm>(C->getCalledOperand())) calls.push_back(C);
    unsigned nf = 0, nl = 0, nfun = 0;
    // Snippets without a port yet become a call to air_asm_trap(id) (host reports the id; see
    // tools/air/asm_snippets.txt for the text), so the module still links and the rest of it works.
    FunctionCallee Trap = M.getOrInsertFunction("air_asm_trap", Type::getVoidTy(M.getContext()), Type::getInt32Ty(M.getContext()));
    std::vector<std::pair<CallInst *, Function *>> unfixed;
    std::set<Function *> needGraft;
    for (CallInst *C : calls) {
      if (fix(C)) { nf++; continue; }
      unfixed.push_back({C, C->getFunction()}); needGraft.insert(C->getFunction());
    }
    // Functions calling AIR's assembly-only routines (no bitcode in the armv7 slice; tools/air/asmonly.txt)
    // also take the arm64 body, which calls plain C versions.
    if (const char *ao = getenv("AIR_ASMONLY")) {
      std::set<std::string> names;
      if (auto buf = MemoryBuffer::getFile(ao)) {
        SmallVector<StringRef, 64> ls; (*buf)->getBuffer().split(ls, '\n', -1, false);
        for (StringRef l : ls) if (!l.trim().empty()) names.insert(l.trim().str());
      }
      // (also *_NEON routines defined here: their users take the arm64 body, which uses the C version)
      for (Function &F : M) if (names.count(F.getName().str()))
        {   // calls, and stores of the routine into dispatch tables (possibly inside constant vectors)
          std::vector<User *> work(F.user_begin(), F.user_end());
          while (!work.empty()) {
            User *U = work.back(); work.pop_back();
            if (auto *I = dyn_cast<Instruction>(U)) { if (I->getFunction() != &F) needGraft.insert(I->getFunction()); }
            else if (isa<Constant>(U) && !isa<GlobalValue>(U)) work.insert(work.end(), U->user_begin(), U->user_end());
            else errs() << "arm-asm-fix: " << F.getName() << " used outside a function\n";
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
        if (G.graft(*F)) { grafted.insert(F); ng++; }
        else if (F->isDeclaration()) emptied.insert(F);
      }
    }
    for (auto [C, F] : unfixed) {
      if (grafted.count(F) || emptied.count(F)) continue;
      std::string full = squash(cast<InlineAsm>(C->getCalledOperand())->getAsmString());
      std::string s = full.substr(0, 24);
      nl++; left[s]++;
      uint32_t h = 2166136261u; for (char ch : full) { h ^= (uint8_t)ch; h *= 16777619u; }
      IRBuilder<> B(C);
      B.CreateCall(Trap, {B.getInt32(h & 0x7fffffff)});
      if (!C->getType()->isVoidTy()) C->replaceAllUsesWith(PoisonValue::get(C->getType()));
      errs() << "arm-asm-fix: trap id=" << (h & 0x7fffffff) << " in " << F->getName() << "\n";
      C->eraseFromParent();
    }
    for (Function *F : emptied) {   // graft failed after the body was dropped
      BasicBlock *BB = BasicBlock::Create(M.getContext(), "nograft", F);
      IRBuilder<> B(BB); B.CreateCall(Trap, {B.getInt32(2)}); B.CreateUnreachable();
      nl++;
    }
    // Functions using ARM NEON intrinsics (the *_NEON alternatives) become a trap as a whole.
    for (Function &F : M) {
      if (F.isDeclaration()) continue;
      bool neon = false;
      for (BasicBlock &BB : F) for (Instruction &I : BB) if (auto *C = dyn_cast<CallInst>(&I))
        if (Function *G = C->getCalledFunction()) if (G->getName().starts_with("llvm.arm.")) neon = true;
      if (!neon) continue;
      F.deleteBody();
      BasicBlock *BB = BasicBlock::Create(M.getContext(), "neon", &F);
      IRBuilder<> B(BB);
      B.CreateCall(Trap, {B.getInt32(1)});
      B.CreateUnreachable();
      F.setLinkage(GlobalValue::ExternalLinkage);
      nfun++;
    }
    if (nf || nl || nfun || ng) {
      errs() << "arm-asm-fix: fixed=" << nf << " grafted=" << ng << " trapped=" << nl << " neon-functions=" << nfun;
      for (auto &P : left) errs() << " [" << P.first << " x" << P.second << "]";
      errs() << "\n";
    }
    return PreservedAnalyses::none();
  }
};
}
extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "AsmFix", "0.1", [](PassBuilder &PB) {
    PB.registerPipelineParsingCallback([](StringRef N, ModulePassManager &MPM, ArrayRef<PassBuilder::PipelineElement>) {
      if (N == "arm-asm-fix") { MPM.addPass(AsmFix()); return true; } return false; }); }};
}
