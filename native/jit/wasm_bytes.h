// The WebAssembly binary format, as far as the JIT writes it.
#pragma once

#include <stdint.h>
#include <string.h>

extern "C" void *realloc(void *, size_t);
extern "C" void free(void *);

// The types of values; VOIDT is a block's, or a function's result, when there is none
enum : uint8_t { I32 = 0x7f, I64 = 0x7e, F32 = 0x7d, F64 = 0x7c, VOIDT = 0x40 };

enum WasmOpcode : uint8_t {
  // Control
  UNREACHABLE = 0x00,
  BLOCK = 0x02,
  LOOP = 0x03,
  IF = 0x04,
  ELSE = 0x05,
  TRY = 0x06,
  CATCH = 0x07,
  RETHROW = 0x09,
  END = 0x0b,
  BR = 0x0c,
  BR_IF = 0x0d,
  BR_TABLE = 0x0e,
  RETURN = 0x0f,
  CALL_INDIRECT = 0x11,
  DROP = 0x1a,
  SELECT = 0x1b,
  // Variables
  LOCAL_GET = 0x20,
  LOCAL_SET = 0x21,
  LOCAL_TEE = 0x22,
  GLOBAL_GET = 0x23,
  GLOBAL_SET = 0x24,
  // Memory
  I32_LOAD = 0x28,
  F32_LOAD = 0x2a,
  F64_LOAD = 0x2b,
  I32_LOAD8_S = 0x2c,
  I32_LOAD8_U = 0x2d,
  I32_LOAD16_S = 0x2e,
  I32_LOAD16_U = 0x2f,
  I32_STORE = 0x36,
  F32_STORE = 0x38,
  F64_STORE = 0x39,
  I32_STORE8 = 0x3a,
  I32_STORE16 = 0x3b,
  // Constants
  I32_CONST = 0x41,
  I64_CONST = 0x42,
  F64_CONST = 0x44,
  // Comparisons
  I32_EQZ = 0x45,
  I32_EQ = 0x46,
  I32_NE = 0x47,
  I32_LT_S = 0x48,
  I32_LT_U = 0x49,
  I32_GT_S = 0x4a,
  I32_GT_U = 0x4b,
  I32_LE_S = 0x4c,
  I32_LE_U = 0x4d,
  I32_GE_S = 0x4e,
  I32_GE_U = 0x4f,
  I64_NE = 0x52,
  I64_LT_U = 0x54,
  F64_EQ = 0x61,
  F64_LT = 0x63,
  F64_GT = 0x64,
  F64_LE = 0x65,
  F64_GE = 0x66,
  // Integers
  I32_ADD = 0x6a,
  I32_SUB = 0x6b,
  I32_MUL = 0x6c,
  I32_REM_S = 0x6f,
  I32_AND = 0x71,
  I32_OR = 0x72,
  I32_XOR = 0x73,
  I32_SHL = 0x74,
  I32_SHR_S = 0x75,
  I32_SHR_U = 0x76,
  I64_ADD = 0x7c,
  I64_SUB = 0x7d,
  I64_MUL = 0x7e,
  I64_OR = 0x84,
  I64_SHL = 0x86,
  I64_SHR_U = 0x88,
  // Floating point
  F64_ABS = 0x99,
  F64_NEG = 0x9a,
  F64_SQRT = 0x9f,
  F64_ADD = 0xa0,
  F64_SUB = 0xa1,
  F64_MUL = 0xa2,
  F64_DIV = 0xa3,
  // Conversions
  I32_WRAP_I64 = 0xa7,
  I64_EXTEND_I32_S = 0xac,
  I64_EXTEND_I32_U = 0xad,
  F32_DEMOTE_F64 = 0xb6,
  F64_CONVERT_I32_S = 0xb7,
  F64_CONVERT_I32_U = 0xb8,
  F64_PROMOTE_F32 = 0xbb,
  I64_REINTERPRET_F64 = 0xbd,
  F64_REINTERPRET_I64 = 0xbf,
  NUMERIC_PREFIX = 0xfc,
};

// The operation that follows NUMERIC_PREFIX
enum { I32_TRUNC_SAT_F64_S = 2, I64_TRUNC_SAT_F64_S = 6 };

enum WasmSection : uint8_t { TYPES = 1, IMPORTS = 2, FUNCTIONS = 3, EXPORTS = 7, CODE = 10 };

// A growing run of bytes: `b` adds one, `u` and `s` an unsigned or signed LEB128 number.
struct WasmBytes {
  uint8_t *p;
  uint32_t n, cap;

  WasmBytes() : p(NULL), n(0), cap(0) {}

  ~WasmBytes() { free(p); }

  void need(uint32_t k) {
    if (n + k > cap) {
      cap = (n + k) * 2 + 64;
      p = (uint8_t *)realloc(p, cap);
    }
  }

  void b(uint8_t v) {
    need(1);
    p[n++] = v;
  }

  void bytes(const void *s, uint32_t k) {
    need(k);
    memcpy(p + n, s, k);
    n += k;
  }

  void u(uint32_t v) {
    do {
      uint8_t c = v & 0x7f;
      v >>= 7;
      if (v) {
        c |= 0x80;
      }
      b(c);
    } while (v);
  }

  void s(int64_t v) {
    for (;;) {
      uint8_t c = v & 0x7f;
      v >>= 7;
      if ((v == 0 && !(c & 0x40)) || (v == -1 && (c & 0x40))) {
        b(c);
        return;
      }
      b(c | 0x80);
    }
  }

  void str(const char *t) {
    uint32_t k = (uint32_t)strlen(t);
    u(k);
    bytes(t, k);
  }

  void section(WasmSection id, const WasmBytes &body) {
    b(id);
    u(body.n);
    bytes(body.p, body.n);
  }
};
