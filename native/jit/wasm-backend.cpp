/* wasm-backend.cpp: nanojit LIR (as CodegenLIR leaves it) -> one wasm function, compiled and placed in the
 * function table by the host (host_jit_compile).
 *
 * Shape of the generated function (one module each, importing the engine's memory, table, stack pointer
 * and longjmp tag):
 *
 *   prologue: frame = (sp - framesize) & -16; sp = frame; every LIR_allocp gets frame + offset
 *   loop $dispatch
 *     try                                   (only if the method has a TRY: CodegenLIR's setjmp)
 *       block $B[n-1] ... block $B[0]
 *         br_table $bb                      (entry, and every backward jump, goes through here)
 *       end  <code of block 0>
 *       end  <code of block 1> ...
 *     catch longjmp                         (env == our jmpbuf: setjmp returns val, resume after it)
 *   end
 *
 * A LIR block starts at each label (and after the setjmp call). Forward jumps are plain br/br_if to the
 * block's label; backward jumps set $bb and branch to $dispatch. Every LIR value lives in a wasm local
 * (immediates are folded into their uses); unused pure values are not computed at all.
 */
#include "avmplus.h"
#include "CodegenLIR.h"
using namespace avmplus;
using namespace nanojit;

extern "C" int printf(const char *, ...);
extern "C" void *malloc(size_t);
extern "C" void *realloc(void *, size_t);
extern "C" void free(void *);
extern "C" int host_jit_compile(const uint8_t *bytes, int len);
extern "C" int reflashed_jit_setjmp_marker(void *, int);
extern "C" int reflashed_jit_trace;
// [0] wasm bytes, [1] LIR instructions, [2] blocks, [3] failures
extern "C" uint32_t reflashed_jit_wstats[4];
uint32_t reflashed_jit_wstats[4];

namespace {

struct Buf {
  uint8_t *p;
  uint32_t n, cap;

  Buf() : p(NULL), n(0), cap(0) {}

  ~Buf() { free(p); }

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

