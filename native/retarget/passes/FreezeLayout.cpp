// Freezes the memory layout of the source (armv7 iOS) into explicit byte offsets, so that the module can be
// retargeted to wasm32 without silently changing the offsets of fields. It runs while the module still has
// its original data layout:
//   opt -load-pass-plugin=./FreezeLayout.so -passes=freeze-layout
#include "llvm/ADT/STLExtras.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/GetElementPtrTypeIterator.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PassManager.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Support/raw_ostream.h"
using namespace llvm;

namespace {

class LayoutFreezer {
public:
  explicit LayoutFreezer(Module &module)
      : module(module), context(module.getContext()), layout(module.getDataLayout()) {}

  void run() {
    for (Function &function : module) {
      for (Instruction &instruction : make_early_inc_range(instructions(function))) {
        if (auto *call = dyn_cast<CallInst>(&instruction)) {
          splitVariadicArguments(call);
        }
      }
    }
    for (Function &function : module) {
      for (Instruction &instruction : make_early_inc_range(instructions(function))) {
        if (auto *address = dyn_cast<GetElementPtrInst>(&instruction)) {
          freezeAddress(address);
        } else if (auto *variable = dyn_cast<AllocaInst>(&instruction)) {
          freezeVariable(variable);
        } else {
          countAggregateAccess(instruction);
        }
      }
    }
    for (Function &function : module) {
      for (Instruction &instruction : instructions(function)) {
        freezeConstantOperands(instruction);
      }
    }
    for (GlobalVariable &global : make_early_inc_range(module.globals())) {
      freezeGlobal(&global);
    }
  }

  void printCounts() const {
    errs() << "freeze-layout: gep=" << counts.addresses << " constgep=" << counts.constantAddresses
           << " alloca=" << counts.variables << " globals=" << counts.globals
           << " varargs-calls=" << counts.variadicCalls
           << " aggregate-load/store=" << counts.aggregateAccesses << "\n";
  }

private:
  // ---- Calls with variable arguments: a 64-bit one becomes two of 32, so that wasm's buffer of them gets
  // armv7's slots of 4 bytes

  bool isWide(const Value *argument) const { return layout.getTypeStoreSize(argument->getType()) == 8; }

  void splitVariadicArguments(CallInst *call) {
    FunctionType *type = call->getFunctionType();
    auto variable = drop_begin(call->args(), type->getNumParams());
    if (!type->isVarArg() || none_of(variable, [&](const Use &argument) { return isWide(argument); })) {
      return;
    }
    IRBuilder<> builder(call);
    SmallVector<Value *, 16> arguments(call->arg_begin(), call->arg_begin() + type->getNumParams());
    for (Value *argument : variable) {
      if (!isWide(argument) || argument->getType()->isVectorTy()) {
        arguments.push_back(argument);
        continue;
      }
      Value *bits = argument->getType()->isIntegerTy()
                        ? argument
                        : builder.CreateBitCast(argument, builder.getInt64Ty());
      arguments.push_back(builder.CreateTrunc(bits, builder.getInt32Ty()));
      arguments.push_back(builder.CreateTrunc(builder.CreateLShr(bits, 32), builder.getInt32Ty()));
    }
    CallInst *split = builder.CreateCall(type, call->getCalledOperand(), arguments);
    split->setCallingConv(call->getCallingConv());
    split->setTailCallKind(call->getTailCallKind());
    call->replaceAllUsesWith(split);
    call->eraseFromParent();
    counts.variadicCalls++;
  }

  // ---- Addresses of fields and elements, and variables on the stack

