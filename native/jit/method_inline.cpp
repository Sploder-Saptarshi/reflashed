// Helpers whose usual case is written into the method, with the call for what is left.
//
// Each has to give what the helper gives, to the bit: a number that is -0, NaN or out of range is left to it.
#include "method_compiler.h"

extern "C" {
int reflashed_integer_d(double) __asm__("_ZN7avmplus7AvmCore9integer_dEd");
int reflashed_integer(int) __asm__("_ZN7avmplus7AvmCore7integerEi");
int reflashed_double_to_atom(AvmCore *, double) __asm__("_ZN7avmplus7AvmCore12doubleToAtomEd");
int reflashed_equals(AvmCore *, int, int) __asm__("_ZN7avmplus7AvmCore6equalsEii");
int reflashed_stricteq(int, int) __asm__("_ZN7avmplus7AvmCore8stricteqEii");
}

namespace {

const int TAG_MASK = 7;

bool isWhole(LIns *number) {
  if (number->isImmD()) {
    double d = number->immD();
    return d > 0 && d <= 2147483647.0 && d == (double)(int32_t)d;
  }
  return number->isop(LIR_i2d);
}

}  // namespace

// The call as it is, its result left on the stack
void MethodCompiler::callHelper(LIns *call) {
  const CallInfo *ci = call->callInfo();
  for (int32_t a = (int32_t)call->argc() - 1; a >= 0; a--) {
    get(call->arg(a));
  }
  i32c((int32_t)ci->_address);
  code.b(::CALL_INDIRECT);
  code.u(signatureIndex(ci));
  code.u(0);
}

bool MethodCompiler::writeInline(LIns *call) {
  const CallInfo *ci = call->callInfo();
  if (ci->isIndirect()) {
    return false;
  }
  uintptr_t helper = ci->_address;
  if (helper == (uintptr_t)reflashed_jit_dcall) {
    callForNumber(call);
    return true;
  }
  if (!uses[pos(call)]) {
    return false;
  }
  if (helper == (uintptr_t)reflashed_integer_d) {
    numberToInt(call);
  } else if (helper == (uintptr_t)reflashed_integer) {
    atomToInt(call);
  } else if (helper == (uintptr_t)reflashed_double_to_atom) {
    numberToAtom(call);
  } else if (helper == (uintptr_t)reflashed_equals || helper == (uintptr_t)reflashed_stricteq) {
    return compareInts(call);
  } else if (helper == (uintptr_t)(double (*)(double, double))MathUtils::mod) {
    return remainderOfInts(call);
  } else {
    return false;
  }
  return true;
}

// reflashed_jit_dcall(env, argc, ap)
void MethodCompiler::callForNumber(LIns *call) {
  LIns *env = call->arg(2);
  const uint32_t entry = offsetof(MethodEnv, _implGPR);
  get(env);
  get(call->arg(1));
  get(call->arg(0));
  get(env);
  code.b(I32_LOAD);
  memarg(entry, 2);
  i32c((int32_t)(uintptr_t)BaseExecMgr::delegateInvoke);
  code.b(I32_EQ);
  code.b(IF);
  code.b(VOIDT);
  get(env);
  i32c((int32_t)(uintptr_t)resolveNumberMethod);
  code.b(::CALL_INDIRECT);
  code.u(T_TAG);  // it takes a pointer, too, and returns nothing
  code.u(0);
  code.b(END);
  get(env);
  code.b(I32_LOAD);
  memarg(entry, 2);
  code.b(::CALL_INDIRECT);
  code.u(T_FN_F64);
  code.u(0);
  if (uses[pos(call)]) {
    set(call);
  } else {
    code.b(DROP);
  }
}

