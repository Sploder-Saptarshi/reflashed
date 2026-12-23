#include "arm64_bodies.h"
#include "llvm/ADT/SmallVectorExtras.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Bitcode/BitcodeReader.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Operator.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/Utils/Cloning.h"
using namespace llvm;

static void review(Instruction *at, const Twine &what) {
  errs() << "a64-graft: review " << at->getFunction()->getName() << ": " << what << "\n";
}

static std::unique_ptr<Module> readModule(MemoryBufferRef file, LLVMContext &context) {
  auto module = parseBitcodeFile(file, context);
  if (!module) {
    consumeError(module.takeError());
    return nullptr;
  }
  return std::move(*module);
}

Arm64Bodies::Arm64Bodies(Module &armv7, const std::string &file) : armv7(armv7), types(armv7) {
  auto buffer = MemoryBuffer::getFile(file);
  if (!buffer) {
    return;
  }
  // Beside the armv7 module, the reader gives structs of the same name another. Their own names: from a
  // context apart
  std::vector<std::string> names;
  LLVMContext apart;
  auto original = readModule((*buffer)->getMemBufferRef(), apart);
  if (!original) {
    return;
  }
  for (StructType *type : original->getIdentifiedStructTypes()) {
    names.push_back(type->getName().str());
  }

  auto module = readModule((*buffer)->getMemBufferRef(), armv7.getContext());
  if (!module) {
    return;
  }
  auto structs = module->getIdentifiedStructTypes();
  if (structs.size() != names.size()) {
    errs() << "a64-graft: struct list mismatch\n";
    return;
  }
  types.match(structs, names);
  arm64 = std::move(module);
}

bool Arm64Bodies::isUsable(Function &body) const {
  for (Instruction &instruction : instructions(body)) {
    auto *call = dyn_cast<CallInst>(&instruction);
    if (!call) {
      continue;
    }
    if (call->isInlineAsm()) {
      return false;
    }
    Function *callee = call->getCalledFunction();
    if (callee && callee->getName().starts_with("llvm.aarch64.")) {
      errs() << "a64-graft: " << body.getName() << " uses " << callee->getName() << "\n";
      return false;
    }
  }
  return true;
}

bool Arm64Bodies::replace(Function &function) {
  Function *theirs = arm64 ? arm64->getFunction(function.getName()) : nullptr;
  if (!theirs || theirs->isDeclaration()) {
    return false;
  }
  if (types.remapType(theirs->getFunctionType()) != function.getFunctionType()) {
    errs() << "a64-graft: signature differs for " << function.getName() << "\n";
    return false;
  }
  if (!isUsable(*theirs)) {
    return false;
  }

  AttributeList attributes = function.getAttributes();
  auto linkage = function.getLinkage();
  auto convention = function.getCallingConv();
  function.deleteBody();
  copyBody(*theirs, function);
  function.setAttributes(attributes);
  function.setLinkage(linkage);
  function.setCallingConv(convention);

  auto giveUp = [&] {
    function.deleteBody();
    function.setLinkage(linkage);
    return false;
  };
  for (Instruction &instruction : instructions(function)) {
    Type *type = instruction.getType();
    if (auto *access = dyn_cast<GetElementPtrInst>(&instruction)) {
      type = access->getSourceElementType();
    } else if (auto *local = dyn_cast<AllocaInst>(&instruction)) {
      type = local->getAllocatedType();
    }
    if (types.isUnmatched(type)) {
      errs() << "a64-graft: " << function.getName() << " uses unmatched arm64 struct " << *type << "\n";
      return giveUp();
    }
  }
  if (verifyFunction(function, &errs())) {
    errs() << "a64-graft: verify failed " << function.getName() << "\n";
    return giveUp();
  }
  errs() << "a64-graft: grafted " << function.getName() << "\n";
  return true;
}