  Value *createByteAddress(IRBuilder<> &builder, GEPOperator *address) const {
    Type *int32 = builder.getInt32Ty();
    Value *variableOffset = nullptr;
    int64_t constantOffset = 0;
    for (auto step = gep_type_begin(address), end = gep_type_end(address); step != end; ++step) {
      Value *index = step.getOperand();
      if (StructType *structure = step.getStructTypeOrNull()) {
        uint64_t field = cast<ConstantInt>(index)->getZExtValue();
        constantOffset += layout.getStructLayout(structure)->getElementOffset(field);
        continue;
      }
      int64_t size = layout.getTypeAllocSize(step.getIndexedType());
      if (auto *constant = dyn_cast<ConstantInt>(index)) {
        constantOffset += constant->getSExtValue() * size;
        continue;
      }
      Value *offset = builder.CreateSExtOrTrunc(index, int32);
      if (size != 1) {
        offset = builder.CreateMul(offset, ConstantInt::get(int32, size));
      }
      variableOffset = variableOffset ? builder.CreateAdd(variableOffset, offset) : offset;
    }
    Value *offset = ConstantInt::get(int32, constantOffset);
    if (variableOffset) {
      offset = constantOffset ? builder.CreateAdd(variableOffset, offset) : variableOffset;
    }
    return builder.CreateGEP(builder.getInt8Ty(), address->getPointerOperand(), offset, "",
                             address->isInBounds());
  }

  void freezeAddress(GetElementPtrInst *address) {
    if (address->getSourceElementType()->isIntegerTy(8) || address->getType()->isVectorTy()) {
      return;
    }
    IRBuilder<> builder(address);
    replace(address, createByteAddress(builder, cast<GEPOperator>(address)));
    counts.addresses++;
  }

  void freezeVariable(AllocaInst *variable) {
    Type *type = variable->getAllocatedType();
    if (!type->isAggregateType() || !type->isSized()) {
      return;
    }
    IRBuilder<> builder(variable);
    AllocaInst *bytes = builder.CreateAlloca(bytesOfSize(layout.getTypeAllocSize(type)),
                                             variable->getArraySize());
    bytes->setAlignment(variable->getAlign());
    replace(variable, bytes);
    counts.variables++;
  }

  // Nothing is done about these: the count tells if a module has any
  void countAggregateAccess(const Instruction &instruction) {
    const Type *type = nullptr;
    if (auto *load = dyn_cast<LoadInst>(&instruction)) {
      type = load->getType();
    } else if (auto *store = dyn_cast<StoreInst>(&instruction)) {
      type = store->getValueOperand()->getType();
    }
    if (type && type->isAggregateType()) {
      counts.aggregateAccesses++;
    }
  }

  // ---- Constants

  // The same with the addresses in it frozen; itself if there are none
  Constant *freezeConstant(Constant *constant) {
    if (auto *expression = dyn_cast<ConstantExpr>(constant)) {
      if (Constant *address = freezeConstantAddress(expression)) {
        return address;
      }
    } else if (!isa<ConstantAggregate>(constant)) {
      return constant;
    }
    SmallVector<Constant *, 16> operands;
    bool isChanged = false;
    for (Value *operand : constant->operands()) {
      Constant *frozen = freezeConstant(cast<Constant>(operand));
      isChanged |= frozen != operand;
      operands.push_back(frozen);
    }
    if (!isChanged) {
      return constant;
    }
    if (auto *expression = dyn_cast<ConstantExpr>(constant)) {
      return expression->getWithOperands(operands);
    }
    if (auto *type = dyn_cast<StructType>(constant->getType())) {
      return ConstantStruct::get(type, operands);
    }
    if (auto *type = dyn_cast<ArrayType>(constant->getType())) {
      return ConstantArray::get(type, operands);
    }
    return ConstantVector::get(operands);
  }

  Constant *freezeConstantAddress(ConstantExpr *expression) {
    auto *address = dyn_cast<GEPOperator>(expression);
    APInt offset(32, 0);
    if (!address || address->getSourceElementType()->isIntegerTy(8) ||
        !address->accumulateConstantOffset(layout, offset)) {
      return nullptr;
    }
    counts.constantAddresses++;
    return ConstantExpr::getGetElementPtr(
        Type::getInt8Ty(context), freezeConstant(cast<Constant>(address->getPointerOperand())),
        ConstantInt::get(Type::getInt32Ty(context), offset), address->isInBounds());
  }

