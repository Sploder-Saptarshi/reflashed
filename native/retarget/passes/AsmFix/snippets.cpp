// The pieces of inline assembly in AIR's player code that have a port
#include "asm_fix.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/IR/Intrinsics.h"
using namespace llvm;

std::string assemblyOf(const CallInst *call) {
  std::string text = cast<InlineAsm>(call->getCalledOperand())->getAsmString();
  erase_if(text, [](char c) { return c == ' ' || c == '\t' || c == '\n'; });
  return text;
}

namespace {

// a struct to return, from its fields
Value *pack(IRBuilder<> &builder, Type *type, ArrayRef<Value *> fields) {
  Value *packed = PoisonValue::get(type);
  for (unsigned i = 0; i < fields.size(); i++) {
    packed = builder.CreateInsertValue(packed, fields[i], i);
  }
  return packed;
}

Value *byteAt(IRBuilder<> &builder, Value *pointer, unsigned offset) {
  return builder.CreateConstGEP1_32(builder.getInt8Ty(), pointer, offset);
}

// VFP float -> int with the default round-to-nearest mode; saturating, NaN -> 0
Value *roundToInt(IRBuilder<> &builder, CallInst *call) {
  Value *value = call->getArgOperand(0);
  Value *rounded = builder.CreateIntrinsic(Intrinsic::rint, {value->getType()}, {value});
  Value *integer = builder.CreateIntrinsic(Intrinsic::fptosi_sat, {builder.getInt32Ty(), value->getType()},
                                           {rounded});
  return pack(builder, call->getType(), {value, integer});
}

// 16.16 fixed-point multiply, rounded: ((a * b) >> 16) + bit 15
Value *fixedPointMultiply(IRBuilder<> &builder, CallInst *call) {
  Type *i32 = builder.getInt32Ty(), *i64 = builder.getInt64Ty();
  Value *a = builder.CreateSExt(call->getArgOperand(0), i64);
  Value *b = builder.CreateSExt(call->getArgOperand(1), i64);
  Value *product = builder.CreateMul(a, b);
  Value *whole = builder.CreateAShr(product, 16);
  Value *rounding = builder.CreateAnd(builder.CreateLShr(product, 15), 1);
  Value *result = builder.CreateAdd(whole, rounding);
  Value *low = builder.CreateTrunc(result, i32);
  Value *high = builder.CreateTrunc(builder.CreateAShr(product, 32), i32);
  return pack(builder, call->getType(), {low, high});
}

// the stack pointer: on wasm, the shadow stack pointer (where avmplus's stack overflow limit is measured)
Value *stackPointer(IRBuilder<> &builder, CallInst *call) {
  Value *pointer = builder.CreateIntrinsic(Intrinsic::stacksave, {builder.getPtrTy()}, {});
  return builder.CreatePtrToInt(pointer, call->getType());
}

// A 32-bit pixel b0 b1 b2 b3 becomes two words, b0 | b1 << 16 and b2 | b3 << 16, at the pointer. writesBack:
// the pointer advances past them ("=r,r,0": pixel, pointer; otherwise "=r,=r,0,1": pointer, pixel)
Value *expandPixel(IRBuilder<> &builder, CallInst *call, bool writesBack) {
  Value *pointer = call->getArgOperand(writesBack ? 1 : 0);
  Value *pixel = call->getArgOperand(writesBack ? 0 : 1);
  Value *first = builder.CreateAnd(pixel, 0xff);
  Value *second = builder.CreateShl(builder.CreateAnd(builder.CreateLShr(pixel, 8), 0xff), 16);
  Value *low = builder.CreateOr(first, second);
  Value *third = builder.CreateAnd(builder.CreateLShr(pixel, 16), 0xff);
  Value *fourth = builder.CreateShl(builder.CreateLShr(pixel, 24), 16);
  Value *high = builder.CreateOr(third, fourth);
  builder.CreateStore(low, pointer);
  builder.CreateStore(high, byteAt(builder, pointer, 4));
  Value *after = writesBack ? byteAt(builder, pointer, 8) : pointer;
  return call->getType()->isStructTy() ? pack(builder, call->getType(), {after, pixel}) : after;
}

// the length of the int vector at the pointer: (int)sqrtf(x * x + y * y)
Value *vectorLength(IRBuilder<> &builder, CallInst *call) {
  Type *i32 = builder.getInt32Ty(), *floatType = builder.getFloatTy();
  Value *pointer = call->getArgOperand(0);
  Value *x = builder.CreateSIToFP(builder.CreateLoad(i32, pointer), floatType);
  Value *y = builder.CreateSIToFP(builder.CreateLoad(i32, byteAt(builder, pointer, 4)), floatType);
  Value *xx = builder.CreateFMul(x, x);
  Value *yy = builder.CreateFMul(y, y);
  Value *length = builder.CreateIntrinsic(Intrinsic::sqrt, {floatType}, {builder.CreateFAdd(xx, yy)});
  Value *integer = builder.CreateIntrinsic(Intrinsic::fptosi_sat, {i32, floatType}, {length});
  return pack(builder, call->getType(), {pointer, integer});
}

// The assembly, as assemblyOf gives it
const char *const RoundToInt = "ftosis$0,$0fmrs$1,$0";
const char *const FixedPointMultiply = "smull$0,$1,$2,$3movs$0,$0,lsr#16adc$0,$0,$1,lsl#16";
const char *const ReadStackPointer = "mov$0,sp";
const char *const Nothing = "vmov.f32s0,s0";
const char *const ExpandPixelAndAdvance =
    "pkhbtr2,$1,$1,lsl#8pkhtbr3,$1,$1,asr#8uxtb16r2,r2uxtb16r3,r3,ror#8stmia$0!,{r2,r3}";
const char *const ExpandPixel =
    "pkhbtr3,$1,$1,lsl#8pkhtbr4,$1,$1,asr#8uxtb16r3,r3uxtb16r4,r4,ror#8stmia$0,{r3,r4}";
const char *const VectorLength =
    "fldss0,[$0,#0]fldss1,[$0,#4]fsitoss0,s0fsitoss1,s1fmulss0,s0,s0fmacss0,s1,s1"
    "fsqrtss0,s0ftosizss0,s0fmrs$1,s0";

}  // namespace

bool replaceSnippet(CallInst *call) {
  std::string assembly = assemblyOf(call);
  IRBuilder<> builder(call);
  Value *result;
  if (assembly == Nothing) {
    call->eraseFromParent();
    return true;
  }
  if (assembly == RoundToInt) {
    result = roundToInt(builder, call);
  } else if (assembly == FixedPointMultiply) {
    result = fixedPointMultiply(builder, call);
  } else if (assembly == ReadStackPointer) {
    result = stackPointer(builder, call);
  } else if (assembly == ExpandPixelAndAdvance) {
    result = expandPixel(builder, call, true);
  } else if (assembly == ExpandPixel) {
    result = expandPixel(builder, call, false);
  } else if (assembly == VectorLength) {
    result = vectorLength(builder, call);
  } else {
    return false;
  }
  call->replaceAllUsesWith(result);
  call->eraseFromParent();
  return true;
}
