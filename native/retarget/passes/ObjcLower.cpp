// Pass plugin "objc-lower": make AIR's Objective-C (Apple non-fragile ABI, armv7) runnable on the wasm
// runtime in native/apple/. Run before freeze-layout.
//   - objc_msgSend[_stret](...) / objc_msgSendSuper2[_stret](...) become an IMP lookup
//     (objc_msg_lookup / objc_msg_lookup_super2) and a direct indirect call with the call site's own
//     signature; a nil receiver selects a per-signature function that returns zero.
//   - Selector name strings (OBJC_METH_VAR_NAME_*) become linkonce_odr "objc.sel.<name>" globals, so a
//     selector has one address across modules: selector refs, method lists and @selector() compare by
//     pointer.
//   - The module's class / category lists (normally found through Mach-O sections) are handed to
//     objc_register_module() from a global constructor.
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PassManager.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/Utils/ModuleUtils.h"
#include <string>
#include <vector>
using namespace llvm;

namespace {

const char *const SelectorPrefix = "objc.sel.";

// The name that a selector operand stands for; empty: unknown
StringRef selectorName(Value *selector) {
  const StringRef prefix = SelectorPrefix;
  auto *load = dyn_cast<LoadInst>(selector);
  auto *reference = load ? dyn_cast<GlobalVariable>(load->getPointerOperand()->stripPointerCasts()) : nullptr;
  if (!reference || !reference->hasInitializer()) {
    return "";
  }
  auto *name = dyn_cast<GlobalVariable>(reference->getInitializer()->stripPointerCasts());
  return name && name->getName().starts_with(prefix) ? name->getName().drop_front(prefix.size()) : "";
}

// How many arguments Foundation's variadic methods have after self and _cmd before the variable ones;
// 0: isn't one
unsigned countFixedArguments(StringRef selector) {
  return StringSwitch<unsigned>(selector)
      .Cases("stringWithFormat:", "initWithFormat:", "appendFormat:", "stringByAppendingFormat:", 1)
      .Cases("localizedStringWithFormat:", "predicateWithFormat:", "logWithFormat:", 1)
      .Cases("arrayWithObjects:", "initWithObjects:", "setWithObjects:", "orderedSetWithObjects:", 1)
      .Cases("dictionaryWithObjectsAndKeys:", "initWithObjectsAndKeys:", 1)
      .Cases("initWithFormat:locale:", "raise:format:", 2)
      .Default(0);
}

class Lowering {
public:
  explicit Lowering(Module &module) : module(module), context(module.getContext()) {}

  void run() {
    unsigned selectorCount = shareSelectors();
    std::vector<CallBase *> sends = findSends();
    for (CallBase *send : sends) {
      lowerSend(send);
    }
    MetadataList classes = findList("OBJC_LABEL_CLASS_$"), categories = findList("OBJC_LABEL_CATEGORY_$");
    bool isRegistered = classes.size || categories.size;
    if (isRegistered) {
      registerModule({classes, categories, findList("OBJC_LABEL_NONLAZY_CLASS_$"),
                      findList("OBJC_LABEL_NONLAZY_CATEGORY_$")});
    }
    if (!sends.empty() || selectorCount || isRegistered) {
      errs() << "objc-lower: sends=" << sends.size() << " selectors=" << selectorCount
             << " variadic-fixed=" << variadicCount << " classes=" << classes.size
             << " categories=" << categories.size << "\n";
    }
  }

private:
  struct MetadataList {
    Constant *items;
    unsigned size;
  };

  unsigned shareSelectors() {
    std::vector<GlobalVariable *> names;
    for (GlobalVariable &global : module.globals()) {
      if (global.getName().starts_with("OBJC_METH_VAR_NAME_") && global.hasInitializer()) {
        names.push_back(&global);
      }
    }
    unsigned count = 0;
    for (GlobalVariable *name : names) {
      auto *text = dyn_cast<ConstantDataArray>(name->getInitializer());
      if (!text || !text->isCString()) {
        continue;
      }
      std::string sharedName = SelectorPrefix + text->getAsCString().str();
      GlobalVariable *shared = module.getGlobalVariable(sharedName, /*AllowInternal=*/true);
      if (!shared) {
        shared = new GlobalVariable(module, text->getType(), /*isConstant=*/true,
                                    GlobalValue::LinkOnceODRLinkage, text, sharedName);
        shared->setAlignment(Align(1));
      }
      name->replaceAllUsesWith(shared);
      name->eraseFromParent();
      count++;
    }
    return count;
  }

  std::vector<CallBase *> findSends() {
    std::vector<CallBase *> sends;
    for (Function &function : module) {
      for (Instruction &instruction : instructions(function)) {
        auto *call = dyn_cast<CallBase>(&instruction);
        auto *callee = call ? dyn_cast<Function>(call->getCalledOperand()) : nullptr;
        if (callee && StringSwitch<bool>(callee->getName())
                          .Cases("objc_msgSend", "objc_msgSend_stret", true)
                          .Cases("objc_msgSendSuper2", "objc_msgSendSuper2_stret", true)
                          .Default(false)) {
          sends.push_back(call);
        }
      }
    }
    return sends;
  }

