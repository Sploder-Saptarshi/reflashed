// ARM's NEON intrinsics as plain vector IR, which llc lowers to wasm SIMD128: loads and stores, minimum and
// maximum, widening and doubling-high multiplies, pairwise add, shifts, and the reciprocal (square root)
// estimates, which here are exact.
#include "asm_fix.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/IntrinsicsWebAssembly.h"
using namespace llvm;

namespace {

// "vld1" of llvm.arm.neon.vld1.v4i32.p0; empty: not a NEON intrinsic
StringRef neonOperation(const CallInst &call) {
  StringRef name = call.getCalledFunction()->getName();
  return name.consume_front("llvm.arm.neon.") ? name.split('.').first : "";
}

bool isFloatVector(Type *type) {
  return type->isVectorTy() && cast<VectorType>(type)->getElementType()->isFloatingPointTy();
}

// How far a vrshiftn shifts right: its count is a splat of the negated distance. 0: it has no such count
int64_t narrowingShift(const CallInst &call) {
  auto *counts = dyn_cast<Constant>(call.getArgOperand(1));
  auto *count = counts ? dyn_cast_or_null<ConstantInt>(counts->getSplatValue()) : nullptr;
  return count && count->getSExtValue() < 0 ? -count->getSExtValue() : 0;
}

class NeonCall {
public:
  explicit NeonCall(CallInst &call) : call(call), builder(&call), resultType(call.getType()) {}

  Value *lower() {
    StringRef operation = neonOperation(call);
    if (operation == "vld1") {
      return builder.CreateAlignedLoad(resultType, argument(0), alignmentIn(1));
    }
    if (operation == "vst1") {
      builder.CreateAlignedStore(argument(1), argument(0), alignmentIn(2));
      return UndefValue::get(resultType);
    }
    bool isFloat = isFloatVector(resultType);
    if (operation == "vmaxs") {
      return binary(isFloat ? Intrinsic::maximum : Intrinsic::smax);
    }
    if (operation == "vmins") {
      return binary(isFloat ? Intrinsic::minimum : Intrinsic::smin);
    }
    if (operation == "vmaxu") {
      return binary(Intrinsic::umax);
    }
    if (operation == "vminu") {
      return binary(Intrinsic::umin);
    }
    if (operation == "vmulls" || operation == "vmullu") {
      return wideningMultiply(operation == "vmulls");
    }
    if (operation == "vqdmulh") {
      return doublingMultiplyHigh();
    }
    if (operation == "vpadd") {
      return pairwiseAdd();
    }
    if (operation == "vrecpe" && isFloat) {
      return reciprocal(argument(0));
    }
    if (operation == "vrsqrte" && isFloat) {
      return reciprocal(builder.CreateUnaryIntrinsic(Intrinsic::sqrt, argument(0)));
    }
    if (operation == "vshifts" || operation == "vshiftu") {
      return shiftBySignedCount(operation == "vshifts");
    }
    if (operation == "vrshiftn") {
      return roundingNarrowingShift();
    }
    return nullptr;
  }

private:
  Value *argument(unsigned index) const { return call.getArgOperand(index); }

  Align alignmentIn(unsigned index) const {
    auto *constant = dyn_cast<ConstantInt>(argument(index));
    return Align(constant && constant->getZExtValue() ? constant->getZExtValue() : 1);
  }

  Value *binary(Intrinsic::ID id) { return builder.CreateBinaryIntrinsic(id, argument(0), argument(1)); }

  Value *minimum(Value *a, Value *b) { return builder.CreateBinaryIntrinsic(Intrinsic::umin, a, b); }

  // a vector of the result's type with `value` in every lane
  Constant *splat(uint64_t value) const { return ConstantInt::get(resultType, value); }

  Value *reciprocal(Value *value) { return builder.CreateFDiv(ConstantFP::get(resultType, 1.0), value); }

  Value *wideningMultiply(bool isSigned) {
    auto widen = [&](Value *value) {
      return isSigned ? builder.CreateSExt(value, resultType) : builder.CreateZExt(value, resultType);
    };
    Value *a = widen(argument(0)), *b = widen(argument(1));
    return builder.CreateMul(a, b);
  }

  // min((a * b) >> (bits - 1), the largest value)
  Value *doublingMultiplyHigh() {
    auto *type = cast<VectorType>(resultType);
    unsigned bits = type->getScalarSizeInBits();
    if (bits == 16 && cast<FixedVectorType>(type)->getNumElements() == 8) {
      return doublingMultiplyHigh8x16();
    }
    Type *wide = VectorType::get(builder.getIntNTy(bits * 2), type->getElementCount());
    Value *a = builder.CreateSExt(argument(0), wide);
    Value *b = builder.CreateSExt(argument(1), wide);
    Value *high = builder.CreateAShr(builder.CreateMul(a, b), ConstantInt::get(wide, bits - 1));
    Constant *largest = ConstantInt::get(wide, (1ull << (bits - 1)) - 1);
    return builder.CreateTrunc(builder.CreateBinaryIntrinsic(Intrinsic::smin, high, largest), resultType);
  }

