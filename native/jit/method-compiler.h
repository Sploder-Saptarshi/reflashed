// Compiles one ActionScript 3 method: from nanojit LIR, as CodegenLIR leaves it, to a wasm function.
//
// Shape of the generated function (one module each, importing the engine's memory, table, stack pointer
// and longjmp tag):
//
//   prologue: frame = (sp - framesize) & -16; sp = frame; a LIR_allocp is frame + offset
//   loop $dispatch
//     try                                   (only if the method has a TRY: CodegenLIR's setjmp)
//       block $B[n-1] ... block $B[0]
//         br_table $bb                      (entry, and every backward jump, goes through here)
//       end  <code of block 0>
//       end  <code of block 1> ...
//     catch longjmp                         (env == our jmpbuf: setjmp returns val, resume after it)
//   end
//
// A LIR block starts at each label (and after the setjmp call). Forward jumps are plain br/br_if to the
// block's label; backward jumps set $bb and branch to $dispatch. Every LIR value lives in a wasm local
// (immediates are folded into their uses); unused pure values are not computed at all.
#pragma once

#include "jit.h"
#include "wasm-bytes.h"

using namespace avmplus;
using namespace nanojit;

extern "C" void *malloc(size_t);
extern "C" int reflashed_jit_setjmp_marker(void *, int);
// [0] wasm bytes, [1] LIR instructions, [2] blocks, [3] failures
extern "C" uint32_t reflashed_jit_wstats[4];

inline bool isSetjmp(LIns *i) {
  return i->isCall() && i->callInfo()->_address == (uintptr_t)reflashed_jit_setjmp_marker;
}

// The values that an instruction reads: the arguments of a call, or its operands
struct Operands {
  LIns *at[MAXARGS];
  uint32_t count;

  Operands(LIns *i) : count(0) {
    if (i->isCall()) {
      for (uint32_t a = 0; a < i->argc(); a++) {
        add(i->arg(a));
      }
      return;
    }

    switch (repKinds[i->opcode()]) {
    case LRK_Op1:
    case LRK_Op1b:
    case LRK_Ld:
    case LRK_Jtbl: add(i->oprnd1()); break;
    case LRK_Op2:
      // a jump's second operand is its target
      if (!i->isop(LIR_j)) {
        add(i->oprnd1());
      }
      if (!i->isop(LIR_j) && !i->isop(LIR_jt) && !i->isop(LIR_jf)) {
        add(i->oprnd2());
      }
      break;
    case LRK_St:
      add(i->oprnd1());
      add(i->oprnd2());
      break;
    case LRK_Op3:
      add(i->oprnd1());
      add(i->oprnd2());
      // the third one of an addition that jumps on overflow is its target
      if (i->isop(LIR_cmovi) || i->isop(LIR_cmovd)) {
        add(i->oprnd3());
      }
      break;
    default: break;
    }
  }

private:
  // constants are written where they are used
  void add(LIns *value) {
    if (!value->isImmAny()) {
      at[count++] = value;
    }
  }
};

// One number for each instruction
class Numbers {
  int32_t *numbers;

  Numbers(const Numbers &);
  Numbers &operator=(const Numbers &);

public:
  Numbers() : numbers(NULL) {}

  Numbers(uint32_t count, int32_t value) : numbers(NULL) { fill(count, value); }

  ~Numbers() { free(numbers); }

  void fill(uint32_t count, int32_t value) {
    numbers = (int32_t *)realloc(numbers, count * sizeof(int32_t));
    for (uint32_t k = 0; k < count; k++) {
      numbers[k] = value;
    }
  }

  int32_t &operator[](uint32_t k) { return numbers[k]; }
};

struct MethodCompiler {
  Allocator &alloc;
  LIns **ins;
  uint32_t nins;
  HashMap<LIns *, int32_t> idx;  // instruction -> position
  Numbers loc;  // position -> wasm local (-1: none)
  Numbers uses;  // position -> use count
  Numbers blockOf;  // position of the first instruction of a block -> block number (-1: any other)
  Numbers allocOff;  // position of an allocp -> frame offset
  Numbers spillOff;  // position -> frame slot for GC visibility (-1: not spilled)
  int nblocks;
  uint32_t frameSize;
  int nsigs;  // signatures this method's module declares: allSigs[0..nsigs)
  int setjmpPos, resumeBlock;
  uint8_t fnRet;
  bool returns;  // has a return at all
  uint32_t nI32, nF64;  // value locals (after the fixed ones)
  WasmBytes code;
  // A shared module is one for all methods of a shape: what tells them apart, large constants and the offsets
  // of fields, is in a table in memory (`constants`), whose address the module imports.
  bool shared;
  WasmBytes constants;
  bool ok;
  const char *why;

  // fixed locals: 0..2 params, then these
  enum { L_BB = 3, L_FRAME, L_OLDSP, L_SJENV, L_SJRES, L_TMP, L_TMP64 /* i64 */, L_FIXED_END };

  uint32_t firstI32, firstF64;

