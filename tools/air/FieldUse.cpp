// Pass plugin: for every defined function, the struct fields it addresses, under the module's own datalayout
// (armv7 offsets for bc7/, arm64 for a64/), for matching Flash Player 35's arm64 field offsets to AIR's fields
// (tools/air/fieldmatch.py). Output (stdout):
//   D <function>
//   A <struct> <offset> <level>      one per GEP step into a struct with a constant index: the offset of that field
//                                    within <struct> (level 0 = the GEP's source type, 1.. = nested members)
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
    if (!ST) continue;
    auto *CI = dyn_cast<ConstantInt>(GTI.getOperand());
    if (!CI || !ST->hasName()) return;
    unsigned i = CI->getZExtValue();
    outs() << "A " << ST->getName() << " " << DL.getStructLayout(ST)->getElementOffset(i).getFixedValue() << " " << level++ << "\n";
  }
}
struct FieldUse : PassInfoMixin<FieldUse> {
  PreservedAnalyses run(Module &M, ModuleAnalysisManager &) {
    const DataLayout &DL = M.getDataLayout();
    for (Function &F : M) {
      if (F.isDeclaration()) continue;
      outs() << "D " << F.getName() << "\n";
      for (BasicBlock &BB : F)
        for (Instruction &I : BB) {
          if (auto *G = dyn_cast<GEPOperator>(&I)) gep(G, DL);
          for (Value *Op : I.operands())
            if (auto *G = dyn_cast<GEPOperator>(Op); G && isa<ConstantExpr>(Op)) gep(G, DL);
        }
    }
    return PreservedAnalyses::all();
  }
};
}

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "FieldUse", "1", [](PassBuilder &PB) {
    PB.registerPipelineParsingCallback([](StringRef N, ModulePassManager &MPM, ArrayRef<PassBuilder::PipelineElement>) {
      if (N == "field-use") { MPM.addPass(FieldUse()); return true; }
      return false;
    });
  }};
}
