// ARM's NEON intrinsics as plain vector IR, which llc lowers to wasm SIMD128: loads and stores, min/max,
// widening and doubling-high multiplies, pairwise add, shifts, and the reciprocal (square root) estimates,
// which here are exact.
#include "asm_fix.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/IntrinsicsWebAssembly.h"
using namespace llvm;

// one llvm.arm.neon.* call -> equivalent IR (nullptr: not handled)
Value *lowerNeon(CallInst *C) {
  StringRef n = C->getCalledFunction()->getName().drop_front(strlen("llvm.arm.neon."));
  StringRef op = n.split('.').first;
  IRBuilder<> B(C);
  Type *RT = C->getType();
  auto arg = [&](unsigned i) { return C->getArgOperand(i); };
  auto alignOf = [&](unsigned i) -> Align {
    if (auto *K = dyn_cast<ConstantInt>(arg(i))) {
      if (K->getZExtValue()) {
        return Align(K->getZExtValue());
      }
    }
    return Align(1);
  };
  if (op == "vld1") {
    return B.CreateAlignedLoad(RT, arg(0), alignOf(1));
  }
  if (op == "vst1") {
    B.CreateAlignedStore(arg(1), arg(0), alignOf(2));
    return UndefValue::get(RT);
  }
  auto bin = [&](Intrinsic::ID id) { return B.CreateBinaryIntrinsic(id, arg(0), arg(1)); };
  bool fp = RT->isVectorTy() && cast<VectorType>(RT)->getElementType()->isFloatingPointTy();
  if (op == "vmaxs") {
    return fp ? bin(Intrinsic::maximum) : bin(Intrinsic::smax);
  }
  if (op == "vmins") {
    return fp ? bin(Intrinsic::minimum) : bin(Intrinsic::smin);
  }
  if (op == "vmaxu") {
    return bin(Intrinsic::umax);
  }
  if (op == "vminu") {
    return bin(Intrinsic::umin);
  }
  if (op == "vmulls" || op == "vmullu") {  // widening multiply
    bool s = op == "vmulls";
    Value *a = s ? B.CreateSExt(arg(0), RT) : B.CreateZExt(arg(0), RT),
          *b = s ? B.CreateSExt(arg(1), RT) : B.CreateZExt(arg(1), RT);
    return B.CreateMul(a, b);
  }
  if (op == "vqdmulh") {  // saturating doubling multiply, high half: min((a*b) >> (bits-1), max)
    auto *VT = cast<VectorType>(RT);
    unsigned bits = VT->getScalarSizeInBits();
    if (bits == 16 && cast<FixedVectorType>(VT)->getNumElements() == 8) {
      // 8 x i16: two 4 x i32 halves (i32x4.extmul) shifted, then i16x8.narrow_i32x4_s, which saturates
      auto *V4 = FixedVectorType::get(B.getInt32Ty(), 4);
      auto half = [&](Value *v, bool hi) {
        SmallVector<int, 4> m;
        for (int i = 0; i < 4; i++) {
          m.push_back(hi ? 4 + i : i);
        }
        return B.CreateSExt(B.CreateShuffleVector(v, v, m), V4);
      };
      Value *lo = B.CreateAShr(B.CreateMul(half(arg(0), false), half(arg(1), false)),
                               ConstantInt::get(V4, 15));
      Value *hi = B.CreateAShr(B.CreateMul(half(arg(0), true), half(arg(1), true)), ConstantInt::get(V4, 15));
      return B.CreateIntrinsic(Intrinsic::wasm_narrow_signed, {RT, V4}, {lo, hi});
    }
    Type *W = VectorType::get(B.getIntNTy(bits * 2), VT->getElementCount());
    Value *p = B.CreateMul(B.CreateSExt(arg(0), W), B.CreateSExt(arg(1), W));
    Value *h = B.CreateAShr(p, ConstantInt::get(W, bits - 1));
    h = B.CreateBinaryIntrinsic(Intrinsic::smin, h, ConstantInt::get(W, (1ull << (bits - 1)) - 1));
    return B.CreateTrunc(h, RT);
  }
  if (op == "vpadd") {  // pairwise add: [a0+a1, ..., b0+b1, ...]
    auto *VT = cast<FixedVectorType>(RT);
    unsigned k = VT->getNumElements();
    SmallVector<int, 16> ev, od;
    for (unsigned i = 0; i < k; i++) {
      ev.push_back(2 * i);
      od.push_back(2 * i + 1);
    }
    Value *e = B.CreateShuffleVector(arg(0), arg(1), ev), *o = B.CreateShuffleVector(arg(0), arg(1), od);
    return fp ? B.CreateFAdd(e, o) : B.CreateAdd(e, o);
  }
  if (op == "vrecpe" && fp) {
    return B.CreateFDiv(ConstantFP::get(RT, 1.0), arg(0));
  }
  if (op == "vrsqrte" && fp) {
    return B.CreateFDiv(ConstantFP::get(RT, 1.0), B.CreateUnaryIntrinsic(Intrinsic::sqrt, arg(0)));
  }
  // per-lane shift by a signed amount: left when >= 0, right otherwise
  if (op == "vshifts" || op == "vshiftu") {
    auto *VT = cast<VectorType>(RT);
    unsigned bits = VT->getScalarSizeInBits();
    Value *a = arg(0), *s = arg(1);
    // NEON uses the low byte
    Value *s8 = B.CreateSExt(B.CreateTrunc(s, VectorType::get(B.getInt8Ty(), VT->getElementCount())), RT);
    Value *neg = B.CreateICmpSLT(s8, ConstantInt::get(RT, 0));
    // (negative: huge, unused)
    Value *ls = B.CreateBinaryIntrinsic(Intrinsic::umin, s8, ConstantInt::get(RT, bits));
    Value *l = B.CreateSelect(
        B.CreateICmpUGE(ls, ConstantInt::get(RT, bits)), ConstantInt::get(RT, 0),
        B.CreateShl(a, B.CreateBinaryIntrinsic(Intrinsic::umin, ls, ConstantInt::get(RT, bits - 1))));
    Value *rs = B.CreateBinaryIntrinsic(Intrinsic::umin, B.CreateNeg(s8), ConstantInt::get(RT, bits - 1));
    Value *r = op == "vshifts" ? B.CreateAShr(a, rs)
                               : B.CreateSelect(B.CreateICmpUGE(B.CreateNeg(s8), ConstantInt::get(RT, bits)),
                                                ConstantInt::get(RT, 0), B.CreateLShr(a, rs));
    return B.CreateSelect(neg, r, l);
  }
  if (op == "vrshiftn") {  // rounding shift right (by -shift, a constant splat) and narrow
    auto *SV = dyn_cast<Constant>(arg(1));
    if (!SV || !SV->getSplatValue()) {
      return nullptr;
    }
    int64_t sh = -cast<ConstantInt>(SV->getSplatValue())->getSExtValue();
    if (sh <= 0) {
      return nullptr;
    }
    Type *WT = arg(0)->getType();
    Value *r = B.CreateAShr(B.CreateAdd(arg(0), ConstantInt::get(WT, 1ull << (sh - 1))),
                            ConstantInt::get(WT, sh));
    return B.CreateTrunc(r, RT);
  }
  return nullptr;
}

// whether lowerNeon handles this llvm.arm.* call (names only: it must not build anything)
bool canLowerNeon(CallInst *C) {
  StringRef n = C->getCalledFunction()->getName();
  if (!n.consume_front("llvm.arm.neon.")) {
    return false;
  }
  StringRef op = n.split('.').first;
  Type *RT = C->getType();
  bool fp = RT->isVectorTy() && cast<VectorType>(RT)->getElementType()->isFloatingPointTy();
  if (op == "vrecpe" || op == "vrsqrte") {
    return fp;
  }
  if (op == "vrshiftn") {
    auto *SV = dyn_cast<Constant>(C->getArgOperand(1));
    return SV && SV->getSplatValue() && cast<ConstantInt>(SV->getSplatValue())->getSExtValue() < 0;
  }
  static const char *ok[] = {"vld1",   "vst1",    "vmaxs", "vmins",   "vmaxu",   "vminu", "vmulls",
                             "vmullu", "vqdmulh", "vpadd", "vshifts", "vshiftu", nullptr};
  for (int i = 0; ok[i]; i++) {
    if (op == ok[i]) {
      return true;
    }
  }
  return false;
}
