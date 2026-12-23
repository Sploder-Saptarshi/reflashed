// Graft: replace a function body in AIR's armv7 module with the same function from the arm64 slice of
// libRuntimeInterpreter (where AIR built the plain C path instead of ARM inline assembly). Part of AsmFix.so.
// arm64 is LP64, so the copy is mapped onto armv7's types: named structs by name (field indices match, the
// armv7 body gives the offsets), long/size_t fields read and written at their armv7 width, and calls cast to
// the armv7 callee's signature. Anything the mapping can't vouch for (byte-offset GEPs, 64-bit loads not
// through a struct field) is listed on stderr for review.
#include "llvm/Bitcode/BitcodeReader.h"
#include "llvm/IR/Verifier.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/Transforms/Utils/Cloning.h"
#include "llvm/Transforms/Utils/ValueMapper.h"
#include "llvm/Support/MemoryBuffer.h"
#include <memory>
#include <set>

namespace a64 {
using namespace llvm;

struct Mapper : ValueMapTypeRemapper {
  std::map<Type *, Type *> M;

  Type *remapType(Type *T) override {
    auto it = M.find(T);
    if (it != M.end()) {
      return it->second;
    }
    Type *R = T;
    if (auto *S = dyn_cast<StructType>(T)) {
      if (S->isLiteral()) {
        std::vector<Type *> e;
        for (Type *x : S->elements()) {
          e.push_back(remapType(x));
        }
        R = StructType::get(T->getContext(), e, S->isPacked());
      }
    } else if (auto *A = dyn_cast<ArrayType>(T)) {
      R = ArrayType::get(remapType(A->getElementType()), A->getNumElements());
    } else if (auto *V = dyn_cast<VectorType>(T)) {
      R = VectorType::get(remapType(V->getElementType()), V->getElementCount());
    } else if (auto *F = dyn_cast<FunctionType>(T)) {
      std::vector<Type *> p;
      for (Type *x : F->params()) {
        p.push_back(remapType(x));
      }
      R = FunctionType::get(remapType(F->getReturnType()), p, F->isVarArg());
    }
    M[T] = R;
    return R;
  }
};

struct Graft {
  Module &M;  // armv7 module
  std::unique_ptr<Module> A;  // arm64 module, loaded into M's context
  Mapper TM;
  ValueToValueMapTy VM;
  std::set<std::string> done;
  bool ok = false;
  unsigned warns = 0;

  Graft(Module &M, const std::string &path) : M(M) {
    auto buf = MemoryBuffer::getFile(path);
    if (!buf) {
      return;
    }
    // original struct names: load once in a private context (in M's context the reader renames clashes)
    std::vector<std::string> names;
    {
      LLVMContext C2;
      auto A2 = parseBitcodeFile((*buf)->getMemBufferRef(), C2);
      if (!A2) {
        consumeError(A2.takeError());
        return;
      }
      for (StructType *S : (*A2)->getIdentifiedStructTypes()) {
        names.push_back(S->getName().str());
      }
    }
    auto A1 = parseBitcodeFile((*buf)->getMemBufferRef(), M.getContext());
    if (!A1) {
      consumeError(A1.takeError());
      return;
    }
    A = std::move(*A1);
    auto ts = A->getIdentifiedStructTypes();
    if (ts.size() != names.size()) {
      errs() << "a64-graft: struct list mismatch\n";
      return;
    }
    // named structs by name; anonymous ones (struct.anon.N, union.anon.N are numbered per module) through
    // the named struct that holds them, field by field
    for (size_t i = 0; i < ts.size(); i++) {
      oname[ts[i]] = names[i];
    }
    a64types.insert(ts.begin(), ts.end());
    for (size_t i = 0; i < ts.size(); i++) {
      if (StringRef(names[i]).contains(".anon")) {
        continue;
      }
      if (StructType *S7 = StructType::getTypeByName(M.getContext(), names[i])) {
        if (S7 != ts[i]) {
          pair(ts[i], S7, names[i]);
        }
      }
    }
    ok = true;
  }

  std::set<StructType *> paired, a64types;

