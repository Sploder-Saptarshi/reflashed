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

// build a struct return value from its fields
static Value *pack(IRBuilder<> &B, Type *T, ArrayRef<Value *> F) {
  Value *R = PoisonValue::get(T);
  for (unsigned i = 0; i < F.size(); i++) {
    R = B.CreateInsertValue(R, F[i], i);
  }
  return R;
}

bool replaceSnippet(CallInst *C) {
  std::string s = assemblyOf(C);
  IRBuilder<> B(C);
  Type *I32 = B.getInt32Ty(), *I64 = B.getInt64Ty();
  Value *R = nullptr;
  if (s == "ftosis$0,$0fmrs$1,$0") {
    // VFP float -> int with the default round-to-nearest mode; saturating, NaN -> 0
    Value *x = C->getArgOperand(0);
    Value *r = B.CreateIntrinsic(Intrinsic::rint, {x->getType()}, {x});
    Value *i = B.CreateIntrinsic(Intrinsic::fptosi_sat, {I32, x->getType()}, {r});
    R = pack(B, C->getType(), {x, i});
  } else if (s == "smull$0,$1,$2,$3movs$0,$0,lsr#16adc$0,$0,$1,lsl#16") {
    // 16.16 fixed-point multiply, rounded: ((a*b) >> 16) + bit 15
    Value *p = B.CreateMul(B.CreateSExt(C->getArgOperand(0), I64), B.CreateSExt(C->getArgOperand(1), I64));
    Value *r = B.CreateAdd(B.CreateAShr(p, 16), B.CreateAnd(B.CreateLShr(p, 15), 1));
    R = pack(B, C->getType(), {B.CreateTrunc(r, I32), B.CreateTrunc(B.CreateAShr(p, 32), I32)});
  } else if (s == "mov$0,sp") {
    // the stack pointer: on wasm, the shadow stack pointer (where avmplus's stack-overflow limit is
    // measured)
    Value *sp = B.CreateIntrinsic(Intrinsic::stacksave, {B.getPtrTy()}, {});
    R = B.CreatePtrToInt(sp, C->getType());
  } else if (s == "vmov.f32s0,s0") {
    C->eraseFromParent();
    return true;
  } else if (s == "pkhbtr2,$1,$1,lsl#8pkhtbr3,$1,$1,asr#8uxtb16r2,r2uxtb16r3,r3,ror#8stmia$0!,{r2,r3}" ||
             s == "pkhbtr3,$1,$1,lsl#8pkhtbr4,$1,$1,asr#8uxtb16r3,r3uxtb16r4,r4,ror#8stmia$0,{r3,r4}") {
    // expand a 32-bit pixel b0 b1 b2 b3 into two words (b0 | b1<<16, b2 | b3<<16) at the pointer
    bool wb = s.find("$0!") != std::string::npos;
    // "=r,r,0": args (pixel, ptr); "=r,=r,0,1": args (ptr, pixel)
    Value *ptr = wb ? C->getArgOperand(1) : C->getArgOperand(0),
          *x = wb ? C->getArgOperand(0) : C->getArgOperand(1);
    Value *lo = B.CreateOr(B.CreateAnd(x, 0xff), B.CreateShl(B.CreateAnd(B.CreateLShr(x, 8), 0xff), 16));
    Value *hi = B.CreateOr(B.CreateAnd(B.CreateLShr(x, 16), 0xff), B.CreateShl(B.CreateLShr(x, 24), 16));
    B.CreateStore(lo, ptr);
    B.CreateStore(hi, B.CreateConstGEP1_32(B.getInt8Ty(), ptr, 4));
    Value *np = wb ? B.CreateConstGEP1_32(B.getInt8Ty(), ptr, 8) : ptr;
    if (C->getType()->isStructTy()) {
      R = pack(B, C->getType(), {np, x});
    } else {
      R = np;
    }
  } else if (s == "fldss0,[$0,#0]fldss1,[$0,#4]fsitoss0,s0fsitoss1,s1fmulss0,s0,s0fmacss0,s1,s1fsqrtss0,"
                  "s0ftosizss0,s0fmrs$1,s0") {
    // integer length of an int vector at ptr: (int)sqrtf(x*x + y*y), truncated
    Value *ptr = C->getArgOperand(0);
    Type *F = B.getFloatTy();
    Value *x = B.CreateSIToFP(B.CreateLoad(I32, ptr), F),
          *y = B.CreateSIToFP(B.CreateLoad(I32, B.CreateConstGEP1_32(B.getInt8Ty(), ptr, 4)), F);
    Value *q = B.CreateIntrinsic(Intrinsic::sqrt, {F},
                                 {B.CreateFAdd(B.CreateFMul(x, x), B.CreateFMul(y, y))});
    Value *i = B.CreateIntrinsic(Intrinsic::fptosi_sat, {I32, F}, {q});
    R = pack(B, C->getType(), {ptr, i});
  } else {
    return false;
  }
  C->replaceAllUsesWith(R);
  C->eraseFromParent();
  return true;
}
