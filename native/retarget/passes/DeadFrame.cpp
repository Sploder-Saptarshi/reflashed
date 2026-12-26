// Drops the writes to lifted frames that nothing can see.
//
// fp35lift makes frame accesses volatile so that callees and MMgc's conservative stack scan see what lifted
// code keeps there. forward_frame.py makes the reads plain, after which opt leaves many slots that are only
// written: the helpers it inlines into HandleDoActions bring theirs along. Such a write is seen only if the
// collector can run before the slot ends or is written again, so it goes when no call that could collect
// comes first.
//
//   opt -load-pass-plugin=./DeadFrame.so -passes=dead-frame in.ll -o out.ll     (after -O2, before
//   retarget.sh)
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/IR/CFG.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PassManager.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Support/raw_ostream.h"
using namespace llvm;

namespace {

using Quiet = SmallPtrSet<const Function *, 32>;

// a call that may reach the collector: anything but intrinsics, the assert report (a printf,
// platform/script/avm1.c) and the functions of this module that make no such call
bool mayCollect(const Instruction &instruction, const Quiet &quiet) {
  const auto *call = dyn_cast<CallBase>(&instruction);
  if (!call) {
    return false;
  }
  const Function *callee = call->getCalledFunction();
  if (!callee) {
    return true;
  }
  return !(callee->isIntrinsic() || callee->getName() == "_Z12mpi_debugstrPKc" || quiet.count(callee));
}

Quiet findQuiet(const Module &module) {
  Quiet quiet;
  for (const Function &function : module) {
    if (!function.isDeclaration()) {
      quiet.insert(&function);
    }
  }
  for (bool changed = true; changed;) {
    changed = false;
    for (const Function &function : module) {
      if (!quiet.count(&function)) {
        continue;
      }
      for (const BasicBlock &block : function) {
        if (any_of(block, [&](const Instruction &i) { return mayCollect(i, quiet); })) {
          quiet.erase(&function);
          changed = true;
          break;
        }
      }
    }
  }
  return quiet;
}

// only written, and only ever as a whole or from its start
bool onlyWritten(const AllocaInst &slot) {
  return all_of(slot.users(), [&](const User *user) {
    if (const auto *store = dyn_cast<StoreInst>(user)) {
      return store->getPointerOperand() == &slot && store->getValueOperand() != &slot;
    }
    const auto *intrinsic = dyn_cast<IntrinsicInst>(user);
    return intrinsic && intrinsic->isLifetimeStartOrEnd();
  });
}

bool seen(const StoreInst &store, const AllocaInst &slot, const Quiet &quiet) {
  const DataLayout &layout = store.getModule()->getDataLayout();
  const uint64_t size = layout.getTypeStoreSize(store.getValueOperand()->getType());
  SmallPtrSet<const BasicBlock *, 32> visited;
  SmallVector<const Instruction *, 16> starts{store.getNextNode()};
  while (!starts.empty()) {
    const Instruction *at = starts.pop_back_val();
    bool ended = false;
    for (; at && !ended; at = at->getNextNode()) {
      if (mayCollect(*at, quiet)) {
        return true;
      }
      if (const auto *intrinsic = dyn_cast<IntrinsicInst>(at)) {
        ended = intrinsic->isLifetimeStartOrEnd() && intrinsic->getArgOperand(1) == &slot;
      } else if (const auto *next = dyn_cast<StoreInst>(at)) {
        ended = next->getPointerOperand() == &slot &&
                layout.getTypeStoreSize(next->getValueOperand()->getType()) >= size;
      }
      if (at->isTerminator() && !ended) {
        for (const BasicBlock *successor : successors(at)) {
          if (visited.insert(successor).second) {
            starts.push_back(&successor->front());
          }
        }
      }
    }
  }
  return false;
}

struct DeadFramePass : PassInfoMixin<DeadFramePass> {
  PreservedAnalyses run(Module &module, ModuleAnalysisManager &) {
    const Quiet quiet = findQuiet(module);
    SmallVector<StoreInst *, 0> dead;
    for (Function &function : module) {
      if (!function.getName().starts_with("fp35") && !function.getName().contains("HandleDoActions")) {
        continue;
      }
      for (BasicBlock &block : function) {
        for (Instruction &instruction : block) {
          auto *store = dyn_cast<StoreInst>(&instruction);
          if (!store || !store->isVolatile()) {
            continue;
          }
          const auto *slot = dyn_cast<AllocaInst>(store->getPointerOperand());
          if (slot && onlyWritten(*slot) && !seen(*store, *slot, quiet)) {
            dead.push_back(store);
          }
        }
      }
    }
    for (StoreInst *store : dead) {
      store->eraseFromParent();
    }
    errs() << "dead-frame: stores=" << dead.size() << "\n";
    return PreservedAnalyses::none();
  }
};

}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "DeadFrame", "1", [](PassBuilder &builder) {
            builder.registerPipelineParsingCallback(
                [](StringRef name, ModulePassManager &passes, ArrayRef<PassBuilder::PipelineElement>) {
                  if (name != "dead-frame") {
                    return false;
                  }
                  passes.addPass(DeadFramePass());
                  return true;
                });
          }};
}