  MethodCompiler(Allocator &a)
      : alloc(a), ins(NULL), nins(0), idx(a, 4096), nblocks(0), frameSize(0), nsigs(0), setjmpPos(-1),
        resumeBlock(-1), fnRet(I32), returns(false), nI32(0), nF64(0), shared(false), ok(true), why(NULL) {}

  ~MethodCompiler() { free(ins); }

  bool analyse(Fragment *frag);  // false: the interpreter has to run this method
  void writeBody();
  void writeModule(WasmBytes &m);

private:
  void readInstructions(Fragment *frag);
  void survey();
  void shareAllocations();
  void numberBlocks();
  void spillForCollector();
  bool needsLocal(uint32_t k);
  void assignLocals();
  void extendOverLoops(Numbers &last);
  int signatureIndex(const CallInfo *ci);
  void emit(LIns *i, int cur);

  void fail(const char *w) {
    if (ok) {
      ok = false;
      why = w;
    }
  }

  int32_t pos(LIns *i) { return idx.get(i); }

  // push the value of LIR instruction i
  void get(LIns *i) {
    if (i->isImmI()) {
      i32c(i->immI());
      return;
    }
    if (i->isImmD()) {
      code.b(F64_CONST);
      double d = i->immD();
      code.bytes(&d, 8);
      return;
    }
    int32_t p = pos(i);
    if (i->isop(LIR_allocp)) {
      lget(L_FRAME);
      i32c(allocOff[p]);
      code.b(I32_ADD);
      return;
    }
    if (loc[p] < 0) {
      fail("value without local");
      i32c(0);
      return;
    }
    code.b(LOCAL_GET);
    code.u(loc[p]);
  }

  void set(LIns *i) {
    int32_t p = pos(i);
    code.b(LOCAL_SET);
    code.u(loc[p]);
    if (spillOff[p] >= 0) {  // keep a copy where MMgc's conservative stack scan can see it
      lget(L_FRAME);
      lget(loc[p]);
      code.b(I32_STORE);
      code.u(2);
      code.u((uint32_t)spillOff[p]);
    }
  }

  void lget(uint32_t l) {
    code.b(LOCAL_GET);
    code.u(l);
  }

  void lset(uint32_t l) {
    code.b(LOCAL_SET);
    code.u(l);
  }

  void i32c(int32_t v) {
    if (shared && (v >= 4096 || v < -4096)) {
      lift(v);
      return;
    }
    code.b(I32_CONST);
    code.s(v);
  }

  // push a constant from the shared module's table
  void lift(int32_t v) {
    code.b(GLOBAL_GET);
    code.u(1);
    code.b(I32_LOAD);
    code.u(2);
    code.u(constants.n);
    constants.bytes(&v, 4);
  }

  // address operand + memarg for a load/store with displacement d
  void memarg(int32_t d, uint32_t align) {
    code.u(align);
    code.u((uint32_t)d);
  }

  void addr(LIns *base, int32_t &d) {
    // in the frame: all of it goes into the offset
    if (base->isop(LIR_allocp) && d + allocOff[pos(base)] >= 0) {
      d += allocOff[pos(base)];
      lget(L_FRAME);
      return;
    }
    get(base);
    if (shared && d) {
      lift(d);
    } else if (d < 0) {
      i32c(d);
    } else {
      return;
    }
    code.b(I32_ADD);
    d = 0;
  }

  // depth of branch target block j from code of block cur (we are inside $B[cur+1..n-1], try, loop)
  void jumpTo(int cur, int j, int extra) {
    if (j > cur) {
      code.b(BR);
      code.u(j - cur - 1 + extra);
    } else {
      i32c(j);
      lset(L_BB);
      code.b(BR);
      code.u(nblocks - 1 - cur + (setjmpPos >= 0 ? 1 : 0) + extra);
    }
  }

  // jump if the value on the stack is not 0
  void jumpIf(int cur, int j) {
    if (j > cur) {
      code.b(BR_IF);
      code.u(j - cur - 1);
    } else {
      code.b(IF);
      code.b(VOIDT);
      jumpTo(cur, j, 1);
      code.b(END);
    }
  }

  void condJump(int cur, int j, LIns *cond, bool ifTrue) {
    get(cond);
    if (!ifTrue) {
      code.b(I32_EQZ);
    }
    jumpIf(cur, j);
  }

  int targetBlock(LIns *label) {
    int32_t p = pos(label);
    if (blockOf[p] < 0) {
      fail("branch to non-label");
    }
    return blockOf[p];
  }

  bool hasEffect(LIns *i) {
    if (i->isCall()) {
      return !i->callInfo()->_isPure;
    }
    if (i->isStore()) {
      return true;
    }
    switch (i->opcode()) {
    case LIR_addjovi:
    case LIR_subjovi:
    case LIR_muljovi:
    case LIR_j:
    case LIR_jt:
    case LIR_jf:
    case LIR_jtbl:
    case LIR_label:
    case LIR_reti:
    case LIR_retd:
    case LIR_unreachable: return true;
    default: return false;
    }
  }
};