void Arm64Bodies::copyBody(Function &from, Function &to) {
  std::vector<std::pair<GetElementPtrInst *, Type *>> accesses;
  for (Instruction &instruction : instructions(from)) {
    instruction.dropUnknownNonDebugMetadata();
    for (Value *operand : instruction.operands()) {
      mapGlobalsIn(operand);
      auto *access = isa<ConstantExpr>(operand) ? dyn_cast<GEPOperator>(operand) : nullptr;
      auto *record = access ? dyn_cast<StructType>(access->getSourceElementType()) : nullptr;
      if (record && types.isReshaped(record)) {
        review(&instruction, "constant gep into a reshaped struct");
      }
    }
    if (auto *access = dyn_cast<GetElementPtrInst>(&instruction)) {
      accesses.push_back({access, access->getSourceElementType()});
    }
  }
  for (auto [theirs, ours] : zip(from.args(), to.args())) {
    mapped[&theirs] = &ours;
  }

  SmallVector<ReturnInst *, 8> returns;
  CloneFunctionInto(&to, &from, mapped, CloneFunctionChangeType::DifferentModule, returns, "", nullptr,
                    &types);
  for (auto [access, type] : accesses) {
    if (auto *copy = dyn_cast_or_null<GetElementPtrInst>(mapped.lookup(access))) {
      renumberFields(copy, type);
    }
  }
  to.setSubprogram(nullptr);
  makeArmv7(to);
}

// ---- what the bodies refer to

/** C library functions whose 64-bit numbers are 64 bits wide in armv7 too */
static bool keeps64Bits(StringRef name) {
  static const StringSet<> names = {"llabs",   "llrint",   "llrintf", "llround", "llroundf",
                                    "strtoll", "strtoull", "atoll",   "lseek",   "ftello",
                                    "fseeko",  "pread",    "pwrite",  "mmap"};
  return names.contains(name);
}

/** A function that only the arm64 build has */
Function *Arm64Bodies::declare(Function &theirs) {
  auto *type = cast<FunctionType>(types.remapType(theirs.getFunctionType()));
  if (theirs.isDeclaration() && !theirs.isIntrinsic() && !keeps64Bits(theirs.getName())) {
    // of the C library: long and size_t have 32 bits here
    auto narrow = [&](Type *each) {
      return each->isIntegerTy(64) ? Type::getInt32Ty(armv7.getContext()) : each;
    };
    type = FunctionType::get(narrow(type->getReturnType()), map_to_vector(type->params(), narrow),
                             type->isVarArg());
  }
  auto *ours = Function::Create(type, theirs.getLinkage(), theirs.getName(), &armv7);
  ours->copyAttributesFrom(&theirs);
  mapped[&theirs] = ours;
  if (!theirs.isDeclaration()) {
    copyBody(theirs, *ours);
  }
  return ours;
}

GlobalValue *Arm64Bodies::mapGlobal(GlobalValue *global) {
  if (Value *known = mapped.lookup(global)) {
    return cast<GlobalValue>(known);
  }
  if (GlobalValue *ours = armv7.getNamedValue(global->getName())) {
    mapped[global] = ours;
    return ours;
  }
  if (auto *function = dyn_cast<Function>(global)) {
    return declare(*function);
  }
  auto *theirs = cast<GlobalVariable>(global);
  auto *ours = new GlobalVariable(armv7, types.remapType(theirs->getValueType()), theirs->isConstant(),
                                  theirs->getLinkage(), nullptr, theirs->getName());
  ours->setAlignment(theirs->getAlign());
  mapped[theirs] = ours;
  if (theirs->hasInitializer()) {
    ours->setInitializer(MapValue(theirs->getInitializer(), mapped, RF_None, &types));
  }
  return ours;
}

void Arm64Bodies::mapGlobalsIn(Value *value) {
  if (auto *global = dyn_cast<GlobalValue>(value)) {
    mapGlobal(global);
  } else if (auto *constant = dyn_cast<Constant>(value)) {
    for (Value *part : constant->operands()) {
      mapGlobalsIn(part);
    }
  }
}

// ---- arm64's code to armv7's

/** Gives an access to a struct's field the number that the field has in armv7. `type`: what it had as its
 * struct */
