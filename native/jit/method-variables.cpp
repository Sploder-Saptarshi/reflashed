// ActionScript's local variables, as wasm locals.
//
// CodegenLIR keeps a method's variables, scopes and operand stack in an array in the frame (a LIR_allocp),
// and loads what it needs of it anew in each block. nanojit had few registers; for a wasm engine a load that
// has to wait for the store before it, once per variable and turn of a loop, is most of what a loop takes. So
// each such place in the frame has a wasm local too, which holds what was last stored there, and loads read
// that.
//
// The stores stay: the collector finds in the frame what the variables refer to.
#include "method-compiler.h"

namespace {

// What a word of the frame is accessed as
enum { AS_I32 = 1, AS_F64 = 2, AS_F64_END = 4 /* second word */, AS_OTHER = 8 };

// More would cost the browser's compiler more than they save
const int MAX_VARIABLES = 4000;

struct Access {
  LIns *base;
  int32_t offset;
  uint8_t as;
};

bool isAccess(LIns *i, Access &access) {
  if (i->isLoad()) {
    access.base = i->oprnd1();
  } else if (i->isStore()) {
    access.base = i->oprnd2();
  } else {
    return false;
  }
  access.offset = i->disp();
  switch (i->opcode()) {
  case LIR_ldi:
  case LIR_sti: access.as = AS_I32; break;
  case LIR_ldd:
  case LIR_std: access.as = AS_F64; break;
  default: access.as = AS_OTHER; break;
  }
  return true;
}

}  // namespace

// Fills in `variable`. Only places in the frame whose address nothing else is given: no call, no other
// instruction.
void MethodCompiler::findVariables() {
  variable.fill(nins, -1);
  Numbers firstWord(nins, -1);  // position of an allocp -> its first word in `words`
  Numbers isShown(nins, 0);  // position of an allocp -> its address is used for more than loads and stores
  int32_t total = 0;
  for (uint32_t k = 0; k < nins; k++) {
    LIns *i = ins[k];
    if (i->isop(LIR_livep)) {
      continue;
    }
    Access access;
    bool accesses = isAccess(i, access);
    Operands operands(i);
    for (uint32_t a = 0; a < operands.count; a++) {
      LIns *x = operands.at[a];
      if (!x->isop(LIR_allocp)) {
        continue;
      }
      bool isBase = accesses && x == access.base && !(i->isStore() && i->oprnd1() == x);
      if (!isBase || access.offset < 0 || access.offset % 4 || access.offset + 4 > (int32_t)x->size()) {
        isShown[pos(x)] = 1;
      }
    }
  }
  for (uint32_t k = 0; k < nins; k++) {
    if (ins[k]->isop(LIR_allocp) && !isShown[k]) {
      firstWord[k] = total;
      total += (int32_t)((ins[k]->size() + 3) / 4) + 1;
    }
  }
  if (!total) {
    return;
  }

  Numbers words(total, 0), isLoaded(total, 0);
  for (uint32_t k = 0; k < nins; k++) {
    Access access;
    if (!isAccess(ins[k], access) || !access.base->isop(LIR_allocp) || firstWord[pos(access.base)] < 0) {
      continue;
    }
    int32_t word = firstWord[pos(access.base)] + access.offset / 4;
    words[word] |= access.as;
    if (access.as != AS_I32) {
      words[word + 1] |= access.as == AS_F64 ? AS_F64_END : AS_OTHER;
    }
    if (ins[k]->isLoad()) {
      isLoaded[word] = 1;
    }
  }

  Numbers number(total, -1);  // word -> number of the variable among those of its type
  for (int32_t w = 0; w < total && nVarI32 + nVarF64 < MAX_VARIABLES; w++) {
    if (!isLoaded[w]) {
      continue;
    }
    if (words[w] == AS_I32) {
      number[w] = (int32_t)nVarI32++;
    } else if (words[w] == AS_F64 && words[w + 1] == AS_F64_END) {
      number[w] = (int32_t)nVarF64++;
    }
  }
  const int32_t firstVariable = (int32_t)(firstF64 + nF64);
  for (uint32_t k = 0; k < nins; k++) {
    Access access;
    if (!isAccess(ins[k], access) || !access.base->isop(LIR_allocp) || firstWord[pos(access.base)] < 0) {
      continue;
    }
    int32_t n = number[firstWord[pos(access.base)] + access.offset / 4];
    if (n >= 0) {
      variable[k] = firstVariable + n + (access.as == AS_F64 ? (int32_t)nVarI32 : 0);
    }
  }
}
