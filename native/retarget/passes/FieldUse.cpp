// Pass plugin: for every defined function, the struct fields it addresses, under the module's own datalayout
// (armv7 offsets for armv7 bitcode), for matching Flash Player 35's arm64 field offsets to AIR's
// fields (native/avm1/tables/match_fields.py). Output (stdout):
//   D <function>
//   A <struct> <offset> <level>      one per GEP step into a struct with a constant index: the offset of that
//                                    field within <struct> (level 0 = the GEP's source type, 1.. = nested
//                                    members)
//   G <struct> <path> <offset>       a getelementptr instruction on <struct> with constant indices
//                                    0,<path...> (path dotted), and the byte offset it addresses (fp35lift's
//                                    field witnesses)
//   X <struct>                       a getelementptr instruction indexing <struct> by a variable (sizeof
//                                    witness)
//   L <struct>                       an alloca of <struct> (sizeof witness)
// opt-18 -load-pass-plugin=./FieldUse.so -passes=field-use -disable-output x.bc
#include "llvm/IR/PassManager.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Operator.h"
#include "llvm/IR/GetElementPtrTypeIterator.h"
#include "llvm/IR/Constants.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/raw_ostream.h"
using namespace llvm;

namespace {
void gep(const GEPOperator *G, const DataLayout &DL) {
  int level = 0;
  for (auto GTI = gep_type_begin(G), E = gep_type_end(G); GTI != E; ++GTI) {
    StructType *ST = GTI.getStructTypeOrNull();
    if (!ST) {
      continue;
    }
    auto *CI = dyn_cast<ConstantInt>(GTI.getOperand());
    if (!CI || !ST->hasName()) {
      return;
    }
    unsigned i = CI->getZExtValue();
    outs() << "A " << ST->getName() << " " << DL.getStructLayout(ST)->getElementOffset(i).getFixedValue()
           << " " << level++ << "\n";
  }
}

struct FieldUse : PassInfoMixin<FieldUse> {
  PreservedAnalyses run(Module &M, ModuleAnalysisManager &) {
    const DataLayout &DL = M.getDataLayout();
    for (Function &F : M) {
      if (F.isDeclaration()) {
        continue;
      }
      outs() << "D " << F.getName() << "\n";
      for (BasicBlock &BB : F) {
        for (Instruction &I : BB) {
          if (auto *G = dyn_cast<GEPOperator>(&I)) {
            gep(G, DL);
          }
          if (auto *GI = dyn_cast<GetElementPtrInst>(&I)) {
            auto *ST = dyn_cast<StructType>(GI->getSourceElementType());
            if (ST && ST->hasName()) {
              auto *C0 = dyn_cast<ConstantInt>(GI->getOperand(1));
              if (!C0) {
                outs() << "X " << ST->getName() << "\n";
              } else if (C0->isZero() && GI->getNumIndices() > 1) {
                bool AllConst = true;
                std::string Path;
                for (unsigned K = 2; K <= GI->getNumIndices() && AllConst; K++) {
                  auto *CI = dyn_cast<ConstantInt>(GI->getOperand(K));
                  if (!CI) {
                    AllConst = false;
                  } else {
                    Path += (Path.empty() ? "" : ".") + std::to_string(CI->getZExtValue());
                  }
                }
                APInt Off(DL.getIndexSizeInBits(0), 0);
                if (AllConst && GI->accumulateConstantOffset(DL, Off)) {
                  outs() << "G " << ST->getName() << " " << Path << " " << Off.getSExtValue() << "\n";
                }
              }
            }
          }
          if (auto *AI = dyn_cast<AllocaInst>(&I)) {
            if (auto *ST = dyn_cast<StructType>(AI->getAllocatedType()); ST && ST->hasName()) {
              outs() << "L " << ST->getName() << "\n";
            }
          }
          for (Value *Op : I.operands()) {
            if (auto *G = dyn_cast<GEPOperator>(Op); G && isa<ConstantExpr>(Op)) {
              gep(G, DL);
            }
          }
        }
      }
    }
    return PreservedAnalyses::all();
  }
};
}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "FieldUse", "1", [](PassBuilder &PB) {
            PB.registerPipelineParsingCallback(
                [](StringRef N, ModulePassManager &MPM, ArrayRef<PassBuilder::PipelineElement>) {
                  if (N == "field-use") {
                    MPM.addPass(FieldUse());
                    return true;
                  }
                  return false;
                });
          }};
}