  // does T still use an arm64 struct the mapping couldn't place?
  bool foreign(Type *T, int d = 0) {
    if (d > 8) {
      return false;
    }
    if (auto *S = dyn_cast<StructType>(T)) {
      if (a64types.count(S) && !TM.M.count(S)) {
        // a struct only the arm64 slice has is fine when it has no armv7 namesake
        std::string n = oname[S];
        if (StructType::getTypeByName(M.getContext(), n) || n.find(".anon") != std::string::npos) {
          return true;
        }
      }
      for (Type *e : S->elements()) {
        if (foreign(e, d + 1)) {
          return true;
        }
      }
    } else if (auto *A = dyn_cast<ArrayType>(T)) {
      return foreign(A->getElementType(), d + 1);
    }
    return false;
  }

  std::map<StructType *, std::vector<int>> fidx;  // arm64 field index -> armv7 index (-1: padding)
  std::map<StructType *, std::string> oname;  // arm64 struct -> its name in the arm64 module

  static std::string base(std::string n) {
    for (;;) {
      size_t d = n.find_last_of('.');
      if (d == std::string::npos || d + 1 == n.size()) {
        return n;
      }
      bool dig = true;
      for (size_t k = d + 1; k < n.size(); k++) {
        if (!isdigit((unsigned char)n[k])) {
          dig = false;
        }
      }
      if (!dig) {
        return n;
      }
      n.resize(d);
    }
  }

  static bool padLike(Type *t) {
    if (t->isIntegerTy(8)) {
      return true;
    }
    if (auto *a = dyn_cast<ArrayType>(t)) {
      return a->getElementType()->isIntegerTy(8);
    }
    return false;
  }

  bool compat(Type *a, Type *b) {
    if (a == b) {
      return true;
    }
    if (a->isIntegerTy(64) && b->isIntegerTy(32)) {
      return true;  // long / size_t
    }
    auto *A = dyn_cast<StructType>(a), *B = dyn_cast<StructType>(b);
    if (A && B) {
      if (A->isLiteral() || B->isLiteral()) {
        return A->getNumElements() == B->getNumElements();
      }
      std::string n = oname.count(A) ? oname[A] : A->getName().str();
      if (n == B->getName()) {
        return true;
      }
      // numbered names (templates, anon) differ per module
      return base(n) == base(B->getName().str());
    }
    if (auto *x = dyn_cast<ArrayType>(a)) {
      if (auto *y = dyn_cast<ArrayType>(b)) {
        return x->getNumElements() == y->getNumElements() && compat(x->getElementType(), y->getElementType());
      }
    }
    if (auto *x = dyn_cast<VectorType>(a)) {
      if (auto *y = dyn_cast<VectorType>(b)) {
        return x->getElementCount() == y->getElementCount() &&
               compat(x->getElementType(), y->getElementType());
      }
    }
    return false;
  }

  void pair(Type *a, Type *b, const std::string &nm) {
    auto *A = dyn_cast<StructType>(a), *B = dyn_cast<StructType>(b);
    if (!A || !B) {
      if (auto *x = dyn_cast<ArrayType>(a)) {
        if (auto *y = dyn_cast<ArrayType>(b)) {
          pair(x->getElementType(), y->getElementType(), nm);
        }
      }
      return;
    }
    if (A == B || A->isLiteral() || B->isLiteral() || !paired.insert(A).second) {
      return;
    }
    if (A->isOpaque() || B->isOpaque()) {
      return;
    }
    // line the fields up; clang puts explicit i8 / [N x i8] padding in packed LP64 structs
    std::vector<int> ix;
    unsigned i = 0, j = 0, na = A->getNumElements(), nb = B->getNumElements();
    while (i < na) {
      if (j < nb && compat(A->getElementType(i), B->getElementType(j))) {
        ix.push_back(j);
        i++;
        j++;
      } else if (padLike(A->getElementType(i))) {
        ix.push_back(-1);
        i++;
      } else if (j < nb && padLike(B->getElementType(j))) {
        j++;
      } else {
        break;
      }
    }
    while (j < nb && padLike(B->getElementType(j))) {
      j++;
    }
    if (i < na || j < nb) {
      errs() << "a64-graft: fields don't line up in " << nm << " (" << A->getName() << ")\n";
      return;
    }
    TM.M[A] = B;
    bool ident = na == nb;
    for (unsigned k = 0; k < na; k++) {
      if (ix[k] != (int)k) {
        ident = false;
      }
    }
    if (!ident) {
      fidx[A] = ix;
    }
    for (unsigned k = 0; k < na; k++) {
      if (ix[k] >= 0) {
        pair(A->getElementType(k), B->getElementType(ix[k]), nm);
      }
    }
  }