  void freezeConstantOperands(Instruction &instruction) {
    for (Use &operand : instruction.operands()) {
      auto *constant = dyn_cast<Constant>(operand);
      if (constant && !isa<GlobalValue>(constant)) {
        Constant *frozen = freezeConstant(constant);
        if (frozen != constant) {
          operand.set(frozen);
        }
      }
    }
  }

  // ---- Global variables: structures and arrays become packed structures with the source's offsets

  void freezeGlobal(GlobalVariable *global) {
    const bool isLlvms = global->getName().starts_with("llvm.");
    Constant *value = global->hasInitializer() && !isLlvms ? freezeConstant(global->getInitializer())
                                                           : nullptr;
    Type *type = global->getValueType();
    if (!type->isAggregateType() || !type->isSized() || isLlvms || global->hasAppendingLinkage()) {
      if (value && value != global->getInitializer()) {
        global->setInitializer(value);
      }
      return;
    }
    Constant *packed = value ? pack(value) : nullptr;
    Type *packedType = packed ? packed->getType() : bytesOfSize(layout.getTypeAllocSize(type));
    auto *frozen = new GlobalVariable(module, packedType, global->isConstant(), global->getLinkage(), packed,
                                      "", global, global->getThreadLocalMode(), global->getAddressSpace(),
                                      global->isExternallyInitialized());
    frozen->copyAttributesFrom(global);
    frozen->setAlignment(global->getAlign() ? *global->getAlign() : layout.getABITypeAlign(type));
    frozen->takeName(global);
    global->replaceAllUsesWith(frozen);
    global->eraseFromParent();
    counts.globals++;
  }

  // A packed structure with the bytes that the source's layout gives the constant
  Constant *pack(Constant *constant) const {
    Type *type = constant->getType();
    if (!type->isAggregateType()) {
      return constant;
    }
    SmallVector<Constant *, 16> parts;
    uint64_t position = 0;
    auto padTo = [&](uint64_t offset) {
      if (offset > position) {
        parts.push_back(ConstantAggregateZero::get(bytesOfSize(offset - position)));
        position = offset;
      }
    };
    auto *structure = dyn_cast<StructType>(type);
    const unsigned count = structure ? structure->getNumElements() : type->getArrayNumElements();
    for (unsigned i = 0; i < count; ++i) {
      Constant *element = constant->getAggregateElement(i);
      padTo(structure ? uint64_t(layout.getStructLayout(structure)->getElementOffset(i))
                      : i * uint64_t(layout.getTypeAllocSize(type->getArrayElementType())));
      parts.push_back(pack(element));
      position += layout.getTypeStoreSize(element->getType());
    }
    padTo(layout.getTypeAllocSize(type));
    return ConstantStruct::getAnon(context, parts, /*packed=*/true);
  }

  // ----

  ArrayType *bytesOfSize(uint64_t size) const { return ArrayType::get(Type::getInt8Ty(context), size); }

  static void replace(Instruction *old, Value *replacement) {
    replacement->takeName(old);
    old->replaceAllUsesWith(replacement);
    old->eraseFromParent();
  }

  struct Counts {
    unsigned addresses = 0, constantAddresses = 0, variables = 0, globals = 0, variadicCalls = 0,
             aggregateAccesses = 0;
  };

  Module &module;
  LLVMContext &context;
  const DataLayout layout;  // the source's: a copy
  Counts counts;
};

struct FreezeLayout : PassInfoMixin<FreezeLayout> {
  PreservedAnalyses run(Module &module, ModuleAnalysisManager &) {
    LayoutFreezer freezer(module);
    freezer.run();
    freezer.printCounts();
    return PreservedAnalyses::none();
  }
};

}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "FreezeLayout", "0.1", [](PassBuilder &builder) {
            builder.registerPipelineParsingCallback(
                [](StringRef name, ModulePassManager &manager, ArrayRef<PassBuilder::PipelineElement>) {
                  if (name != "freeze-layout") {
                    return false;
                  }
                  manager.addPass(FreezeLayout());
                  return true;
                });
          }};
}