  // 8 x i16 as two halves of 4 x i32 (i32x4.extmul), shifted, then i16x8.narrow_i32x4_s, which saturates
  Value *doublingMultiplyHigh8x16() {
    auto *halfType = FixedVectorType::get(builder.getInt32Ty(), 4);
    auto half = [&](Value *value, int first) {
      int lanes[] = {first, first + 1, first + 2, first + 3};
      return builder.CreateSExt(builder.CreateShuffleVector(value, value, lanes), halfType);
    };
    auto product = [&](int first) {
      Value *a = half(argument(0), first);
      Value *b = half(argument(1), first);
      return builder.CreateAShr(builder.CreateMul(a, b), ConstantInt::get(halfType, 15));
    };
    Value *low = product(0);
    Value *high = product(4);
    return builder.CreateIntrinsic(Intrinsic::wasm_narrow_signed, {resultType, halfType}, {low, high});
  }

  // [a0+a1, a2+a3, ..., b0+b1, ...]
  Value *pairwiseAdd() {
    unsigned laneCount = cast<FixedVectorType>(resultType)->getNumElements();
    SmallVector<int, 16> evenLanes, oddLanes;
    for (unsigned i = 0; i < laneCount; i++) {
      evenLanes.push_back(2 * i);
      oddLanes.push_back(2 * i + 1);
    }
    Value *even = builder.CreateShuffleVector(argument(0), argument(1), evenLanes);
    Value *odd = builder.CreateShuffleVector(argument(0), argument(1), oddLanes);
    return isFloatVector(resultType) ? builder.CreateFAdd(even, odd) : builder.CreateAdd(even, odd);
  }

  // Each lane shifts left by its count if that is positive or zero, right otherwise. Counts of the lane's
  // width or more give zero (or, shifting a signed value right, its sign)
  Value *shiftBySignedCount(bool isSigned) {
    auto *type = cast<VectorType>(resultType);
    unsigned bits = type->getScalarSizeInBits();
    Value *value = argument(0);
    Type *bytes = VectorType::get(builder.getInt8Ty(), type->getElementCount());
    // NEON uses the low byte
    Value *count = builder.CreateSExt(builder.CreateTrunc(argument(1), bytes), resultType);
    Value *isRight = builder.CreateICmpSLT(count, splat(0));

    Value *leftCount = minimum(count, splat(bits));  // (a negative one: huge, and unused)
    Value *isAllOut = builder.CreateICmpUGE(leftCount, splat(bits));
    Value *shiftedLeft = builder.CreateShl(value, minimum(leftCount, splat(bits - 1)));
    Value *left = builder.CreateSelect(isAllOut, splat(0), shiftedLeft);

    Value *rightCount = minimum(builder.CreateNeg(count), splat(bits - 1));
    Value *right;
    if (isSigned) {
      right = builder.CreateAShr(value, rightCount);
    } else {
      Value *isAllOutRight = builder.CreateICmpUGE(builder.CreateNeg(count), splat(bits));
      Value *shiftedRight = builder.CreateLShr(value, rightCount);
      right = builder.CreateSelect(isAllOutRight, splat(0), shiftedRight);
    }
    return builder.CreateSelect(isRight, right, left);
  }

  // shifts right with rounding and keeps the low half of each lane
  Value *roundingNarrowingShift() {
    int64_t distance = narrowingShift(call);
    if (!distance) {
      return nullptr;
    }
    Type *wide = argument(0)->getType();
    Value *rounded = builder.CreateAdd(argument(0), ConstantInt::get(wide, 1ull << (distance - 1)));
    return builder.CreateTrunc(builder.CreateAShr(rounded, ConstantInt::get(wide, distance)), resultType);
  }

  CallInst &call;
  IRBuilder<> builder;
  Type *resultType;
};

}  // namespace

Value *lowerNeon(CallInst *call) {
  return NeonCall(*call).lower();
}

// by names and constants only: it must not build anything
bool canLowerNeon(CallInst *call) {
  StringRef operation = neonOperation(*call);
  if (operation == "vrecpe" || operation == "vrsqrte") {
    return isFloatVector(call->getType());
  }
  if (operation == "vrshiftn") {
    return narrowingShift(*call) != 0;
  }
  return StringSwitch<bool>(operation)
      .Cases("vld1", "vst1", "vmaxs", "vmins", "vmaxu", "vminu", true)
      .Cases("vmulls", "vmullu", "vqdmulh", "vpadd", "vshifts", "vshiftu", true)
      .Default(false);
}
