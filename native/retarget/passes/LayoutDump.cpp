// Pass plugin: print every identified struct type's layout under the module's own datalayout, for building
// the arm64 -> armv7 field offset map (native/avm1/tables/map_layouts.py). Output (stdout), one record per
//   struct: S <name> <size> <align> <nfields> <packed> F <index> <offset> <alloc size> <type>
// opt-18 -load-pass-plugin=./LayoutDump.so -passes=layout-dump -disable-output x.bc
#include "llvm/IR/PassManager.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/raw_ostream.h"
using namespace llvm;

namespace {
struct LayoutDump : PassInfoMixin<LayoutDump> {
  PreservedAnalyses run(Module &M, ModuleAnalysisManager &) {
    const DataLayout &DL = M.getDataLayout();
    for (StructType *ST : M.getIdentifiedStructTypes()) {
      if (ST->isOpaque() || !ST->hasName() || !ST->isSized()) {
        continue;
      }
      const StructLayout *SL = DL.getStructLayout(ST);
      outs() << "S " << ST->getName() << " " << SL->getSizeInBytes() << " " << DL.getABITypeAlign(ST).value()
             << " " << ST->getNumElements() << " " << (ST->isPacked() ? 1 : 0) << "\n";
      for (unsigned i = 0; i < ST->getNumElements(); i++) {
        Type *T = ST->getElementType(i);
        std::string s;
        raw_string_ostream os(s);
        if (auto *E = dyn_cast<StructType>(T); E && E->hasName()) {
          os << "%" << E->getName();
        } else if (auto *A = dyn_cast<ArrayType>(T)) {
          os << "[" << A->getNumElements() << " x ";
          Type *El = A->getElementType();
          if (auto *E = dyn_cast<StructType>(El); E && E->hasName()) {
            os << "%" << E->getName();
          } else {
            El->print(os);
          }
          os << "]";
        } else {
          T->print(os);
        }
        outs() << "F " << i << " " << SL->getElementOffset(i).getFixedValue() << " "
               << DL.getTypeAllocSize(T).getFixedValue() << " " << os.str() << "\n";
      }
    }
    return PreservedAnalyses::all();
  }
};
}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "LayoutDump", "1", [](PassBuilder &PB) {
            PB.registerPipelineParsingCallback(
                [](StringRef N, ModulePassManager &MPM, ArrayRef<PassBuilder::PipelineElement>) {
                  if (N == "layout-dump") {
                    MPM.addPass(LayoutDump());
                    return true;
                  }
                  return false;
                });
          }};
}