void Arm64Bodies::renumberFields(GetElementPtrInst *access, Type *type) {
  for (unsigned i = 2; i < access->getNumOperands(); i++) {  // operand 1 is the pointer's index
    if (auto *array = dyn_cast<ArrayType>(type)) {
      type = array->getElementType();
    } else if (auto *vector = dyn_cast<VectorType>(type)) {
      type = vector->getElementType();
    } else if (auto *record = dyn_cast<StructType>(type)) {
      auto *number = cast<ConstantInt>(access->getOperand(i));
      unsigned field = number->getZExtValue();
      int ours = types.fieldIndex(record, field);
      if (ours < 0) {
        review(access, "gep into padding");
        break;
      }
      access->setOperand(i, ConstantInt::get(number->getType(), ours));
      type = record->getElementType(field);
    }
  }

  SmallVector<Value *, 8> indices(access->indices());
  if (Type *result = GetElementPtrInst::getIndexedType(access->getSourceElementType(), indices)) {
    access->setResultElementType(result);
  }
}

/** The type in armv7 of what is stored at the address, if that is a struct's field or a local variable */
static Type *typeAt(Value *address) {
  while (auto *cast = dyn_cast<BitCastOperator>(address)) {
    address = cast->getOperand(0);
  }
  if (auto *local = dyn_cast<AllocaInst>(address)) {
    return local->getAllocatedType();
  }
  auto *access = dyn_cast<GEPOperator>(address);
  return access && !access->getSourceElementType()->isIntegerTy(8) ? access->getResultElementType() : nullptr;
}

/** One that is copied as an i64: the same bytes in both builds */
bool Arm64Bodies::isEightByteRecord(Type *type) const {
  return type->isSized() && !type->isIntegerTy() && armv7.getDataLayout().getTypeAllocSize(type) == 8;
}

/**
 * avmplus::Secrets::avmSecrets has [512 x i64] in arm64 and [1024 x i32] in armv7, with the entries in other
 * places. They were matched by how often each is used in the two builds (Hardened<>'s checksums: 57 is 49).
 * The code compares and stores them sign-extended, as it does the other fields.
 */
bool Arm64Bodies::loadSecret(LoadInst *load) {
  auto *address = dyn_cast<ConstantExpr>(load->getPointerOperand());
  if (!address || address->getOpcode() != Instruction::GetElementPtr || address->getNumOperands() != 4) {
    return false;
  }
  auto *secrets = dyn_cast<GlobalVariable>(address->getOperand(0));
  auto *entry = dyn_cast<ConstantInt>(address->getOperand(3));
  if (!secrets || secrets->getName() != "_ZN7avmplus7Secrets10avmSecretsE" || !entry) {
    return false;
  }
  static const std::map<uint64_t, unsigned> entries = {{57, 49}, {287, 236}, {338, 676}, {475, 156}};
  auto ours = entries.find(entry->getZExtValue());
  if (ours == entries.end()) {
    review(load, "avmSecrets entry with no armv7 match");
    return false;
  }
  IRBuilder<> build(load);
  Value *place = build.CreateConstInBoundsGEP1_32(build.getInt8Ty(), secrets, ours->second * 4);
  Value *value = build.CreateAlignedLoad(build.getInt32Ty(), place, Align(4));
  load->replaceAllUsesWith(build.CreateSExt(value, load->getType()));
  load->eraseFromParent();
  return true;
}

void Arm64Bodies::narrowLoad(LoadInst *load) {
  if (!load->getType()->isIntegerTy(64) || loadSecret(load)) {
    return;
  }
  Type *type = typeAt(load->getPointerOperand());
  if (type && type->isIntegerTy(32)) {
    IRBuilder<> build(load);
    Value *value = build.CreateAlignedLoad(type, load->getPointerOperand(), Align(4));
    load->replaceAllUsesWith(build.CreateSExt(value, load->getType()));
    load->eraseFromParent();
  } else if (!type || !(type->isIntegerTy(64) || isEightByteRecord(type))) {
    review(load, "i64 load not through an i64 field");
  }
}

