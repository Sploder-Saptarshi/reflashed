// Pass "arm-asm-fix": takes the ARM assembly and the NEON intrinsics out of AIR's player code.
//
// - Pieces of inline assembly that snippets.cpp knows become plain IR.
// - A function with any other, or one that uses a routine which exists as assembly only, gets its body from
// AIR's arm64
//   build, which calls plain C++ there (arm64_bodies.cpp).
// - NEON intrinsics become vectors (neon.cpp).
// - What is left becomes a call of reflashed_asm_trap(id), so that the module still links and the rest of it
// works.
//
// Run before freeze-layout. AIR_NEON=1 lets the NEON code run; AIR_ASMONLY is the list of the routines
// without bitcode; AIR_A64 the folder of the arm64 modules.
#include "arm64_bodies.h"
#include "asm_fix.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Analysis/ConstantFolding.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/PassManager.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/Utils/Local.h"
using namespace llvm;

namespace {

using Functions = SetVector<Function *>;

enum TrapId { NEON_FUNCTION = 1, NO_ARM64_BODY = 2 };  // others: the assembly's hash

std::vector<CallInst *> callsIn(Module &module, function_ref<bool(CallInst *)> wanted) {
  std::vector<CallInst *> calls;
  for (Function &function : module) {
    for (Instruction &instruction : instructions(function)) {
      auto *call = dyn_cast<CallInst>(&instruction);
      if (call && wanted(call)) {
        calls.push_back(call);
      }
    }
  }
  return calls;
}

bool isAssembly(CallInst *call) {
  return call->isInlineAsm();
}

bool callsNamed(CallInst *call, StringRef start) {
  Function *callee = call->getCalledFunction();
  return callee && callee->getName().starts_with(start);
}

/** The routines that AIR's armv7 build has as assembly only: native/retarget/assembly-only.txt */
StringSet<> readAssemblyOnly() {
  StringSet<> names;
  const char *file = getenv("AIR_ASMONLY");
  auto buffer = file ? MemoryBuffer::getFile(file) : std::errc::no_such_file_or_directory;
  if (buffer) {
    SmallVector<StringRef, 64> lines;
    (*buffer)->getBuffer().split(lines, '\n', -1, false);
    for (StringRef line : lines) {
      if (!line.trim().empty()) {
        names.insert(line.trim());
      }
    }
  }
  return names;
}

/** Folds the branches whose conditions are constant now, and removes the code they skip */
void foldBranches(Function &function) {
  const DataLayout &layout = function.getParent()->getDataLayout();
  bool changed = true;
  while (changed) {
    changed = false;
    for (BasicBlock &block : function) {
      auto *branch = dyn_cast<BranchInst>(block.getTerminator());
      auto *compare = branch && branch->isConditional() ? dyn_cast<ICmpInst>(branch->getCondition())
                                                        : nullptr;
      auto *left = compare ? dyn_cast<Constant>(compare->getOperand(0)) : nullptr;
      auto *right = compare ? dyn_cast<Constant>(compare->getOperand(1)) : nullptr;
      if (left && right) {
        if (Constant *result = ConstantFoldCompareInstOperands(compare->getPredicate(), left, right,
                                                               layout)) {
          branch->setCondition(result);
          changed = true;
        }
      }
      changed |= ConstantFoldTerminator(&block);
    }
    changed |= removeUnreachableBlocks(function);
  }
}

class AssemblyRemover {
public:
  explicit AssemblyRemover(Module &module)
      : module(module), assemblyOnly(readAssemblyOnly()),
        trap(module.getOrInsertFunction("reflashed_asm_trap", Type::getVoidTy(module.getContext()),
                                        Type::getInt32Ty(module.getContext()))) {}