  // rewrite struct indices of a cloned GEP whose arm64 source type had padding fields
  void remapGEP(GetElementPtrInst *Old64Type, Type *src64, GetElementPtrInst *N, Function &F) {
    (void)Old64Type;
    Type *t = src64;
    for (unsigned k = 2; k < N->getNumOperands(); k++) {  // operand 1 is the pointer index
      auto *S = dyn_cast<StructType>(t);
      if (!S) {
        if (auto *A = dyn_cast<ArrayType>(t)) {
          t = A->getElementType();
        } else if (auto *V = dyn_cast<VectorType>(t)) {
          t = V->getElementType();
        } else {
          return;
        }
        continue;
      }
      auto *C = dyn_cast<ConstantInt>(N->getOperand(k));
      if (!C) {
        return;
      }
      unsigned f = C->getZExtValue();
      auto it = fidx.find(S);
      if (it != fidx.end()) {
        int nf = it->second[f];
        if (nf < 0) {
          warn(F, "gep into padding");
          return;
        }
        N->setOperand(k, ConstantInt::get(C->getType(), nf));
      }
      t = S->getElementType(f);
    }
  }

  static void fixResultType(GetElementPtrInst *N) {
    SmallVector<Value *, 8> idx(N->indices());
    if (Type *R = GetElementPtrInst::getIndexedType(N->getSourceElementType(), idx)) {
      N->setResultElementType(R);
    }
  }

  static bool keeps64(StringRef n) {
    static const char *k[] = {"llabs",   "llrint",   "llrintf", "llround", "llroundf",
                              "strtoll", "strtoull", "atoll",   "lseek",   "ftello",
                              "fseeko",  "pread",    "pwrite",  "mmap",    nullptr};
    for (int i = 0; k[i]; i++) {
      if (n == k[i]) {
        return true;
      }
    }
    return false;
  }

  void warn(Function &F, const Twine &w) {
    warns++;
    errs() << "a64-graft: review " << F.getName() << ": " << w << "\n";
  }

  GlobalValue *mapGlobal(GlobalValue *G) {
    if (auto it = VM.find(G); it != VM.end()) {
      return cast<GlobalValue>(it->second);
    }
    GlobalValue *T = M.getNamedValue(G->getName());
    if (!T) {
      if (auto *F = dyn_cast<Function>(G)) {
        auto *FT = cast<FunctionType>(TM.remapType(F->getFunctionType()));
        if (F->isDeclaration() && !F->isIntrinsic() && !keeps64(F->getName())) {
          // a C library function only the arm64 code calls: long / size_t are 32-bit here
          auto n32 = [&](Type *t) -> Type * {
            return t->isIntegerTy(64) ? Type::getInt32Ty(M.getContext()) : t;
          };
          std::vector<Type *> ps;
          for (Type *t : FT->params()) {
            ps.push_back(n32(t));
          }
          FT = FunctionType::get(n32(FT->getReturnType()), ps, FT->isVarArg());
        }
        auto *NF = Function::Create(FT, F->getLinkage(), F->getName(), &M);
        NF->copyAttributesFrom(F);
        T = NF;
        VM[G] = T;
        if (!F->isDeclaration()) {
          graftBody(*F, *NF);  // helper only the arm64 slice has
        }
        return T;
      }
      auto *V = cast<GlobalVariable>(G);
      auto *NV = new GlobalVariable(M, TM.remapType(V->getValueType()), V->isConstant(), V->getLinkage(),
                                    nullptr, V->getName());
      NV->setAlignment(V->getAlign());
      VM[G] = NV;
      if (V->hasInitializer()) {
        NV->setInitializer(MapValue(V->getInitializer(), VM, RF_None, &TM));
      }
      return NV;
    }
    VM[G] = T;
    return T;
  }

