// Pass plugin: freeze the source (armv7 iOS) memory layout into explicit byte
// offsets so the module can be retargeted to wasm32 without silently changing
// struct offsets. Run with opt while the module still has its original
// datalayout:  opt -load-pass-plugin=./FreezeLayout.so -passes=freeze-layout
#include "llvm/IR/PassManager.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/GetElementPtrTypeIterator.h"
#include "llvm/IR/Constants.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/raw_ostream.h"
using namespace llvm;

namespace {
struct Stats {
  unsigned gep = 0, cgep = 0, alloca = 0, glob = 0, varcall = 0, aggmem = 0;
};

Value *lowerGEP(IRBuilder<> &B, GEPOperator *G, const DataLayout &DL) {
  Type *I32 = B.getInt32Ty();
  Value *Off = nullptr;
  int64_t C = 0;
  for (auto GTI = gep_type_begin(G), E = gep_type_end(G); GTI != E; ++GTI) {
    Value *Idx = GTI.getOperand();
    if (StructType *ST = GTI.getStructTypeOrNull()) {
      C += DL.getStructLayout(ST)->getElementOffset(cast<ConstantInt>(Idx)->getZExtValue());
      continue;
    }
    int64_t Sz = DL.getTypeAllocSize(GTI.getIndexedType());
    if (auto *CI = dyn_cast<ConstantInt>(Idx)) {
      C += CI->getSExtValue() * Sz;
      continue;
    }
    Value *V = B.CreateSExtOrTrunc(Idx, I32);
    if (Sz != 1) {
      V = B.CreateMul(V, ConstantInt::get(I32, Sz));
    }
    Off = Off ? B.CreateAdd(Off, V) : V;
  }
  Value *Tot = ConstantInt::get(I32, C);
  if (Off) {
    Tot = C ? B.CreateAdd(Off, Tot) : Off;
  }
  return B.CreateGEP(B.getInt8Ty(), G->getPointerOperand(), Tot, "", G->isInBounds());
}

// Rebuild a constant as a packed struct whose byte layout equals the source DL.
Constant *packConst(Constant *C, const DataLayout &DL, LLVMContext &Ctx) {
  Type *T = C->getType();
  if (!T->isAggregateType()) {
    return C;
  }
  SmallVector<Constant *, 16> Out;
  uint64_t Pos = 0;
  auto pad = [&](uint64_t To) {
    if (To > Pos) {
      Out.push_back(ConstantAggregateZero::get(ArrayType::get(Type::getInt8Ty(Ctx), To - Pos)));
      Pos = To;
    }
  };
  unsigned N = isa<StructType>(T) ? T->getStructNumElements() : T->getArrayNumElements();
  for (unsigned i = 0; i < N; ++i) {
    Constant *E = C->getAggregateElement(i);
    uint64_t Off = isa<StructType>(T) ? DL.getStructLayout(cast<StructType>(T))->getElementOffset(i)
                                      : i * DL.getTypeAllocSize(T->getArrayElementType());
    pad(Off);
    Constant *P = packConst(E, DL, Ctx);
    Out.push_back(P);
    Pos += DL.getTypeStoreSize(E->getType());
  }
  pad(DL.getTypeAllocSize(T));
  return ConstantStruct::getAnon(Ctx, Out, /*packed=*/true);
}

struct FreezeLayout : PassInfoMixin<FreezeLayout> {
  PreservedAnalyses run(Module &M, ModuleAnalysisManager &) {
    const DataLayout DL = M.getDataLayout();  // source layout (copy)
    LLVMContext &Ctx = M.getContext();
    Stats S;
    // 1. Variadic call sites: split 64-bit varargs into two i32 so wasm's
    //    vararg buffer gets the armv7 4-byte-slot layout.
    for (Function &F : M) {
      for (BasicBlock &BB : F) {
        for (auto It = BB.begin(); It != BB.end();) {
          auto *CB = dyn_cast<CallInst>(&*It++);
          if (!CB || !CB->getFunctionType()->isVarArg()) {
            continue;
          }
          FunctionType *FT = CB->getFunctionType();
          unsigned NF = FT->getNumParams();
          bool Need = false;
          for (unsigned i = NF; i < CB->arg_size(); ++i) {
            if (DL.getTypeStoreSize(CB->getArgOperand(i)->getType()) == 8) {
              Need = true;
            }
          }
          if (!Need) {
            continue;
          }
          IRBuilder<> B(CB);
          SmallVector<Value *, 16> Args(CB->arg_begin(), CB->arg_begin() + NF);
          for (unsigned i = NF; i < CB->arg_size(); ++i) {
            Value *A = CB->getArgOperand(i);
            if (DL.getTypeStoreSize(A->getType()) == 8 && !A->getType()->isVectorTy()) {
              Value *Q = A->getType()->isIntegerTy() ? A : B.CreateBitCast(A, B.getInt64Ty());
              Args.push_back(B.CreateTrunc(Q, B.getInt32Ty()));
              Args.push_back(B.CreateTrunc(B.CreateLShr(Q, 32), B.getInt32Ty()));
            } else {
              Args.push_back(A);
            }
          }
          CallInst *NC = B.CreateCall(FT, CB->getCalledOperand(), Args);
          NC->setCallingConv(CB->getCallingConv());
          NC->setTailCallKind(CB->getTailCallKind());
          CB->replaceAllUsesWith(NC);
          CB->eraseFromParent();
          S.varcall++;
        }
      }
    }
    // 2. GEP instructions and allocas.
    for (Function &F : M) {
      for (BasicBlock &BB : F) {
        for (auto It = BB.begin(); It != BB.end();) {
          Instruction *I = &*It++;
          if (auto *G = dyn_cast<GetElementPtrInst>(I)) {
            if (G->getSourceElementType()->isIntegerTy(8) || G->getType()->isVectorTy()) {
              continue;
            }
            IRBuilder<> B(G);
            Value *N = lowerGEP(B, cast<GEPOperator>(G), DL);
            N->takeName(G);
            G->replaceAllUsesWith(N);
            G->eraseFromParent();
            S.gep++;
          } else if (auto *A = dyn_cast<AllocaInst>(I)) {
            Type *T = A->getAllocatedType();
            if (T->isIntegerTy(8) || !T->isAggregateType() || !T->isSized()) {
              continue;
            }
            IRBuilder<> B(A);
            auto *NA = B.CreateAlloca(ArrayType::get(B.getInt8Ty(), DL.getTypeAllocSize(T)),
                                      A->getArraySize());
            NA->setAlignment(A->getAlign());
            NA->takeName(A);
            A->replaceAllUsesWith(NA);
            A->eraseFromParent();
            S.alloca++;
          } else if (auto *L = dyn_cast<LoadInst>(I)) {
            if (L->getType()->isAggregateType()) {
              S.aggmem++;
            }
          } else if (auto *St = dyn_cast<StoreInst>(I)) {
            if (St->getValueOperand()->getType()->isAggregateType()) {
              S.aggmem++;
            }
          }
        }
      }
    }
    // 3. Constant-expression GEPs (in initializers and instruction operands).
    SmallVector<GlobalVariable *, 64> GVs;
    for (GlobalVariable &G : M.globals()) {
      GVs.push_back(&G);
    }
    std::function<Constant *(Constant *)> fixC = [&](Constant *C) -> Constant * {
      if (auto *CE = dyn_cast<ConstantExpr>(C)) {
        if (auto *G = dyn_cast<GEPOperator>(CE)) {
          if (!G->getSourceElementType()->isIntegerTy(8)) {
            APInt Off(32, 0);
            if (G->accumulateConstantOffset(DL, Off)) {
              S.cgep++;
              return ConstantExpr::getGetElementPtr(
                  Type::getInt8Ty(Ctx), fixC(cast<Constant>(G->getPointerOperand())),
                  ConstantInt::get(Type::getInt32Ty(Ctx), Off), G->isInBounds());
            }
          }
        }
        SmallVector<Constant *, 4> Ops;
        bool Ch = false;
        for (Value *O : CE->operands()) {
          Constant *N = fixC(cast<Constant>(O));
          Ch |= N != O;
          Ops.push_back(N);
        }
        return Ch ? CE->getWithOperands(Ops) : C;
      }
      if (isa<ConstantAggregate>(C)) {
        SmallVector<Constant *, 16> Ops;
        bool Ch = false;
        for (unsigned i = 0, n = C->getNumOperands(); i < n; ++i) {
          Constant *Oi = cast<Constant>(C->getOperand(i));
          Constant *N = fixC(Oi);
          Ch |= N != Oi;
          Ops.push_back(N);
        }
        if (!Ch) {
          return C;
        }
        if (auto *ST = dyn_cast<StructType>(C->getType())) {
          return ConstantStruct::get(ST, Ops);
        }
        if (auto *AT = dyn_cast<ArrayType>(C->getType())) {
          return ConstantArray::get(AT, Ops);
        }
        return ConstantVector::get(Ops);
      }
      return C;
    };
    for (Function &F : M) {
      for (BasicBlock &BB : F) {
        for (Instruction &I : BB) {
          for (unsigned i = 0; i < I.getNumOperands(); ++i) {
            if (auto *C = dyn_cast<Constant>(I.getOperand(i))) {
              if (!isa<GlobalValue>(C)) {
                Constant *N = fixC(C);
                if (N != C) {
                  I.setOperand(i, N);
                }
              }
            }
          }
        }
      }
    }
    // 4. Globals with aggregate type: re-emit as packed structs with source offsets.
    for (GlobalVariable *G : GVs) {
      Type *T = G->getValueType();
      if (!T->isAggregateType() || !T->isSized() || G->getName().starts_with("llvm.") ||
          G->hasAppendingLinkage()) {
        if (G->hasInitializer() && !G->getName().starts_with("llvm.")) {
          Constant *I0 = G->getInitializer(), *N0 = fixC(I0);
          if (N0 != I0) {
            G->setInitializer(N0);
          }
        }
        continue;
      }
      Constant *Init = G->hasInitializer() ? fixC(G->getInitializer()) : nullptr;
      Constant *P = Init ? packConst(Init, DL, Ctx) : nullptr;
      Type *NT = P ? P->getType() : (Type *)ArrayType::get(Type::getInt8Ty(Ctx), DL.getTypeAllocSize(T));
      auto *NG = new GlobalVariable(M, NT, G->isConstant(), G->getLinkage(), P, "", G,
                                    G->getThreadLocalMode(), G->getAddressSpace(),
                                    G->isExternallyInitialized());
      NG->copyAttributesFrom(G);
      NG->setAlignment(G->getAlign() ? *G->getAlign() : DL.getABITypeAlign(T));
      NG->takeName(G);
      G->replaceAllUsesWith(NG);
      G->eraseFromParent();
      S.glob++;
    }
    errs() << "freeze-layout: gep=" << S.gep << " constgep=" << S.cgep << " alloca=" << S.alloca
           << " globals=" << S.glob << " varargs-calls=" << S.varcall << " aggregate-load/store=" << S.aggmem
           << "\n";
    return PreservedAnalyses::none();
  }
};
}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "FreezeLayout", "0.1", [](PassBuilder &PB) {
            PB.registerPipelineParsingCallback(
                [](StringRef N, ModulePassManager &MPM, ArrayRef<PassBuilder::PipelineElement>) {
                  if (N == "freeze-layout") {
                    MPM.addPass(FreezeLayout());
                    return true;
                  }
                  return false;
                });
          }};
}