  void run() {
    if (GlobalVariable *flag = module.getGlobalVariable("gUseNEON")) {
      chooseCode(flag);
    }
    replaceAssembly();
    replaceNeon();
    report();
  }

private:
  /**
   * AIR chooses its NEON code at run time by gUseNEON (raster.cpp sets it on ARM). It is on here, but in
   * functions whose NEON code cannot run: those take the plain path, for good.
   */
  void chooseCode(GlobalVariable *flag) {
    const char *setting = getenv("AIR_NEON");
    bool useNeon = setting && *setting == '1';
    Functions plain;
    if (useNeon) {
      plain = functionsWithoutNeon();
      if (flag->hasInitializer()) {
        flag->setInitializer(ConstantInt::get(flag->getValueType(), 1));
      }
    }
    auto isPlain = [&](Function *function) { return !useNeon || plain.contains(function); };

    for (User *user : make_early_inc_range(flag->users())) {
      auto *instruction = dyn_cast<Instruction>(user);
      if (!instruction || !isPlain(instruction->getFunction())) {
        continue;
      }
      if (auto *load = dyn_cast<LoadInst>(instruction)) {
        load->replaceAllUsesWith(ConstantInt::get(load->getType(), 0));
        load->eraseFromParent();
      } else if (isa<StoreInst>(instruction)) {
        instruction->eraseFromParent();
      }
    }
    for (Function &function : module) {
      if (!function.isDeclaration() && isPlain(&function)) {
        foldBranches(function);
      }
    }
  }

  /** Those with assembly that has no port or an intrinsic that neon.cpp does not have, and those that call
   * such a one */
  Functions functionsWithoutNeon() {
    Functions without;
    for (CallInst *call : callsIn(module, isAssembly)) {
      Function *function = call->getFunction();
      if (!replaceSnippet(call)) {
        without.insert(function);
      }
    }
    Functions unusable = without;
    for (Function &function : module) {
      StringRef name = function.getName();
      if (function.isDeclaration() && !function.isIntrinsic() &&
          (assemblyOnly.contains(name) || name.contains("_NEON") || name.contains("_Neon"))) {
        unusable.insert(&function);
      }
    }
    for (CallInst *call : callsIn(module, [&](CallInst *call) {
           return unusable.contains(call->getCalledFunction()) ||
                  (callsNamed(call, "llvm.arm.") && !canLowerNeon(call));
         })) {
      without.insert(call->getFunction());
    }
    return without;
  }

  void replaceAssembly() {
    std::vector<std::pair<CallInst *, Function *>> left;
    Functions unported;
    for (CallInst *call : callsIn(module, isAssembly)) {
      Function *function = call->getFunction();
      if (replaceSnippet(call)) {
        ported++;
      } else {
        left.push_back({call, function});
        unported.insert(function);
      }
    }
    addUsersOfAssemblyOnly(unported);

    // from here on the calls in functions with another body, or none, are gone
    Functions replaced = takeArm64Bodies(unported);
    for (auto [call, function] : left) {
      if (!replaced.contains(function)) {
        trapInstead(call);
      }
    }
  }

  /** Functions that call these routines, or store them in tables of functions, which may be constant vectors
   */
  void addUsersOfAssemblyOnly(Functions &functions) {
    for (Function &routine : module) {
      if (!assemblyOnly.contains(routine.getName())) {
        continue;
      }
      std::vector<User *> users(routine.user_begin(), routine.user_end());
      while (!users.empty()) {
        User *user = users.back();
        users.pop_back();
        if (auto *instruction = dyn_cast<Instruction>(user)) {
          if (instruction->getFunction() != &routine) {
            functions.insert(instruction->getFunction());
          }
        } else if (isa<Constant>(user) && !isa<GlobalValue>(user)) {
          users.insert(users.end(), user->user_begin(), user->user_end());
        } else {
          errs() << "arm-asm-fix: " << routine.getName() << " used outside a function\n";
        }
      }
    }
  }