  void mapConst(Value *V) {
    if (auto *G = dyn_cast<GlobalValue>(V)) {
      mapGlobal(G);
      return;
    }
    if (auto *C = dyn_cast<Constant>(V)) {
      for (Use &U : C->operands()) {
        mapConst(U.get());
      }
    }
  }

  // the armv7 integer width the value stored at P really has, when P is a struct field address
  Type *fieldType(Value *P) {
    while (auto *B = dyn_cast<BitCastOperator>(P)) {
      P = B->getOperand(0);
    }
    if (auto *A = dyn_cast<AllocaInst>(P)) {
      return A->getAllocatedType();
    }
    if (auto *G = dyn_cast<GEPOperator>(P)) {
      if (G->getSourceElementType()->isIntegerTy(8)) {
        return nullptr;
      }
      return G->getResultElementType();
    }
    return nullptr;
  }

  // an 8-byte aggregate field copied as one i64 (same bytes at either width)
  bool sameSize(Type *ft) {
    return ft->isSized() && !ft->isIntegerTy() && M.getDataLayout().getTypeAllocSize(ft) == 8;
  }

  // avmplus::Secrets::avmSecrets: the arm64 slice reads its uintptr_t secrets as {[512 x i64]} entries, armv7
  // as
  // {[1024 x i32]} entries at other indices. Entries matched by use count across both slices (Hardened<>
  // checksums 57 -> 49, the rest by their one-to-one counts); a load of one becomes the armv7 entry,
  // sign-extended (the code then compares and stores i32 checksums sign-extended the same way, see the i64
  // field loads below).
  bool secretLoad(LoadInst *L, IRBuilder<> &B, Function &F) {
    auto *CE = dyn_cast<ConstantExpr>(L->getPointerOperand());
    if (!CE || CE->getOpcode() != Instruction::GetElementPtr || !L->getType()->isIntegerTy(64)) {
      return false;
    }
    auto *GV = dyn_cast<GlobalVariable>(CE->getOperand(0));
    if (!GV || GV->getName() != "_ZN7avmplus7Secrets10avmSecretsE" || CE->getNumOperands() != 4) {
      return false;
    }
    auto *K = dyn_cast<ConstantInt>(CE->getOperand(3));
    if (!K) {
      return false;
    }
    static const std::map<uint64_t, unsigned> idx = {{57, 49}, {287, 236}, {338, 676}, {475, 156}};
    auto it = idx.find(K->getZExtValue());
    if (it == idx.end()) {
      warn(F, "avmSecrets entry with no armv7 match");
      return false;
    }
    Value *P = B.CreateConstInBoundsGEP1_32(B.getInt8Ty(), GV, it->second * 4);
    auto *NL = B.CreateLoad(B.getInt32Ty(), P);
    NL->setAlignment(Align(4));
    L->replaceAllUsesWith(B.CreateSExt(NL, L->getType()));
    L->eraseFromParent();
    return true;
  }