  void lowerSend(CallBase *send) {
    StringRef sender = cast<Function>(send->getCalledOperand())->getName();
    // the address for a returned structure comes first; the selector follows the receiver
    // (or the objc_super*)
    unsigned receiverIndex = sender.ends_with("_stret") ? 1 : 0;
    Value *receiver = send->getArgOperand(receiverIndex), *selector = send->getArgOperand(receiverIndex + 1);
    FunctionType *variadicType = findVariadicType(send, selector, receiverIndex + 2);

    IRBuilder<> builder(send);
    Value *method;
    if (sender.contains("Super2")) {
      method = builder.CreateCall(lookUpSuper, {receiver, selector});
      send->setArgOperand(receiverIndex,
                          builder.CreateLoad(pointerType, receiver));  // objc_super { receiver, class }
    } else {
      Value *found = builder.CreateCall(lookUp, {receiver, selector});
      Function *forNil = nilFunction(variadicType ? variadicType : send->getFunctionType());
      method = builder.CreateSelect(builder.CreateIsNull(receiver), forNil, found);
    }
    send->setCalledOperand(method);
    if (variadicType) {
      remakeAsVariadic(send, variadicType, method);
      variadicCount++;
    }
  }

  // Of a variadic method that is sent where its declaration wasn't visible: armv7 passes the variable
  // arguments as plain ones, but wasm needs them in the vararg buffer. Null: isn't one
  static FunctionType *findVariadicType(const CallBase *send, Value *selector, unsigned hiddenCount) {
    FunctionType *type = send->getFunctionType();
    unsigned fixedCount = type->isVarArg() ? 0 : countFixedArguments(selectorName(selector));
    if (!fixedCount || type->getNumParams() <= hiddenCount + fixedCount) {
      return nullptr;
    }
    return FunctionType::get(type->getReturnType(), type->params().take_front(hiddenCount + fixedCount),
                             true);
  }

  static void remakeAsVariadic(CallBase *send, FunctionType *type, Value *method) {
    std::vector<Value *> arguments(send->arg_begin(), send->arg_end());
    CallBase *remade;
    if (auto *invoke = dyn_cast<InvokeInst>(send)) {
      remade = InvokeInst::Create(type, method, invoke->getNormalDest(), invoke->getUnwindDest(), arguments,
                                  "", send);
    } else {
      remade = CallInst::Create(type, method, arguments, "", send);
    }
    remade->setCallingConv(send->getCallingConv());
    send->replaceAllUsesWith(remade);
    remade->takeName(send);
    send->eraseFromParent();
  }

  // Returns zero, as a message to nil does
  Function *nilFunction(FunctionType *type) {
    Function *&function = nilFunctions[type];
    if (!function) {
      std::string name = "objc.nil." + std::to_string(nilFunctions.size() - 1);
      function = Function::Create(type, GlobalValue::InternalLinkage, name, &module);
      IRBuilder<> builder(BasicBlock::Create(context, "", function));
      Type *result = type->getReturnType();
      if (result->isVoidTy()) {
        builder.CreateRetVoid();
      } else {
        builder.CreateRet(Constant::getNullValue(result));
      }
    }
    return function;
  }

  MetadataList findList(StringRef name) {
    GlobalVariable *list = module.getGlobalVariable(name, /*AllowInternal=*/true);
    if (!list || !list->hasInitializer()) {
      return {ConstantPointerNull::get(pointerType), 0};
    }
    return {list, unsigned(cast<ArrayType>(list->getValueType())->getNumElements())};
  }

  void registerModule(ArrayRef<MetadataList> lists) {
    FunctionType *constructorType = FunctionType::get(Type::getVoidTy(context), false);
    SmallVector<Type *, 8> types;
    SmallVector<Value *, 8> arguments;
    for (const MetadataList &list : lists) {
      types.append({pointerType, Type::getInt32Ty(context)});
      arguments.append({list.items, ConstantInt::get(Type::getInt32Ty(context), list.size)});
    }
    FunctionCallee callee = module.getOrInsertFunction(
        "objc_register_module", FunctionType::get(Type::getVoidTy(context), types, false));
    Function *constructor = Function::Create(constructorType, GlobalValue::InternalLinkage,
                                             "objc.module.init", &module);
    IRBuilder<> builder(BasicBlock::Create(context, "", constructor));
    builder.CreateCall(callee, arguments);
    builder.CreateRetVoid();
    const int priority = 101;  // before the module's own constructors
    appendToGlobalCtors(module, constructor, priority);
  }

  Module &module;
  LLVMContext &context;
  PointerType *const pointerType = PointerType::getUnqual(context);
  const FunctionCallee lookUp = module.getOrInsertFunction("objc_msg_lookup", pointerType, pointerType,
                                                           pointerType);
  const FunctionCallee lookUpSuper = module.getOrInsertFunction("objc_msg_lookup_super2", pointerType,
                                                                pointerType, pointerType);
  DenseMap<FunctionType *, Function *> nilFunctions;
  unsigned variadicCount = 0;
};

struct ObjcLower : PassInfoMixin<ObjcLower> {
  PreservedAnalyses run(Module &module, ModuleAnalysisManager &) {
    Lowering(module).run();
    return PreservedAnalyses::none();
  }
};

}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "ObjcLower", "0.1", [](PassBuilder &builder) {
            builder.registerPipelineParsingCallback(
                [](StringRef name, ModulePassManager &manager, ArrayRef<PassBuilder::PipelineElement>) {
                  if (name != "objc-lower") {
                    return false;
                  }
                  manager.addPass(ObjcLower());
                  return true;
                });
          }};
}