void Arm64Bodies::narrowStore(StoreInst *store) {
  if (!store->getValueOperand()->getType()->isIntegerTy(64)) {
    return;
  }
  Type *type = typeAt(store->getPointerOperand());
  if (type && type->isIntegerTy(32)) {
    IRBuilder<> build(store);
    Value *value = build.CreateTrunc(store->getValueOperand(), type);
    build.CreateAlignedStore(value, store->getPointerOperand(), Align(4));
    store->eraseFromParent();
  } else if (!type || !(type->isIntegerTy(64) || isEightByteRecord(type))) {
    review(store, "i64 store not through an i64 field");
  }
}

/** VP6 calls On2MemSet, On2MemCpy and On2MemMove through pointers. Their size_t has 32 bits in armv7. */
void Arm64Bodies::matchIndirectCall(CallInst *call) {
  FunctionType *type = call->getFunctionType();
  auto *load = dyn_cast<LoadInst>(call->getCalledOperand()->stripPointerCasts());
  auto *pointer = load ? dyn_cast<GlobalVariable>(load->getPointerOperand()->stripPointerCasts()) : nullptr;
  if (pointer && pointer->getName().starts_with("On2Mem") && type->getNumParams() == 3 &&
      type->getParamType(2)->isIntegerTy(64)) {
    IRBuilder<> build(call);
    Type *size = build.getInt32Ty();
    auto *ours = FunctionType::get(type->getReturnType(),
                                   {type->getParamType(0), type->getParamType(1), size}, false);
    Value *length = build.CreateTrunc(call->getArgOperand(2), size);
    auto *copy = build.CreateCall(ours, call->getCalledOperand(),
                                  {call->getArgOperand(0), call->getArgOperand(1), length});
    copy->setCallingConv(call->getCallingConv());
    call->replaceAllUsesWith(copy);
    call->eraseFromParent();
  } else if (any_of(type->params(), [](Type *each) { return each->isIntegerTy(64); })) {
    review(call, "indirect call with an i64 argument");
  }
}

/** Calls a function with the signature that it has in armv7 */
void Arm64Bodies::matchCall(CallInst *call) {
  if (call->isInlineAsm()) {
    return;
  }
  auto *callee = dyn_cast<Function>(call->getCalledOperand());
  if (!callee) {
    matchIndirectCall(call);
    return;
  }
  FunctionType *type = callee->getFunctionType(), *had = call->getFunctionType();
  if (callee->isIntrinsic() || type == had) {
    return;
  }
  if (type->getNumParams() != had->getNumParams()) {
    review(call, "call arity " + callee->getName());
    return;
  }

  IRBuilder<> build(call);
  auto fit = [&](Value *value, Type *wanted, const char *what) {
    if (value->getType()->isIntegerTy() && wanted->isIntegerTy()) {
      return build.CreateSExtOrTrunc(value, wanted);
    }
    if (value->getType() != wanted) {
      review(call, what + callee->getName());
    }
    return value;
  };
  std::vector<Value *> arguments;
  for (auto [argument, wanted] : zip(call->args(), type->params())) {
    arguments.push_back(fit(argument, wanted, "call arg type "));
  }
  CallInst *copy = build.CreateCall(type, callee, arguments);
  copy->setCallingConv(call->getCallingConv());
  copy->setTailCallKind(call->getTailCallKind());
  if (!call->getType()->isVoidTy()) {
    call->replaceAllUsesWith(fit(copy, call->getType(), "call ret type "));
  }
  call->eraseFromParent();
}

void Arm64Bodies::makeArmv7(Function &function) {
  for (Instruction &instruction : make_early_inc_range(instructions(function))) {
    if (auto *load = dyn_cast<LoadInst>(&instruction)) {
      narrowLoad(load);
    } else if (auto *store = dyn_cast<StoreInst>(&instruction)) {
      narrowStore(store);
    } else if (auto *access = dyn_cast<GetElementPtrInst>(&instruction)) {
      auto *offset = dyn_cast<ConstantInt>(access->getOperand(1));
      if (access->getSourceElementType()->isIntegerTy(8) && offset && std::abs(offset->getSExtValue()) > 1) {
        review(access, "byte-offset gep");
      }
    } else if (auto *call = dyn_cast<CallInst>(&instruction)) {
      matchCall(call);
    }
  }
}