  void fixup(Function &F) {
    std::vector<Instruction *> todo;
    for (BasicBlock &BB : F) {
      for (Instruction &I : BB) {
        todo.push_back(&I);
      }
    }
    for (Instruction *I : todo) {
      IRBuilder<> B(I);
      if (auto *L = dyn_cast<LoadInst>(I)) {
        if (secretLoad(L, B, F)) {
          continue;
        }
        Type *ft = fieldType(L->getPointerOperand());
        if (L->getType()->isIntegerTy(64)) {
          if (ft && ft->isIntegerTy(32)) {
            auto *NL = B.CreateLoad(ft, L->getPointerOperand());
            NL->setAlignment(Align(4));
            L->replaceAllUsesWith(B.CreateSExt(NL, L->getType()));
            L->eraseFromParent();
          } else if (!ft || !(ft->isIntegerTy(64) || sameSize(ft))) {
            warn(F, "i64 load not through an i64 field");
          }
        }
      } else if (auto *S = dyn_cast<StoreInst>(I)) {
        Type *ft = fieldType(S->getPointerOperand());
        if (S->getValueOperand()->getType()->isIntegerTy(64)) {
          if (ft && ft->isIntegerTy(32)) {
            auto *NS = B.CreateStore(B.CreateTrunc(S->getValueOperand(), ft), S->getPointerOperand());
            NS->setAlignment(Align(4));
            S->eraseFromParent();
          } else if (!ft || !(ft->isIntegerTy(64) || sameSize(ft))) {
            warn(F, "i64 store not through an i64 field");
          }
        }
      } else if (auto *G = dyn_cast<GetElementPtrInst>(I)) {
        if (G->getSourceElementType()->isIntegerTy(8) && !G->hasAllConstantIndices()) {
        } else if (G->getSourceElementType()->isIntegerTy(8)) {
          if (auto *C = dyn_cast<ConstantInt>(G->getOperand(1))) {
            if (C->getSExtValue() > 1 || C->getSExtValue() < -1) {
              warn(F, "byte-offset gep");
            }
          }
        }
      } else if (auto *MI = dyn_cast<MemIntrinsic>(I)) {
        (void)MI;
      } else if (auto *C = dyn_cast<CallInst>(I)) {
        Function *Cal = dyn_cast<Function>(C->getCalledOperand());
        // VP6's On2MemSet/On2MemCpy/On2MemMove pointers: their size_t is 32 bits in armv7
        if (!Cal && !C->isInlineAsm()) {
          auto *L = dyn_cast<LoadInst>(C->getCalledOperand()->stripPointerCasts());
          auto *GV = L ? dyn_cast<GlobalVariable>(L->getPointerOperand()->stripPointerCasts()) : nullptr;
          FunctionType *T = C->getFunctionType();
          if (GV && GV->getName().starts_with("On2Mem") && T->getNumParams() == 3 &&
              T->getParamType(2)->isIntegerTy(64)) {
            auto *N = B.CreateCall(FunctionType::get(T->getReturnType(),
                                                     {T->getParamType(0), T->getParamType(1), B.getInt32Ty()},
                                                     false),
                                   C->getCalledOperand(),
                                   {C->getArgOperand(0), C->getArgOperand(1),
                                    B.CreateTrunc(C->getArgOperand(2), B.getInt32Ty())});
            N->setCallingConv(C->getCallingConv());
            C->replaceAllUsesWith(N);
            C->eraseFromParent();
          } else {
            for (Type *P : T->params()) {
              if (P->isIntegerTy(64)) {
                warn(F, "indirect call with an i64 argument");
                break;
              }
            }
          }
        }
        if (!Cal || Cal->isIntrinsic()) {
          continue;
        }
        FunctionType *want = Cal->getFunctionType(), *have = C->getFunctionType();
        if (want == have) {
          continue;
        }
        if (want->getNumParams() != have->getNumParams()) {
          warn(F, "call arity " + Cal->getName());
          continue;
        }
        std::vector<Value *> args;
        for (unsigned i = 0; i < want->getNumParams(); i++) {
          Value *a = C->getArgOperand(i);
          Type *w = want->getParamType(i);
          if (a->getType() != w) {
            if (a->getType()->isIntegerTy() && w->isIntegerTy()) {
              a = B.CreateSExtOrTrunc(a, w);
            } else {
              warn(F, "call arg type " + Cal->getName());
            }
          }
          args.push_back(a);
        }
        CallInst *N = B.CreateCall(want, Cal, args);
        N->setCallingConv(C->getCallingConv());
        N->setTailCallKind(C->getTailCallKind());
        Value *r = N;
        if (!have->getReturnType()->isVoidTy() && have->getReturnType() != want->getReturnType()) {
          if (have->getReturnType()->isIntegerTy() && want->getReturnType()->isIntegerTy()) {
            r = B.CreateSExtOrTrunc(N, have->getReturnType());
          } else {
            warn(F, "call ret type " + Cal->getName());
          }
        }
        if (!C->getType()->isVoidTy()) {
          C->replaceAllUsesWith(r);
        }
        C->eraseFromParent();
      }
    }
  }

