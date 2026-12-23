// A shader as ssmir runs it. ssmir is AIR's shader interpreter; its registers are numbered by component, so
// that register 2's green is component 9.
#pragma once
#include "avmplus.h"

typedef unsigned int u32;
typedef unsigned char u8;

extern "C" {
void *malloc(unsigned long);
void free(void *);
}

namespace pixelbender {

// Of ssmir's opcodes, those that the loader treats differently from others
enum Opcode {
  MOV = 0,
  ADD = 1,
  SUB = 2,
  MUL = 3,
  DIV = 4,
  MIN = 5,
  MAX = 6,
  MOD = 7,
  POW = 8,
  STEP = 9,
  ATAN2 = 0xa,
  ABS = 0xb,
  RECIPROCAL = 0xc,
  SIN = 0xd,
  COS = 0xe,
  TAN = 0xf,
  ASIN = 0x10,
  ACOS = 0x11,
  ATAN = 0x12,
  SIGN = 0x13,
  SQRT = 0x14,
  RECIPROCAL_SQRT = 0x15,
  EXP = 0x16,
  EXP2 = 0x17,
  LOG = 0x18,
  LOG2 = 0x19,
  FLOOR = 0x1a,
  CEIL = 0x1b,
  FRACT = 0x1c,
  FLOAT_EQUAL = 0x1d,
  FLOAT_NOT_EQUAL = 0x1e,
  FLOAT_LESS = 0x1f,
  FLOAT_LESS_EQUAL = 0x20,
  FLOAT_TO_INT = 0x21,
  INT_ADD = 0x30,
  INT_SUB = 0x31,
  INT_MUL = 0x32,
  INT_DIV = 0x33,
  NOT = 0x34,
  OR = 0x35,
  AND = 0x36,
  XOR = 0x37,
  INT_EQUAL = 0x38,
  INT_NOT_EQUAL = 0x39,
  INT_LESS = 0x3a,
  INT_LESS_EQUAL = 0x3b,
  INT_TO_FLOAT = 0x3c,
  CLEAR_IF_ZERO = 0x3d,
  START = 0x81,
  END = 0x82,
  CONSTANT = 0x83,
  SAMPLE = 0x84,
  COORDINATE_X = 0x85,
  COORDINATE_Y = 0x86,
  OUTPUT = 0x87,
  SELECT = 0x88,
  IF = 0x89,
  ELSE = 0x8a,
  END_IF = 0x8b
};

union Number {
  int i;
  float f;
};

// The layout is ssmir's: 20 bytes
struct Op {
  u8 opcode;
  u8 flag;  // SAMPLE: linear. START: precise
  u8 mask;
  u8 texture;
  int to;
  int a;
  int b;
  Number value;  // CONSTANT: its value. SELECT: a third register. START: the number of textures
};

// Where the registers that are not the shader's begin. The registers for integers are the shader's from
// 0x8000
enum { CONSTANTS = 0x40000, TEMPORARIES = 0x60000, REGISTERS = 0x80000 };

struct Program {
  Op *ops;  // 0: there is no shader, or the bytecode is invalid
  u32 count;
  u32 capacity;

  int outputType() const { return ops[0].a; }

  int textures() const { return ops[0].value.i; }

  Op *add(Opcode opcode, int to = 0, int a = 0, int b = 0);
  void clear();

  // Numbers the registers in use from 0 on, in ascending order, and returns how many there are
  int renumberRegisters();
};

}  // namespace pixelbender
