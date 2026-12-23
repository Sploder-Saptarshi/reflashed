/* jitstubs.cpp: definitions the JIT front end links against but never uses here: the ARM register tables
   (CodegenLIR asks for callee-saved parameter registers; the wasm back end ignores them), OSR (not
   enabled), executable code memory (wasm functions are made by the host), float4 folding (no float4). */
#include "avmplus.h"
#include "CodegenLIR.h"
#include "exec-osr.h"
using namespace avmplus;
using namespace nanojit;

namespace nanojit {
const char *regNames[] = {"r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "fp", "ip",
                          "sp", "lr", "pc", "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7",  "s0"};
const Register RegAlloc::argRegs[] = {R0, R1, R2, R3};
const Register RegAlloc::savedRegs[] = {R4, R5, R6, R7, R8, R9, R10};

void CodeAlloc::flushICache(void *, size_t) {}
}  // namespace nanojit

void *AVMPI_allocateCodeMemory(size_t) {
  return NULL;
}

void AVMPI_freeCodeMemory(void *, size_t) {}

void AVMPI_makeCodeMemoryExecutable(void *, size_t, bool) {}

float4_t f4_add(const float4_t &a, const float4_t &) {
  return a;
}

float4_t f4_sub(const float4_t &a, const float4_t &) {
  return a;
}

float4_t f4_mul(const float4_t &a, const float4_t &) {
  return a;
}

float4_t f4_div(const float4_t &a, const float4_t &) {
  return a;
}

namespace avmplus {
void OSR::setFrameState(FrameState *) {
  AvmAssert(false);
}

const uint8_t *OSR::osrPc() const {
  AvmAssert(false);
  return NULL;
}

void OSR::adjustFrame(MethodFrame *, CallStackNode *, FramePtr, uint8_t *) {
  AvmAssert(false);
}

int32_t String::equalsWithNullChecks(Stringp s1, Stringp s2) {
  if (s1 == s2) {
    return true;
  }
  if (!s1 || !s2) {
    return false;
  }
  return s1->equals(s2);
}
}  // namespace avmplus