  void graftBody(Function &F64, Function &F7) {
    for (BasicBlock &BB : F64) {
      for (Instruction &I : BB) {
        I.dropUnknownNonDebugMetadata();
        for (Use &U : I.operands()) {
          mapConst(U.get());
        }
      }
    }
    auto a7 = F7.arg_begin();
    for (Argument &a : F64.args()) {
      VM[&a] = &*a7++;
    }
    std::vector<std::pair<GetElementPtrInst *, Type *>> geps;
    for (BasicBlock &BB : F64) {
      for (Instruction &I : BB) {
        if (auto *G = dyn_cast<GetElementPtrInst>(&I)) {
          geps.push_back({G, G->getSourceElementType()});
        }
      }
    }
    for (BasicBlock &BB : F64) {
      for (Instruction &I : BB) {
        for (Use &U : I.operands()) {
          if (auto *CE = dyn_cast<ConstantExpr>(U.get())) {
            if (CE->getOpcode() == Instruction::GetElementPtr) {
              if (auto *S = dyn_cast<StructType>(cast<GEPOperator>(CE)->getSourceElementType())) {
                if (fidx.count(S)) {
                  warn(F64, "constant gep into a reshaped struct");
                }
              }
            }
          }
        }
      }
    }
    SmallVector<ReturnInst *, 8> rets;
    CloneFunctionInto(&F7, &F64, VM, CloneFunctionChangeType::DifferentModule, rets, "", nullptr, &TM);
    for (auto &[G, t] : geps) {
      if (auto *N = dyn_cast_or_null<GetElementPtrInst>(VM.lookup(G))) {
        remapGEP(G, t, N, F7);
        fixResultType(N);
      }
    }
    F7.setSubprogram(nullptr);
    fixup(F7);
  }

  // true when F's body was replaced
  bool graft(Function &F7) {
    if (!ok) {
      return false;
    }
    Function *F64 = A->getFunction(F7.getName());
    if (!F64 || F64->isDeclaration()) {
      return false;
    }
    if (TM.remapType(F64->getFunctionType()) != F7.getFunctionType()) {
      errs() << "a64-graft: signature differs for " << F7.getName() << "\n";
      return false;
    }
    for (BasicBlock &BB : *F64) {
      for (Instruction &I : BB) {
        if (auto *C = dyn_cast<CallInst>(&I)) {
          if (isa<InlineAsm>(C->getCalledOperand())) {
            return false;
          }
          if (Function *G = C->getCalledFunction()) {
            if (G->getName().starts_with("llvm.aarch64.")) {
              errs() << "a64-graft: " << F7.getName() << " uses " << G->getName() << "\n";
              return false;
            }
          }
        }
      }
    }
    AttributeList keep = F7.getAttributes();
    auto link = F7.getLinkage();
    auto cc = F7.getCallingConv();
    F7.deleteBody();
    graftBody(*F64, F7);
    F7.setAttributes(keep);
    F7.setLinkage(link);
    F7.setCallingConv(cc);
    for (BasicBlock &BB : F7) {
      for (Instruction &I : BB) {
        Type *t = nullptr;
        if (auto *G = dyn_cast<GetElementPtrInst>(&I)) {
          t = G->getSourceElementType();
        } else if (auto *A = dyn_cast<AllocaInst>(&I)) {
          t = A->getAllocatedType();
        } else {
          t = I.getType();
        }
        if (t && foreign(t)) {
          errs() << "a64-graft: " << F7.getName() << " uses unmatched arm64 struct " << *t << "\n";
          F7.deleteBody();
          F7.setLinkage(link);
          return false;
        }
      }
    }
    if (verifyFunction(F7, &errs())) {
      errs() << "a64-graft: verify failed " << F7.getName() << "\n";
      F7.deleteBody();
      F7.setLinkage(link);
      return false;
    }
    errs() << "a64-graft: grafted " << F7.getName() << "\n";
    return true;
  }
};
}  // namespace a64
