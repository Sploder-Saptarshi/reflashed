#include "program.h"

namespace pixelbender {

Op *Program::add(Opcode opcode, int to, int a, int b) {
  if (count + 1 >= capacity) {
    u32 larger = capacity ? capacity * 2 : 32;
    Op *copy = (Op *)malloc(larger * sizeof(Op));
    memset(copy, 0, larger * sizeof(Op));
    if (ops) {
      memcpy(copy, ops, count * sizeof(Op));
    }
    free(ops);
    ops = copy;
    capacity = larger;
  }
  Op *op = &ops[count++];
  op->opcode = opcode;
  op->to = to;
  op->a = a;
  op->b = b;
  return op;
}

void Program::clear() {
  free(ops);
  ops = 0;
  count = capacity = 0;
}

namespace {

int countBits(u32 bits) {
  int n = 0;
  for (; bits; bits &= bits - 1) {
    n++;
  }
  return n;
}

// The registers that an operation names
struct Operands {
  int *registers[4];
  int count;
  bool writesFour;  // from the first on

  Operands(Op &op) : count(0), writesFour(false) {
    switch (op.opcode) {
    case START:
    case END:
    case ELSE:
    case END_IF: break;
    case CONSTANT:
    case COORDINATE_X:
    case COORDINATE_Y:
    case IF: add(op.to); break;
    case OUTPUT:
      add(op.to);
      writesFour = true;
      break;
    case SELECT:
      add(op.to);
      add(op.a);
      add(op.b);
      add(op.value.i);
      writesFour = true;
      break;
    default:
      add(op.to);
      add(op.a);
      add(op.b);
      writesFour = op.opcode == SAMPLE;
    }
  }

  void add(int &operand) { registers[count++] = &operand; }
};

// A bit for each register, and the number of registers in use before each word of bits
class UsedRegisters {
  enum { WORDS = REGISTERS / 32 };

  u32 *used;
  u32 *before;

public:
  UsedRegisters() {
    used = (u32 *)malloc(WORDS * sizeof(u32));
    before = (u32 *)malloc(WORDS * sizeof(u32));
    memset(used, 0, WORDS * sizeof(u32));
  }

  ~UsedRegisters() {
    free(used);
    free(before);
  }

  void add(int r) { used[r % REGISTERS / 32] |= 1u << r % 32; }

  int count() {
    int n = 0;
    for (int i = 0; i < WORDS; i++) {
      before[i] = n;
      n += countBits(used[i]);
    }
    return n;
  }

  // After count()
  int newNumber(int r) const {
    int word = r % REGISTERS / 32;
    return before[word] + countBits(used[word] & ((1u << r % 32) - 1));
  }
};

}  // namespace

int Program::renumberRegisters() {
  UsedRegisters used;
  for (u32 i = 0; i < count; i++) {
    Operands operands(ops[i]);
    for (int k = 0; k < operands.count; k++) {
      used.add(*operands.registers[k]);
    }
    for (int component = 1; operands.writesFour && component < 4; component++) {
      used.add(ops[i].to + component);
    }
  }
  int registers = used.count();
  for (u32 i = 0; i < count; i++) {
    Operands operands(ops[i]);
    for (int k = 0; k < operands.count; k++) {
      *operands.registers[k] = used.newNumber(*operands.registers[k]);
    }
  }
  return registers;
}

}  // namespace pixelbender