// AvmCore::integer_d(number): the integer part modulo 2^32, which is the low half of a 64-bit integer unless
// the number does not fit into that, and is converted to the smallest or the largest one.
void MethodCompiler::numberToInt(LIns *call) {
  get(call->arg(0));
  code.b(NUMERIC_PREFIX);
  code.u(I64_TRUNC_SAT_F64_S);
  code.b(LOCAL_TEE);
  code.u(L_TMP64);
  code.b(I64_CONST);
  code.s((int64_t)0x8000000000000001ull);
  code.b(I64_ADD);
  code.b(I64_CONST);
  code.s(2);
  code.b(I64_LT_U);
  code.b(IF);
  code.b(I32);
  callHelper(call);
  code.b(ELSE);
  lget(L_TMP64);
  code.b(I32_WRAP_I64);
  code.b(END);
  set(call);
}

// AvmCore::integer(atom): of an atom that is an int
void MethodCompiler::atomToInt(LIns *call) {
  LIns *atom = call->arg(0);
  isTagged(atom, kIntptrType);
  code.b(IF);
  code.b(I32);
  get(atom);
  i32c(kAtomTypeSize);
  code.b(I32_SHR_S);
  code.b(ELSE);
  callHelper(call);
  code.b(END);
  set(call);
}

// AvmCore::doubleToAtom(number): of whole numbers of 29 bits. The helper has 0, which could be -0.
void MethodCompiler::numberToAtom(LIns *call) {
  LIns *number = call->arg(0);
  get(number);
  code.b(NUMERIC_PREFIX);
  code.u(I32_TRUNC_SAT_F64_S);
  i32c(kAtomTypeSize);
  code.b(I32_SHL);
  code.b(LOCAL_TEE);
  code.u(L_TMP);
  i32c(kAtomTypeSize);
  code.b(I32_SHR_S);
  code.b(F64_CONVERT_I32_S);
  get(number);
  code.b(F64_EQ);
  lget(L_TMP);
  i32c(0);
  code.b(I32_NE);
  code.b(I32_AND);
  code.b(IF);
  code.b(I32);
  lget(L_TMP);
  i32c(kIntptrType);
  code.b(I32_OR);
  code.b(ELSE);
  callHelper(call);
  code.b(END);
  set(call);
}

// AvmCore::equals(core, a, b) and AvmCore::stricteq(a, b) of two atoms that are ints
bool MethodCompiler::compareInts(LIns *call) {
  LIns *a = call->arg(1), *b = call->arg(0);
  if (b->isImmI()) {
    LIns *t = a;
    a = b;
    b = t;
  }
  if (a->isImmI() && (a->immI() & TAG_MASK) != kIntptrType) {
    return false;
  }
  isTagged(b, kIntptrType);
  if (!a->isImmI()) {
    isTagged(a, kIntptrType);
    code.b(I32_AND);
  }
  code.b(IF);
  code.b(I32);
  i32c(trueAtom);
  i32c(falseAtom);
  get(a);
  get(b);
  code.b(I32_EQ);
  code.b(SELECT);
  code.b(ELSE);
  callHelper(call);
  code.b(END);
  set(call);
  return true;
}

// MathUtils::mod(x, y), where both were ints: x >= 0 and y > 0. The remainder of a negative x can be -0.
bool MethodCompiler::remainderOfInts(LIns *call) {
  LIns *x = call->arg(1), *y = call->arg(0);
  if (!isWhole(x) || !isWhole(y)) {
    return false;
  }
  truncate(x);
  i32c(0);
  code.b(I32_GE_S);
  truncate(y);
  i32c(0);
  code.b(I32_GT_S);
  code.b(I32_AND);
  code.b(IF);
  code.b(F64);
  truncate(x);
  truncate(y);
  code.b(I32_REM_S);
  code.b(F64_CONVERT_I32_S);
  code.b(ELSE);
  callHelper(call);
  code.b(END);
  set(call);
  return true;
}

void MethodCompiler::truncate(LIns *number) {
  if (number->isImmD()) {
    i32c((int32_t)number->immD());
    return;
  }
  get(number);
  code.b(NUMERIC_PREFIX);
  code.u(I32_TRUNC_SAT_F64_S);
}

void MethodCompiler::isTagged(LIns *atom, int32_t tag) {
  get(atom);
  i32c(TAG_MASK);
  code.b(I32_AND);
  i32c(tag);
  code.b(I32_EQ);
}