  /** Returns those that do not have their old body any more */
  Functions takeArm64Bodies(const Functions &functions) {
    Functions replaced;
    const char *folder = getenv("AIR_A64");
    if (!folder || functions.empty()) {
      return replaced;
    }
    Arm64Bodies arm64(module,
                      (folder + Twine('/') + sys::path::filename(module.getModuleIdentifier())).str());
    for (Function *function : functions) {
      if (arm64.replace(*function)) {
        fromArm64++;
        replaced.insert(function);
      } else if (function->isDeclaration()) {
        trapBody(*function, NO_ARM64_BODY);
        trapped++;
        replaced.insert(function);
      }
    }
    return replaced;
  }

  void replaceNeon() {
    for (CallInst *call :
         callsIn(module, [](CallInst *call) { return callsNamed(call, "llvm.arm.neon."); })) {
      if (Value *result = lowerNeon(call)) {
        if (!call->getType()->isVoidTy()) {
          call->replaceAllUsesWith(result);
        }
        call->eraseFromParent();
        neonCalls++;
      }
    }
    Functions left;
    for (CallInst *call : callsIn(module, [](CallInst *call) { return callsNamed(call, "llvm.arm."); })) {
      left.insert(call->getFunction());
    }
    for (Function *function : left) {
      function->deleteBody();
      trapBody(*function, NEON_FUNCTION);
      function->setLinkage(GlobalValue::ExternalLinkage);
      neonFunctions++;
    }
  }

  // ---- traps

  void trapInstead(CallInst *call) {
    std::string assembly = assemblyOf(call);
    uint32_t hash = 2166136261u;  // FNV-1a
    for (unsigned char c : assembly) {
      hash = (hash ^ c) * 16777619u;
    }
    hash &= 0x7fffffff;
    IRBuilder<> build(call);
    build.CreateCall(trap, {build.getInt32(hash)});
    if (!call->getType()->isVoidTy()) {
      call->replaceAllUsesWith(PoisonValue::get(call->getType()));
    }
    errs() << "arm-asm-fix: trap id=" << hash << " in " << call->getFunction()->getName() << "\n";
    call->eraseFromParent();
    trapped++;
    trappedAssembly[assembly.substr(0, 24)]++;
  }

  void trapBody(Function &function, TrapId id) {
    IRBuilder<> build(
        BasicBlock::Create(module.getContext(), id == NEON_FUNCTION ? "neon" : "nograft", &function));
    build.CreateCall(trap, {build.getInt32(id)});
    build.CreateUnreachable();
  }

  void report() {
    if (!(ported || trapped || neonFunctions || fromArm64 || neonCalls)) {
      return;
    }
    errs() << "arm-asm-fix: fixed=" << ported << " grafted=" << fromArm64 << " trapped=" << trapped
           << " neon-lowered=" << neonCalls << " neon-functions=" << neonFunctions;
    for (auto &[assembly, count] : trappedAssembly) {
      errs() << " [" << assembly << " x" << count << "]";
    }
    errs() << "\n";
  }

  Module &module;
  StringSet<> assemblyOnly;
  FunctionCallee trap;
  unsigned ported = 0, fromArm64 = 0, trapped = 0, neonCalls = 0, neonFunctions = 0;
  std::map<std::string, unsigned> trappedAssembly;
};

struct AsmFix : PassInfoMixin<AsmFix> {
  PreservedAnalyses run(Module &module, ModuleAnalysisManager &) {
    // A few of AIR's modules were built with -O0: later passes (lowerinvoke) would skip their functions
    for (Function &function : module) {
      function.removeFnAttr(Attribute::OptimizeNone);
    }
    AssemblyRemover(module).run();
    return PreservedAnalyses::none();
  }
};

}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "AsmFix", "0.1", [](PassBuilder &builder) {
            builder.registerPipelineParsingCallback(
                [](StringRef name, ModulePassManager &passes, ArrayRef<PassBuilder::PipelineElement>) {
                  if (name != "arm-asm-fix") {
                    return false;
                  }
                  passes.addPass(AsmFix());
                  return true;
                });
          }};
}
