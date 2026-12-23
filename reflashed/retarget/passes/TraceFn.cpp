// Pass plugin "trace-fn": a call to reflashed_trace("<name>") at the entry of every defined function whose
// (mangled) name matches the regular expression in AIR_TRACE. A debugging aid: retarget.sh runs it when
// AIR_TRACE is set.
//   AIR_TRACE='^_ZN10CorePlayer' bash reflashed/retarget/retarget.sh bc7/splayer.bc wa
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Module.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/PassPlugin.h"
#include <cstdlib>
#include <regex>
using namespace llvm;

namespace {
struct TraceFn : PassInfoMixin<TraceFn> {
  PreservedAnalyses run(Module &M, ModuleAnalysisManager &) {
    const char *re = getenv("AIR_TRACE");
    if (!re || !*re) {
      return PreservedAnalyses::all();
    }
    std::regex R(re);
    LLVMContext &C = M.getContext();
    FunctionCallee T = M.getOrInsertFunction("reflashed_trace", Type::getVoidTy(C),
                                             PointerType::getUnqual(C));
    unsigned n = 0;
    for (Function &F : M) {
      if (F.isDeclaration() || F.getName() == "reflashed_trace" || !std::regex_search(F.getName().str(), R)) {
        continue;
      }
      IRBuilder<> B(&*F.getEntryBlock().getFirstInsertionPt());
      B.CreateCall(T, {B.CreateGlobalStringPtr(F.getName(), "trace.name")});
      n++;
    }
    errs() << "trace-fn: " << n << " functions\n";
    return n ? PreservedAnalyses::none() : PreservedAnalyses::all();
  }
};
}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "TraceFn", "1", [](PassBuilder &PB) {
            PB.registerPipelineParsingCallback(
                [](StringRef N, ModulePassManager &MPM, ArrayRef<PassBuilder::PipelineElement>) {
                  if (N == "trace-fn") {
                    MPM.addPass(TraceFn());
                    return true;
                  }
                  return false;
                });
          }};
}