  void s(int32_t v) {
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

  void s64(int64_t v) {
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

  void sect(uint8_t id, Buf &body) {
    b(id);
    u(body.n);
    bytes(body.p, body.n);
  }
};

enum { I32 = 0x7f, I64 = 0x7e, F32 = 0x7d, F64 = 0x7c, VOIDT = 0x40 };

// wasm signature of a call, from a CallInfo (an indirect call's first argument is the target)
struct Sig {
  uint8_t ret;
  uint8_t nargs;
  uint8_t args[16];
};

// The call signatures of every method compiled so far, in order of first use. All modules number their types
// alike (T_* first, then these), so the page can put the bodies of many modules into one without rewriting
// them (src/player/host/engine/wasm-merge.ts).
enum { T_FN_I32, T_FN_F64, T_TAG, T_SIGS };

static Sig *allSigs;
static int nAllSigs, capAllSigs;

static uint8_t wty(ArgType t) {
  return t == ARGTYPE_D ? F64 : I32;
}

struct Gen {
  Allocator &alloc;
  LIns **ins;
  uint32_t nins;
  HashMap<LIns *, int32_t> idx;  // instruction -> position
  int32_t *loc;  // position -> wasm local (-1: none)
  int32_t *uses;  // position -> use count
  int32_t *blockOf;  // position of a label (or setjmp resume) -> block number
  int32_t *allocOff;  // position of an allocp -> frame offset
  int32_t *spillOff;  // position -> frame slot for GC visibility (-1: not spilled)
  int nblocks;
  uint32_t frameSize;
  int nsigs;  // signatures this method's module declares: allSigs[0..nsigs)
  int setjmpPos, resumeBlock;
  uint8_t fnRet;
  bool returns;  // has a return at all
  uint32_t nI32, nF64;  // value locals (after the fixed ones)
  Buf code;
  bool ok;
  const char *why;

  // fixed locals: 0..2 params, then these
  enum { L_BB = 3, L_FRAME, L_OLDSP, L_SJENV, L_SJRES, L_TMP, L_TMP64 /* i64 */, L_FIXED_END };

  uint32_t firstI32, firstF64;

  Gen(Allocator &a)
      : alloc(a), ins(NULL), nins(0), idx(a, 4096), loc(NULL), uses(NULL), blockOf(NULL), allocOff(NULL),
        spillOff(NULL), nblocks(0), frameSize(0), nsigs(0), setjmpPos(-1), resumeBlock(-1), fnRet(I32),
        returns(false), nI32(0), nF64(0), ok(true), why(NULL) {}

  void fail(const char *w) {
    if (ok) {
      ok = false;
      why = w;
    }
  }

  int sigIndex(const CallInfo *ci) {
    ArgType at[MAXARGS];
    uint32_t argc = ci->getArgTypes(at);  // right-to-left
    Sig s;
    s.ret = ci->returnType() == ARGTYPE_V ? VOIDT : wty(ci->returnType());
    uint32_t first = ci->isIndirect() ? 1 : 0;  // leftmost argument is the target
    s.nargs = 0;
    for (int32_t i = (int32_t)argc - 1 - (int32_t)first; i >= 0; i--) {
      if (at[i] == ARGTYPE_F || at[i] == ARGTYPE_F4) {
        fail("arg type");
        return 0;
      }
      if (s.nargs >= 16) {
        fail("too many args");
        return 0;
      }
      s.args[s.nargs++] = wty(at[i]);
    }
    int k = 0;
    while (k < nAllSigs && !(allSigs[k].ret == s.ret && allSigs[k].nargs == s.nargs &&
                             !memcmp(allSigs[k].args, s.args, s.nargs))) {
      k++;
    }
    if (k == nAllSigs) {
      if (nAllSigs == capAllSigs) {
        int cap = capAllSigs ? capAllSigs * 2 : 64;
        Sig *p = (Sig *)realloc(allSigs, cap * sizeof(Sig));
        if (!p) {
          fail("out of memory");
          return 0;
        }
        allSigs = p;
        capAllSigs = cap;
      }
      allSigs[nAllSigs++] = s;
    }
    if (k >= nsigs) {
      nsigs = k + 1;
    }
    return T_SIGS + k;
  }

  int32_t pos(LIns *i) { return idx.get(i); }

  // push the value of LIR instruction i
  void get(LIns *i) {
    if (i->isImmI()) {
      code.b(0x41);
      code.s(i->immI());
      return;
    }
    if (i->isImmD()) {
      code.b(0x44);
      double d = i->immD();
      code.bytes(&d, 8);
      return;
    }
    int32_t p = pos(i);
    if (loc[p] < 0) {
      fail("value without local");
      code.b(0x41);
      code.b(0);
      return;
    }
    code.b(0x20);
    code.u(loc[p]);
  }

  void set(LIns *i) {
    int32_t p = pos(i);
    code.b(0x21);
    code.u(loc[p]);
    if (spillOff[p] >= 0) {  // keep a copy where MMgc's conservative stack scan can see it
      lget(L_FRAME);
      lget(loc[p]);
      code.b(0x36);
      code.u(2);
      code.u((uint32_t)spillOff[p]);
    }
  }

  void lget(uint32_t l) {
    code.b(0x20);
    code.u(l);
  }

  void lset(uint32_t l) {
    code.b(0x21);
    code.u(l);
  }

  void i32c(int32_t v) {
    code.b(0x41);
    code.s(v);
  }

  // address operand + memarg for a load/store with displacement d
  void memarg(int32_t d, uint32_t align) {
    code.u(align);
    code.u((uint32_t)d);
  }

  void addr(LIns *base, int32_t &d) {
    get(base);
    if (d < 0) {
      i32c(d);
      code.b(0x6a);
      d = 0;
    }
  }

  // depth of branch target block j from code of block cur (we are inside $B[cur+1..n-1], try, loop)
  void jumpTo(int cur, int j, int extra) {
    if (j > cur) {
      code.b(0x0c);
      code.u(j - cur - 1 + extra);
    } else {
      i32c(j);
      lset(L_BB);
      code.b(0x0c);
      code.u(nblocks - 1 - cur + (setjmpPos >= 0 ? 1 : 0) + extra);
    }
  }

  void condJump(int cur, int j, LIns *cond, bool ifTrue) {
    get(cond);
    if (!ifTrue) {
      code.b(0x45);
    }
    if (j > cur) {
      code.b(0x0d);
      code.u(j - cur - 1);
    } else {
      code.b(0x04);
      code.b(VOIDT);
      jumpTo(cur, j, 1);
      code.b(0x0b);
    }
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

  void emitIns(LIns *i, int cur) {
    LOpcode op = i->opcode();
    int32_t p = pos(i);
    if (!i->isV() && uses[p] == 0 && !hasEffect(i)) {
      return;  // dead value
    }
    switch (op) {
    case LIR_start:
    case LIR_regfence:
    case LIR_livei:
    case LIR_lived:
    case LIR_file:
    case LIR_line:
    case LIR_pc:
    case LIR_comment:
    case LIR_safe:
    case LIR_endsafe:
    case LIR_memfence:
    case LIR_label:
    case LIR_immi:
    case LIR_immd:
    case LIR_allocp: return;
    case LIR_parami:
      if (i->paramKind() == 0) {
        lget(i->paramArg());
        set(i);
      }
      // callee-saved register params: meaningless here
      else {
        i32c(0);
        set(i);
      }
      return;
    case LIR_unreachable: code.b(0x00); return;
    case LIR_reti:
    case LIR_retd:
      get(i->oprnd1());
      lget(L_OLDSP);
      code.b(0x24);
      code.u(0);
      code.b(0x0f);
      return;
    // loads
    case LIR_ldi:
    case LIR_ldc2i:
    case LIR_lds2i:
    case LIR_lduc2ui:
    case LIR_ldus2ui:
    case LIR_ldd:
    case LIR_ldf2d: {
      int32_t d = i->disp();
      addr(i->oprnd1(), d);
      switch (op) {
      case LIR_ldi:
        code.b(0x28);
        memarg(d, 0);
        break;
      case LIR_ldc2i:
        code.b(0x2c);
        memarg(d, 0);
        break;
      case LIR_lds2i:
        code.b(0x2e);
        memarg(d, 0);
        break;
      case LIR_lduc2ui:
        code.b(0x2d);
        memarg(d, 0);
        break;
      case LIR_ldus2ui:
        code.b(0x2f);
        memarg(d, 0);
        break;
      case LIR_ldd:
        code.b(0x2b);
        memarg(d, 0);
        break;
      // ldf2d
      default:
        code.b(0x2a);
        memarg(d, 0);
        code.b(0xbb);
        break;
      }
      set(i);
      return;
    }
    // stores: oprnd1 = value, oprnd2 = base
    case LIR_sti:
    case LIR_sti2c:
    case LIR_sti2s:
    case LIR_std:
    case LIR_std2f: {
      int32_t d = i->disp();
      addr(i->oprnd2(), d);
      get(i->oprnd1());
      switch (op) {
      case LIR_sti: code.b(0x36); break;
      case LIR_sti2c: code.b(0x3a); break;
      case LIR_sti2s: code.b(0x3b); break;
      case LIR_std: code.b(0x39); break;
      // std2f
      default:
        code.b(0xb6);
        code.b(0x38);
        break;
      }
      memarg(d, 0);
      return;
    }
    case LIR_callv:
    case LIR_calli:
    case LIR_calld: {
      const CallInfo *ci = i->callInfo();
      uint32_t argc = i->argc();
      if (ci->_address == (uintptr_t)reflashed_jit_setjmp_marker) {
        // setjmp(jmpbuf): clear the id the interpreter's setjmp test reads, remember the buffer,
        // return 0 now and val after a longjmp to it (see the catch in finish())
        get(i->arg(argc - 1));
        code.b(0x22);
        code.u(L_SJENV);
        i32c(0);
        code.b(0x36);
        memarg(0, 0);
        i32c(0);
        lset(L_SJRES);
        return;  // the call's local is L_SJRES (see assignLocals)
      }
      bool ind = ci->isIndirect();
      for (int32_t a = (int32_t)argc - 1 - (ind ? 1 : 0); a >= 0; a--) {
        get(i->arg(a));
      }
      if (ind) {
        get(i->arg(argc - 1));
      } else {
        i32c((int32_t)ci->_address);
      }
      code.b(0x11);
      code.u(sigIndex(ci));
      code.b(0x00);
      if (!i->isV()) {
        if (uses[p]) {
          set(i);
        } else {
          code.b(0x1a);
        }
      }
      return;
    }
    case LIR_j: jumpTo(cur, targetBlock(i->getTarget()), 0); return;
    case LIR_jt:
    case LIR_jf: condJump(cur, targetBlock(i->getTarget()), i->oprnd1(), op == LIR_jt); return;
    case LIR_jtbl: {
      uint32_t n = i->getTableSize();
      // block $e[n-1] .. block $e[0] (br_table) end: jump to target 0, end: target 1, ...
      for (uint32_t k = 0; k < n; k++) {
        code.b(0x02);
        code.b(VOIDT);
      }
      get(i->oprnd1());
      code.b(0x0e);
      code.u(n);
      for (uint32_t k = 0; k < n; k++) {
        code.u(k);
      }
      code.u(n - 1);
      for (uint32_t k = 0; k < n; k++) {
        code.b(0x0b);
        // now inside n-1-k of the $e blocks
        jumpTo(cur, targetBlock(i->getTarget(k)), n - 1 - k);
      }
      return;
    }
    case LIR_addjovi:
    case LIR_subjovi:
    case LIR_muljovi: {
      get(i->oprnd1());
      code.b(0xac);
      get(i->oprnd2());
      code.b(0xac);
      code.b(op == LIR_addjovi ? 0x7c : op == LIR_subjovi ? 0x7d : 0x7e);
      code.b(0x22);
      code.u(L_TMP64);
      code.b(0xa7);
      set(i);
      // i64.ne: overflowed
      lget(L_TMP64);
      get(i);
      code.b(0xac);
      code.b(0x52);
      {
        int j = targetBlock(i->getTarget());
        if (j > cur) {
          code.b(0x0d);
          code.u(j - cur - 1);
        } else {
          code.b(0x04);
          code.b(VOIDT);
          jumpTo(cur, j, 1);
          code.b(0x0b);
        }
      }
      return;
    }
    default: break;
    }
    // pure value computations
    switch (op) {
    case LIR_eqi:
    case LIR_lti:
    case LIR_gti:
    case LIR_lei:
    case LIR_gei:
    case LIR_ltui:
    case LIR_gtui:
    case LIR_leui:
    case LIR_geui: {
      static const uint8_t o[] = {0x46, 0x48, 0x4a, 0x4c, 0x4e, 0x49, 0x4b, 0x4d, 0x4f};
      get(i->oprnd1());
      get(i->oprnd2());
      code.b(o[op - LIR_eqi]);
      break;
    }
    case LIR_eqd:
    case LIR_ltd:
    case LIR_gtd:
    case LIR_led:
    case LIR_ged: {
      static const uint8_t o[] = {0x61, 0x63, 0x64, 0x65, 0x66};
      get(i->oprnd1());
      get(i->oprnd2());
      code.b(o[op - LIR_eqd]);
      break;
    }
    case LIR_negi:
      i32c(0);
      get(i->oprnd1());
      code.b(0x6b);
      break;
    case LIR_noti:
      get(i->oprnd1());
      i32c(-1);
      code.b(0x73);
      break;
    case LIR_addi:
    case LIR_subi:
    case LIR_muli:
    case LIR_andi:
    case LIR_ori:
    case LIR_xori:
    case LIR_lshi:
    case LIR_rshi:
    case LIR_rshui: {
      uint8_t o = 0;
      switch (op) {
      case LIR_addi: o = 0x6a; break;
      case LIR_subi: o = 0x6b; break;
      case LIR_muli: o = 0x6c; break;
      case LIR_andi: o = 0x71; break;
      case LIR_ori: o = 0x72; break;
      case LIR_xori: o = 0x73; break;
      case LIR_lshi: o = 0x74; break;
      case LIR_rshi: o = 0x75; break;
      default: o = 0x76; break;
      }
      get(i->oprnd1());
      get(i->oprnd2());
      code.b(o);
      break;
    }
    case LIR_negd:
      get(i->oprnd1());
      code.b(0x9a);
      break;
    case LIR_absd:
      get(i->oprnd1());
      code.b(0x99);
      break;
    case LIR_sqrtd:
      get(i->oprnd1());
      code.b(0x9f);
      break;
    case LIR_addd:
    case LIR_subd:
    case LIR_muld:
    case LIR_divd: {
      static const uint8_t o[] = {0xa0, 0xa1, 0xa2, 0xa3};
      get(i->oprnd1());
      get(i->oprnd2());
      code.b(o[op - LIR_addd]);
      break;
    }
    case LIR_cmovi:
    case LIR_cmovd:
      get(i->oprnd2());
      get(i->oprnd3());
      get(i->oprnd1());
      code.b(0x1b);
      break;
    case LIR_i2d:
      get(i->oprnd1());
      code.b(0xb7);
      break;
    case LIR_ui2d:
      get(i->oprnd1());
      code.b(0xb8);
      break;
    // i32.trunc_sat_f64_s
    case LIR_d2i:
      get(i->oprnd1());
      code.b(0xfc);
      code.u(2);
      break;
    case LIR_dlo2i:
      get(i->oprnd1());
      code.b(0xbd);
      code.b(0xa7);
      break;
    case LIR_dhi2i:
      get(i->oprnd1());
      code.b(0xbd);
      code.b(0x42);
      code.b(32);
      code.b(0x88);
      code.b(0xa7);
      break;
    case LIR_ii2d:
      get(i->oprnd1());
      code.b(0xad);
      get(i->oprnd2());
      code.b(0xad);
      code.b(0x42);
      code.b(32);
      code.b(0x86);
      code.b(0x84);
      code.b(0xbf);
      break;
    default:
      fail("unsupported LIR opcode");
      if (reflashed_jit_trace & 3) {
        printf("jit: unsupported LIR opcode %d\n", (int)op);
      }
      return;
    }
    set(i);
  }

  bool run(Fragment *frag) {
    // 1. instructions in program order
    uint32_t cap = 1024;
    ins = (LIns **)malloc(cap * sizeof(LIns *));
    LirReader rd(frag->lastIns);
    for (LIns *i = rd.read(); !i->isop(LIR_start); i = rd.read()) {
      if (nins == cap) {
        cap *= 2;
        ins = (LIns **)realloc(ins, cap * sizeof(LIns *));
      }
      ins[nins++] = i;
    }
    for (uint32_t a = 0, b = nins ? nins - 1 : 0; a < b; a++, b--) {
      LIns *t = ins[a];
      ins[a] = ins[b];
      ins[b] = t;
    }
    loc = (int32_t *)malloc(nins * 4);
    uses = (int32_t *)malloc(nins * 4);
    blockOf = (int32_t *)malloc(nins * 4);
    allocOff = (int32_t *)malloc(nins * 4);
    for (uint32_t k = 0; k < nins; k++) {
      idx.put(ins[k], (int32_t)k);
      loc[k] = -1;
      uses[k] = 0;
      blockOf[k] = -1;
      allocOff[k] = -1;
    }
    reflashed_jit_wstats[1] += nins;

    // 2. uses, blocks, frame, setjmp
    nblocks = 1;
    for (uint32_t k = 0; k < nins; k++) {
      LIns *i = ins[k];
      LOpcode op = i->opcode();
      int nops = 0;
      LIns *ops[4];
      if (i->isCall()) {
        for (uint32_t a = 0; a < i->argc(); a++) {
          LIns *x = i->arg(a);
          if (!x->isImmAny()) {
            uses[pos(x)]++;
          }
        }
      } else {
        switch (repKinds[op]) {
        case LRK_Op1:
        case LRK_Op1b: ops[nops++] = i->oprnd1(); break;
        case LRK_Op2:
          ops[nops++] = i->oprnd1();
          ops[nops++] = i->oprnd2();
          break;
        case LRK_Op3:
          ops[nops++] = i->oprnd1();
          ops[nops++] = i->oprnd2();
          ops[nops++] = i->oprnd3();
          break;
        case LRK_Ld: ops[nops++] = i->oprnd1(); break;
        case LRK_St:
          ops[nops++] = i->oprnd1();
          ops[nops++] = i->oprnd2();
          break;
        case LRK_Jtbl: ops[nops++] = i->oprnd1(); break;
        default: break;
        }
        if (op == LIR_jt || op == LIR_jf) {
          nops = 0;
          ops[nops++] = i->oprnd1();
        }
        for (int a = 0; a < nops; a++) {
          if (ops[a] && !ops[a]->isImmAny()) {
            uses[pos(ops[a])]++;
          }
        }
      }
      if (op == LIR_label && k > 0) {
        blockOf[k] = nblocks++;
      } else if (op == LIR_label) {
        blockOf[k] = 0;
      }
      if (op == LIR_allocp) {
        allocOff[k] = (int32_t)frameSize;
        frameSize += (uint32_t)((i->size() + 7) & ~7);
      }
      if (i->isCall() && i->callInfo()->_address == (uintptr_t)reflashed_jit_setjmp_marker) {
        if (setjmpPos >= 0) {
          fail("two setjmps");
        }
        setjmpPos = (int)k;
        // resume point: numbered below
        if (k + 1 < nins) {
          blockOf[k + 1] = -2;
        }
      }
      if (op == LIR_retd) {
        fnRet = F64;
      }
      if (op == LIR_retd || op == LIR_reti) {
        returns = true;
      }
      if (op == LIR_x || op == LIR_xt || op == LIR_xf || op == LIR_xbarrier || op == LIR_brsavpc ||
          op == LIR_restorepc || op == LIR_pushstate || op == LIR_popstate) {
        fail("guard/side-exit LIR");
      }
    }
    if (setjmpPos >= 0 && setjmpPos + 1 < (int)nins) {
      // number the resume block in program order: renumber everything
      nblocks = 0;
      for (uint32_t k = 0; k < nins; k++) {
        if (k == 0) {
          if (blockOf[0] != -1 || true) {
          }
        }
        bool starts = (k == 0) || ins[k]->isop(LIR_label) || (int)k == setjmpPos + 1;
        if (starts) {
          blockOf[k] = nblocks++;
        } else {
          blockOf[k] = -1;
        }
      }
      resumeBlock = blockOf[setjmpPos + 1];
    } else {
      nblocks = 0;
      for (uint32_t k = 0; k < nins; k++) {
        bool starts = (k == 0) || ins[k]->isop(LIR_label);
        blockOf[k] = starts ? nblocks++ : -1;
      }
    }
    reflashed_jit_wstats[2] += nblocks;

    // 2b. GC visibility: an int/pointer value used in another block, or after a call that may collect,
    // lives in a wasm local the collector cannot see; give it a frame slot written at its definition.
    {
      int32_t *blk = (int32_t *)malloc(nins * 4);
      int32_t *callsBefore = (int32_t *)malloc((nins + 1) * 4);
      spillOff = (int32_t *)malloc(nins * 4);
      int b = -1, nc = 0;
      for (uint32_t k = 0; k < nins; k++) {
        if (blockOf[k] >= 0) {
          b = blockOf[k];
        }
        blk[k] = b;
        callsBefore[k] = nc;
        spillOff[k] = -1;
        // "pure" helpers allocate too (string concat, number boxing)
        if (ins[k]->isCall()) {
          nc++;
        }
      }
      callsBefore[nins] = nc;
      uint32_t base = frameSize;
      for (uint32_t k = 0; k < nins; k++) {
        LIns *i = ins[k];
        int nops = 0;
        LIns *ops[8];
        if (i->isCall()) {
          for (uint32_t a = 0; a < i->argc() && nops < 8; a++) {
            ops[nops++] = i->arg(a);
          }
        } else {
          switch (repKinds[i->opcode()]) {
          case LRK_Op1:
          case LRK_Op1b:
          case LRK_Ld:
          case LRK_Jtbl: ops[nops++] = i->oprnd1(); break;
          case LRK_Op2:
          case LRK_St:
            ops[nops++] = i->oprnd1();
            ops[nops++] = i->oprnd2();
            break;
          case LRK_Op3:
            ops[nops++] = i->oprnd1();
            ops[nops++] = i->oprnd2();
            ops[nops++] = i->oprnd3();
            break;
          default: break;
          }
        }
        if (i->isCall() && i->argc() > 8) {
          for (uint32_t a = 8; a < i->argc(); a++) {
            LIns *x = i->arg(a);
            if (x->isImmAny() || !x->isI()) {
              continue;
            }
            int32_t d = pos(x);
            if (spillOff[d] < 0) {
              spillOff[d] = (int32_t)frameSize;
              frameSize += 4;
            }
          }
        }
        for (int a = 0; a < nops; a++) {
          LIns *x = ops[a];
          if (!x || x->isImmAny() || !x->isI() || x->isop(LIR_allocp)) {
            continue;
          }
          int32_t d = pos(x);
          if (spillOff[d] >= 0) {
            continue;
          }
          if (blk[d] != blk[k] || callsBefore[k] > callsBefore[d + 1]) {
            spillOff[d] = (int32_t)frameSize;
            frameSize += 4;
          }
        }
      }
      reflashed_jit_wstats[2] += 0;
      (void)base;
      free(blk);
      free(callsBefore);
    }

    // 3. locals, shared between values whose live ranges do not overlap. One local per value overflowed V8's
    // limit of 50,000 locals per function on very large methods (FlasCC/CrossBridge code), and the browser
    // rejected the module. LIR is SSA in program order, so a value lives from its definition to its last use,
    // stretched over every loop it is live into (a back edge from j to a label at l <= j keeps a value
    // defined before l and used at or after l alive until j), and over the setjmp resume point (to the end).
    assignLocals();
    if (setjmpPos >= 0) {
      loc[setjmpPos] = L_SJRES;
    }
    return ok;
  }

  bool needsLocal(uint32_t k) {
    LIns *i = ins[k];
    if ((int)k == setjmpPos || i->isImmAny()) {
      return false;
    }
    if (i->isop(LIR_allocp)) {
      return uses[k] > 0;
    }
    if (uses[k] > 0) {
      return true;
    }
    return hasEffect(i) && !i->isCall();  // effectful non-calls (addjovi..) read their own result
  }

  void assignLocals() {
    int32_t *last = (int32_t *)malloc(nins * 4);
    for (uint32_t k = 0; k < nins; k++) {
      last[k] = (int32_t)k;
    }
    // last use of every value; loop edges (from, to-label)
    uint32_t ecap = 64, ne = 0;
    int32_t *el = (int32_t *)malloc(ecap * 4);
    int32_t *ej = (int32_t *)malloc(ecap * 4);
#define EDGE(L, J)                             \
  do {                                         \
    if ((L) <= (J)) {                          \
      if (ne == ecap) {                        \
        ecap *= 2;                             \
        el = (int32_t *)realloc(el, ecap * 4); \
        ej = (int32_t *)realloc(ej, ecap * 4); \
      }                                        \
      el[ne] = (L);                            \
      ej[ne] = (J);                            \
      ne++;                                    \
    }                                          \
  } while (0)
    for (uint32_t k = 0; k < nins; k++) {
      LIns *i = ins[k];
      LOpcode op = i->opcode();
      if (i->isCall()) {
        for (uint32_t a = 0; a < i->argc(); a++) {
          LIns *x = i->arg(a);
          if (!x->isImmAny()) {
            last[pos(x)] = (int32_t)k;
          }
        }
      } else {
        LIns *ops[3];
        int nops = 0;
        switch (repKinds[op]) {
        case LRK_Op1:
        case LRK_Op1b:
        case LRK_Ld:
        case LRK_Jtbl: ops[nops++] = i->oprnd1(); break;
        case LRK_Op2:
        case LRK_St:
          ops[nops++] = i->oprnd1();
          ops[nops++] = i->oprnd2();
          break;
        case LRK_Op3:
          ops[nops++] = i->oprnd1();
          ops[nops++] = i->oprnd2();
          ops[nops++] = i->oprnd3();
          break;
        default: break;
        }
        if (op == LIR_jt || op == LIR_jf) {
          nops = 0;
          ops[nops++] = i->oprnd1();
        }
        for (int a = 0; a < nops; a++) {
          if (ops[a] && !ops[a]->isImmAny()) {
            int32_t d = pos(ops[a]);
            if (last[d] < (int32_t)k) {
              last[d] = (int32_t)k;
            }
          }
        }
      }
      switch (op) {
      case LIR_j:
      case LIR_jt:
      case LIR_jf:
      case LIR_addjovi:
      case LIR_subjovi:
      case LIR_muljovi:
        if (i->getTarget()) {
          EDGE(pos(i->getTarget()), (int32_t)k);
        }
        break;
      case LIR_jtbl:
        for (uint32_t t = 0; t < i->getTableSize(); t++) {
          if (i->getTarget(t)) {
            EDGE(pos(i->getTarget(t)), (int32_t)k);
          }
        }
        break;
      default: break;
      }
    }
    if (setjmpPos >= 0 && setjmpPos + 1 < (int)nins) {
      EDGE(setjmpPos + 1, (int32_t)nins - 1);
    }
#undef EDGE
    // edges sorted by label, with a sparse table for the largest source over a run of labels
    for (uint32_t a = 1; a < ne; a++) {
      int32_t l = el[a], j = ej[a];
      uint32_t b = a;
      while (b > 0 && el[b - 1] > l) {
        el[b] = el[b - 1];
        ej[b] = ej[b - 1];
        b--;
      }
      el[b] = l;
      ej[b] = j;
    }
    uint32_t lg = 1;
    while ((1u << lg) <= ne) {
      lg++;
    }
    int32_t *sp = (int32_t *)malloc((size_t)lg * (ne ? ne : 1) * 4);
    for (uint32_t a = 0; a < ne; a++) {
      sp[a] = ej[a];
    }
    for (uint32_t r = 1; r < lg; r++) {
      for (uint32_t a = 0; a + (1u << r) <= ne; a++) {
        int32_t x = sp[(r - 1) * ne + a], y = sp[(r - 1) * ne + a + (1u << (r - 1))];
        sp[r * ne + a] = x > y ? x : y;
      }
    }
    // labels in (d, u]: edges [lo, hi)
    for (uint32_t k = 0; k < nins && ne; k++) {
      if (!needsLocal(k)) {
        continue;
      }
      int32_t d = (int32_t)k, u = last[k];
      for (;;) {
        uint32_t lo = 0, hi = ne;
        {
          uint32_t a = 0, b = ne;
          while (a < b) {
            uint32_t m = (a + b) / 2;
            if (el[m] <= d) {
              a = m + 1;
            } else {
              b = m;
            }
          }
          lo = a;
        }
        {
          uint32_t a = lo, b = ne;
          while (a < b) {
            uint32_t m = (a + b) / 2;
            if (el[m] <= u) {
              a = m + 1;
            } else {
              b = m;
            }
          }
          hi = a;
        }
        if (lo >= hi) {
          break;
        }
        uint32_t r = 0;
        while ((2u << r) <= hi - lo) {
          r++;
        }
        int32_t x = sp[r * ne + lo], y = sp[r * ne + hi - (1u << r)], m = x > y ? x : y;
        if (m <= u) {
          break;
        }
        u = m;
      }
      last[k] = u;
    }
    free(sp);
    free(el);
    free(ej);
    // linear scan: a local is free again after the last position of its value
    int32_t *slot = (int32_t *)malloc(nins * 4);  // value -> slot number within its type
    int32_t *nextEnd = (int32_t *)malloc(nins * 4);  // bucket chains by end position
    int32_t *head = (int32_t *)malloc(nins * 4);
    int32_t *freeI = (int32_t *)malloc(nins * 4);
    int32_t *freeD = (int32_t *)malloc(nins * 4);
    uint32_t nfI = 0, nfD = 0;
    for (uint32_t k = 0; k < nins; k++) {
      slot[k] = -1;
      head[k] = -1;
    }
    // values the prologue sets (allocp) keep their local for the whole function
    for (uint32_t k = 0; k < nins; k++) {
      if (ins[k]->isop(LIR_allocp) && needsLocal(k)) {
        slot[k] = (int32_t)nI32++;
      }
    }
    for (uint32_t k = 0; k < nins; k++) {
      if (k > 0) {
        for (int32_t v = head[k - 1]; v >= 0; v = nextEnd[v]) {
          if (ins[v]->isD()) {
            freeD[nfD++] = slot[v];
          } else {
            freeI[nfI++] = slot[v];
          }
        }
      }
      LIns *i = ins[k];
      if (i->isop(LIR_allocp) || !needsLocal(k)) {
        if (!i->isV() && !i->isImmAny() && !i->isI() && !i->isD()) {
          fail("64-bit or float LIR value");
        }
        continue;
      }
      if (i->isI()) {
        slot[k] = nfI ? freeI[--nfI] : (int32_t)nI32++;
      } else if (i->isD()) {
        slot[k] = nfD ? freeD[--nfD] : (int32_t)nF64++;
      } else {
        if (!i->isV()) {
          fail("64-bit or float LIR value");
        }
        continue;
      }
      int32_t e = last[k];
      nextEnd[k] = head[e];
      head[e] = (int32_t)k;
    }
    firstI32 = L_FIXED_END;
    firstF64 = firstI32 + nI32;
    for (uint32_t k = 0; k < nins; k++) {
      if (slot[k] >= 0) {
        loc[k] = (int32_t)((ins[k]->isD() ? firstF64 : firstI32) + (uint32_t)slot[k]);
      }
    }
    free(slot);
    free(nextEnd);
    free(head);
    free(freeI);
    free(freeD);
    free(last);
    // V8 refuses functions with more than 50,000 locals: such a method stays with the interpreter
    if (firstF64 + nF64 > 49000) {
      fail("too many locals");
    }
  }

  void body() {
    // prologue
    code.b(0x23);
    code.u(0);
    code.b(0x22);
    code.u(L_OLDSP);
    // The stack check (#1023) measures the shadow stack, of which a movie may take 512 KB, while the
    // browser's own stack (984 KB in Chromium) holds the locals and runs out first: a frame takes at least
    // half of what the function, and the helper it calls the next one through, may take of that. No less than
    // that either, or recursion ends long before Flash Player's does.
    uint32_t native = (4 * nI32 + 8 * nF64 + 240) / 2;
    i32c((int32_t)(frameSize > native ? frameSize : native));
    code.b(0x6b);
    i32c(-16);
    code.b(0x71);
    code.b(0x22);
    code.u(L_FRAME);
    code.b(0x24);
    code.u(0);
    for (uint32_t k = 0; k < nins; k++) {
      if (allocOff[k] >= 0 && uses[k]) {
        lget(L_FRAME);
        i32c(allocOff[k]);
        code.b(0x6a);
        lset(loc[k]);
      }
    }
    // loop $dispatch
    code.b(0x03);
    code.b(VOIDT);
    // try
    if (setjmpPos >= 0) {
      code.b(0x06);
      code.b(VOIDT);
    }
    for (int b = 0; b < nblocks; b++) {
      code.b(0x02);
      code.b(VOIDT);
    }
    lget(L_BB);
    code.b(0x0e);
    code.u(nblocks);
    for (int b = 0; b < nblocks; b++) {
      code.u(b);
    }
    code.u(0);
    int cur = -1;
    for (uint32_t k = 0; k < nins && ok; k++) {
      if (blockOf[k] >= 0) {
        code.b(0x0b);
        cur = blockOf[k];
      }
      emitIns(ins[k], cur);
    }
    if (setjmpPos >= 0) {
      // catch $longjmp (WasmLongjmpArgs*): ours if args->env == our jmpbuf
      code.b(0x07);
      code.u(0);
      code.b(0x22);
      code.u(L_TMP);
      code.b(0x28);
      memarg(0, 2);
      lget(L_SJENV);
      code.b(0x46);
      code.b(0x04);
      code.b(VOIDT);
      lget(L_TMP);
      code.b(0x28);
      memarg(4, 2);
      lset(L_SJRES);
      lget(L_FRAME);
      code.b(0x24);
      code.u(0);
      i32c(resumeBlock);
      lset(L_BB);
      code.b(0x0c);
      code.u(2);
      code.b(0x0b);
      // rethrow
      code.b(0x09);
      code.u(0);
      code.b(0x0b);  // end try
    }
    code.b(0x0b);  // end loop
    code.b(0x00);  // unreachable (every path returned)
    code.b(0x0b);  // end function
    // V8's limit is 7,654,321 bytes per function body
    if (code.n > 7600000) {
      fail("function too large");
    }
  }

  void module(Buf &m) {
    static const uint8_t hdr[] = {0, 'a', 's', 'm', 1, 0, 0, 0};
    m.bytes(hdr, 8);
    Buf t;  // types: T_*, then the call signatures
    t.u(T_SIGS + nsigs);
    t.b(0x60);
    t.u(3);
    t.b(I32);
    t.b(I32);
    t.b(I32);
    t.u(1);
    t.b(I32);
    t.b(0x60);
    t.u(3);
    t.b(I32);
    t.b(I32);
    t.b(I32);
    t.u(1);
    t.b(F64);
    t.b(0x60);
    t.u(1);
    t.b(I32);
    t.u(0);
    for (int k = 0; k < nsigs; k++) {
      const Sig &s = allSigs[k];
      t.b(0x60);
      t.u(s.nargs);
      for (int a = 0; a < s.nargs; a++) {
        t.b(s.args[a]);
      }
      if (s.ret == VOIDT) {
        t.u(0);
      } else {
        t.u(1);
        t.b(s.ret);
      }
    }
    m.sect(1, t);
    Buf im;  // the same in every module
    im.u(4);
    // memory, min 1 page
    im.str("e");
    im.str("m");
    im.b(0x02);
    im.b(0x00);
    im.u(1);
    // funcref table
    im.str("e");
    im.str("t");
    im.b(0x01);
    im.b(0x70);
    im.b(0x00);
    im.u(0);
    // mutable global
    im.str("e");
    im.str("sp");
    im.b(0x03);
    im.b(I32);
    im.b(0x01);
    // tag
    im.str("e");
    im.str("lj");
    im.b(0x04);
    im.b(0x00);
    im.u(T_TAG);
    m.sect(2, im);
    Buf f;
    f.u(1);
    f.u(fnRet == F64 ? T_FN_F64 : T_FN_I32);
    m.sect(3, f);
    Buf ex;
    ex.u(1);
    ex.str("f");
    ex.b(0x00);
    ex.u(0);
    m.sect(7, ex);
    Buf c, fb;
    // locals: fixed i32 x (L_TMP64 - 3), i64 x1, then value locals
    fb.u(4);
    fb.u(L_TMP64 - 3);
    fb.b(I32);
    fb.u(1);
    fb.b(I64);
    fb.u(nI32);
    fb.b(I32);
    fb.u(nF64);
    fb.b(F64);
    fb.bytes(code.p, code.n);
    c.u(1);
    c.u(fb.n);
    c.bytes(fb.p, fb.n);
    m.sect(10, c);
  }
};

}  // namespace

namespace avmplus {
GprMethodProc reflashed_jit_assemble(Fragment *frag, MethodInfo *info, Allocator &alloc) {
  Gen g(alloc);
  bool ok = g.run(frag);
  // a method that only ever throws has no return to tell its type; its callers go by its signature
  if (!g.returns && info->getMethodSignature()->returnTraitsBT() == BUILTIN_number) {
    g.fnRet = F64;
  }
  if (ok) {
    g.body();
    ok = g.ok;
  }
  GprMethodProc result = NULL;
  if (ok) {
    Buf m;
    g.module(m);
    reflashed_jit_wstats[0] += m.n;
    int fi = host_jit_compile(m.p, (int)m.n);
    if (fi > 0) {
      result = (GprMethodProc)(uintptr_t)fi;
    } else {
      reflashed_jit_wstats[3]++;
    }
  } else {
    reflashed_jit_wstats[3]++;
    if (reflashed_jit_trace & 3) {
      printf("jit: back end declined %p: %s\n", (void *)info, g.why ? g.why : "?");
    }
  }
  free(g.ins);
  free(g.loc);
  free(g.uses);
  free(g.blockOf);
  free(g.allocOff);
  free(g.spillOff);
  return result;
}
}  // namespace avmplus
