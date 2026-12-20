// NanoJIT x86 -> wasm bridge (Session 21). Translates one NanoJIT-generated x86 function (cdecl Atom f(env,argc,argv)) to a wasm
// function `void f(void)` with the same convention as lifted code: esp (global in linear memory) points at the return address, registers live in
// the C globals (eax..edi, xmm[]), `ret` pops the return address. Inside a function the 8 GPRs live in wasm locals; they are spilled to the
// globals at every call/return. Control flow: forward jumps are direct `br`s to nested block ends, backward jumps go through a pc `loop`+`br_table`.
// Flags: only cmp/test/add/sub/and/or/xor/neg/ucomisd are tracked, at translation time (fused with the next jcc/setcc/cmovcc, never live across
// blocks in NanoJIT output). Anything not handled throws Unsup and the caller falls back to the old (trap/fake-return) behaviour.
// Usage: new NJit(player).install() (browser); NJit.translate(mem, entry, lo, hi, cfg) is pure and testable from node.
(function (root) {
  'use strict';
  let lastA = 0; class Unsup extends Error { constructor(why, a) { super(why); this.why = why; this.a = a || lastA; } }
  const s8 = (m, p) => (m[p] << 24) >> 24, s32 = (m, p) => m[p] | (m[p + 1] << 8) | (m[p + 2] << 16) | (m[p + 3] << 24), u16 = (m, p) => m[p] | (m[p + 1] << 8);
  const ALU = ['add', 'or', 'adc', 'sbb', 'and', 'sub', 'xor', 'cmp'], SHF = ['rol', 'ror', 'rcl', 'rcr', 'shl', 'shr', 'shl', 'sar'];
  const R = (n) => ({ t: 'r', n }), X = (n) => ({ t: 'x', n }), I = (v) => ({ t: 'i', v });

  // ---------------------------------------------------------------- decoder
  // returns {a,len,mn,...}; null = undecodable bytes; {unsup:'name'} = valid instruction we do not handle
  function decode(m, a) {
    let p = a, osz = 0, rep = 0, seg = 0;
    for (;;) { const b = m[p]; if (b === 0x66) { osz = 1; p++; } else if (b === 0xf2 || b === 0xf3) { rep = b; p++; } else if (b === 0x64 || b === 0x65) { seg = b; p++; } else if (b === 0x2e || b === 0x3e || b === 0x26 || b === 0x36) p++; else break; }
    const vsz = osz ? 16 : 32;
    const imm8 = () => s8(m, p++), imm32 = () => { const v = s32(m, p); p += 4; return v; }, immv = () => osz ? (u16(m, (p += 2) - 2) << 16) >> 16 : imm32();
    function modrm(xr) { // returns {reg, rm}; rm = reg operand (xr: xmm) or mem
      const mb = m[p++], mod = mb >> 6, reg = (mb >> 3) & 7, rm = mb & 7;
      if (mod === 3) return { reg, rm: xr ? X(rm) : R(rm) };
      let base = rm, idx = -1, sc = 0, disp = 0;
      if (rm === 4) { const sib = m[p++]; sc = sib >> 6; idx = (sib >> 3) & 7; if (idx === 4) idx = -1; base = sib & 7; if (base === 5 && mod === 0) { base = -1; disp = imm32(); } }
      else if (rm === 5 && mod === 0) { base = -1; disp = imm32(); }
      if (mod === 1) disp = imm8(); else if (mod === 2) disp = imm32();
      if (seg) throw new Unsup('segment', a);
      return { reg, rm: { t: 'm', base, idx, sc, disp } };
    }
    const done = (o) => { o.a = a; o.len = p - a; return o; };
    const U = (n) => ({ unsup: n, a, len: 1 });
    if (m[a] === 0 && m[a + 1] === 0) return null;   // zero padding / data after a noreturn call
    let op = m[p++];
    if (op === 0x0f) {
      op = m[p++];
      const pf = rep === 0xf2 ? 'sd' : rep === 0xf3 ? 'ss' : osz ? 'pd' : 'ps';
      if (op >= 0x80 && op <= 0x8f) { const d = imm32(); return done({ mn: 'jcc', cc: op & 15, t: (p + d) | 0 }); }
      if (op >= 0x90 && op <= 0x9f) { const q = modrm(); return done({ mn: 'setcc', cc: op & 15, d: q.rm }); }
      if (op >= 0x40 && op <= 0x4f) { const q = modrm(); return done({ mn: 'cmov', cc: op & 15, sz: vsz, d: R(q.reg), s: q.rm }); }
      switch (op) {
        case 0x1f: modrm(); return done({ mn: 'nop' });
        case 0xaf: { const q = modrm(); return done({ mn: 'imul', sz: vsz, d: R(q.reg), s: q.rm }); }
        case 0xb6: case 0xb7: case 0xbe: case 0xbf: { const q = modrm(); return done({ mn: op < 0xb8 ? 'movzx' : 'movsx', ssz: (op & 1) ? 16 : 8, sz: vsz, d: R(q.reg), s: q.rm }); }
        case 0x10: case 0x11: { const q = modrm(1); const mn = pf === 'sd' ? 'movsd' : pf === 'ss' ? 'movss' : 'movaps'; return done(op === 0x10 ? { mn, d: X(q.reg), s: q.rm } : { mn, d: q.rm, s: X(q.reg) }); }
        case 0x28: case 0x29: { const q = modrm(1); return done(op === 0x28 ? { mn: 'movaps', d: X(q.reg), s: q.rm } : { mn: 'movaps', d: q.rm, s: X(q.reg) }); }
        case 0x6f: case 0x7f: { if (!(osz || rep === 0xf3)) return U('0f:' + op.toString(16)); const q = modrm(1); return done(op === 0x6f ? { mn: 'movaps', d: X(q.reg), s: q.rm } : { mn: 'movaps', d: q.rm, s: X(q.reg) }); }
        case 0x2a: { if (pf !== 'sd' && pf !== 'ss') return U('0f:2a'); const q = modrm(); return done({ mn: 'cvtsi2' + pf, d: X(q.reg), s: q.rm }); }
        case 0x2c: case 0x2d: { if (pf !== 'sd' && pf !== 'ss') return U('0f:' + op.toString(16)); const q = modrm(1); return done({ mn: (op === 0x2c ? 'cvtt' : 'cvt') + pf + '2si', d: R(q.reg), s: q.rm }); }
        case 0x2e: case 0x2f: { if (rep) return U('0f:2e'); const q = modrm(1); return done({ mn: 'ucomi', dbl: osz, d: X(q.reg), s: q.rm }); }
        case 0x51: case 0x58: case 0x59: case 0x5c: case 0x5d: case 0x5e: case 0x5f: {
          if (pf !== 'sd' && pf !== 'ss') return U('0f:' + op.toString(16) + pf);
          const q = modrm(1); return done({ mn: { 0x51: 'sqrt', 0x58: 'add', 0x59: 'mul', 0x5c: 'sub', 0x5d: 'min', 0x5e: 'div', 0x5f: 'max' }[op] + pf, d: X(q.reg), s: q.rm }); }
        case 0x54: case 0x55: case 0x56: case 0x57: { const q = modrm(1); return done({ mn: { 0x54: 'andp', 0x55: 'andnp', 0x56: 'orp', 0x57: 'xorp' }[op], d: X(q.reg), s: q.rm }); }
        case 0x5a: { if (pf !== 'sd' && pf !== 'ss') return U('0f:5a' + pf); const q = modrm(1); return done({ mn: pf === 'sd' ? 'cvtsd2ss' : 'cvtss2sd', d: X(q.reg), s: q.rm }); }
        case 0x6e: { if (!osz) return U('0f:6e'); const q = modrm(); return done({ mn: 'movd', d: X(q.reg), s: q.rm }); }
        case 0x7e: { const q = modrm(1); if (rep === 0xf3) return done({ mn: 'movq', d: X(q.reg), s: q.rm }); if (!osz) return U('0f:7e'); if (q.rm.t === 'x') q.rm = R(q.rm.n); return done({ mn: 'movd', d: q.rm, s: X(q.reg) }); }
        case 0xd6: { if (!osz) return U('0f:d6'); const q = modrm(1); return done({ mn: 'movq', d: q.rm, s: X(q.reg) }); }
      }
      return U('0f:' + op.toString(16) + (osz ? ':66' : '') + (rep ? ':' + rep.toString(16) : ''));
    }
    if (op < 0x40 && (op & 7) < 6) {
      const k = ALU[op >> 3], f = op & 7;
      if (f < 4) { const q = modrm(); const sz = (f & 1) ? vsz : 8, r = R(q.reg); return done({ mn: k, sz, d: f < 2 ? q.rm : r, s: f < 2 ? r : q.rm }); }
      if (f === 4) return done({ mn: k, sz: 8, d: R(0), s: I(imm8()) });
      return done({ mn: k, sz: vsz, d: R(0), s: I(immv()) });
    }
    if (op >= 0x40 && op <= 0x4f) return done({ mn: op < 0x48 ? 'inc' : 'dec', sz: vsz, d: R(op & 7) });
    if (op >= 0x50 && op <= 0x57) return done({ mn: 'push', s: R(op & 7) });
    if (op >= 0x58 && op <= 0x5f) return done({ mn: 'pop', d: R(op & 7) });
    if (op >= 0x70 && op <= 0x7f) { const d = imm8(); return done({ mn: 'jcc', cc: op & 15, t: (p + d) | 0 }); }
    if (op >= 0xb0 && op <= 0xb7) return done({ mn: 'mov', sz: 8, d: R(op & 7), s: I(imm8() & 255) });
    if (op >= 0xb8 && op <= 0xbf) return done({ mn: 'mov', sz: vsz, d: R(op & 7), s: I(immv()) });
    if (op >= 0x91 && op <= 0x97) return done({ mn: 'xchg', sz: vsz, d: R(0), s: R(op & 7) });
    if (op >= 0xd8 && op <= 0xdf) {   // x87 subset (double model): see NOTES Session 21
      const mb = m[p], X87 = (o) => done(Object.assign({ mn: 'x87' }, o)), OPS = ['add', 'mul', 'com', 'comp', 'sub', 'subr', 'div', 'divr'];
      if ((mb >> 6) !== 3) {
        const q = modrm(), r = q.reg;
        if (op === 0xd8 || op === 0xdc) { if (r === 2 || r === 3) return X87({ k: 'fcom', pop: r === 3, src: 'mem', dbl: op === 0xdc, d: q.rm }); const o = OPS[r]; return X87({ k: 'bin', op: o.replace('r', ''), rev: o.length > 3 || o === 'subr' || o === 'divr', dst: 0, src: 'mem', dbl: op === 0xdc, d: q.rm }); }
        const f = (op === 0xdd ? { 0: 'fld64', 2: 'fst64', 3: 'fstp64' } : op === 0xd9 ? { 0: 'fld32', 2: 'fst32', 3: 'fstp32' } : op === 0xdb ? { 0: 'fild32', 2: 'fist32', 3: 'fistp32' } : op === 0xdf ? { 5: 'fild64' } : {})[r];
        if (f) return X87({ k: f, d: q.rm }); return U('x87:' + op.toString(16) + '/' + r);
      }
      p++; const i = mb & 7, r = (mb >> 3) & 7;
      if (op === 0xd9) { if (r === 0) return X87({ k: 'fldst', i }); if (r === 1) return X87({ k: 'fxch', i }); if (mb === 0xe0) return X87({ k: 'fchs' }); if (mb === 0xe1) return X87({ k: 'fabs' }); if (mb === 0xe8) return X87({ k: 'fld1' }); if (mb === 0xee) return X87({ k: 'fldz' }); if (mb === 0xfa) return X87({ k: 'fsqrt' }); }
      if (op === 0xd8 && (r === 2 || r === 3)) return X87({ k: 'fcom', pop: r === 3, src: i });
      if (op === 0xdf && mb === 0xe0) return X87({ k: 'fnstsw' });
      if (op === 0xd8 && r !== 2 && r !== 3) { const o = OPS[r]; return X87({ k: 'bin', op: o.replace('r', ''), rev: o.length > 3 || o === 'subr' || o === 'divr', dst: 0, src: i }); }
      if ((op === 0xdc || op === 0xde) && r !== 2 && r !== 3) { const o = [OPS[0], OPS[1], '', '', 'subr', 'sub', 'divr', 'div'][r]; if (o) return X87({ k: 'bin', op: o.replace('r', ''), rev: o === 'subr' || o === 'divr', dst: i, src: 0, pop: op === 0xde }); }
      if (op === 0xdd && (r === 2 || r === 3)) return X87({ k: 'fstst', i, pop: r === 3 });
      if ((op === 0xdb && (r === 5 || r === 6)) || (op === 0xdf && (r === 5 || r === 6))) return X87({ k: 'fcomi', i, pop: op === 0xdf });
      if (op === 0xde && mb === 0xd9) return X87({ k: 'fcom', pop: 2, src: 1 });   // fcompp
      return U('x87:' + op.toString(16) + ':' + mb.toString(16));
    }
    switch (op) {
      case 0x68: return done({ mn: 'push', s: I(imm32()) });
      case 0x6a: return done({ mn: 'push', s: I(imm8()) });
      case 0x69: { const q = modrm(); return done({ mn: 'imul3', sz: vsz, d: R(q.reg), s: q.rm, imm: immv() }); }
      case 0x6b: { const q = modrm(); return done({ mn: 'imul3', sz: vsz, d: R(q.reg), s: q.rm, imm: imm8() }); }
      case 0x80: case 0x81: case 0x83: { const q = modrm(); const sz = op === 0x80 ? 8 : vsz; const v = op === 0x81 ? immv() : imm8(); return done({ mn: ALU[q.reg], sz, d: q.rm, s: I(sz === 8 ? v & 255 : v) }); }
      case 0x84: case 0x85: { const q = modrm(); return done({ mn: 'test', sz: op === 0x84 ? 8 : vsz, d: q.rm, s: R(q.reg) }); }
      case 0x86: case 0x87: { const q = modrm(); return done({ mn: 'xchg', sz: op === 0x86 ? 8 : vsz, d: q.rm, s: R(q.reg) }); }
      case 0x88: case 0x89: { const q = modrm(); return done({ mn: 'mov', sz: op === 0x88 ? 8 : vsz, d: q.rm, s: R(q.reg) }); }
      case 0x8a: case 0x8b: { const q = modrm(); return done({ mn: 'mov', sz: op === 0x8a ? 8 : vsz, d: R(q.reg), s: q.rm }); }
      case 0x8d: { const q = modrm(); if (q.rm.t !== 'm') return U('lea-reg'); return done({ mn: 'lea', d: R(q.reg), s: q.rm }); }
      case 0x8f: { const q = modrm(); if (q.reg) return U('8f'); return done({ mn: 'pop', d: q.rm }); }
      case 0x90: return done({ mn: 'nop' });
      case 0x98: return osz ? done({ mn: 'cbw' }) : done({ mn: 'cwde' });
      case 0x99: return osz ? done({ mn: 'cwd' }) : done({ mn: 'cdq' });
      case 0x60: return osz ? U('pushaw') : done({ mn: 'pushad' });   // Session 30: seen in Run 3 (exception-handling thunks)
      case 0x61: return osz ? U('popaw') : done({ mn: 'popad' });
      case 0xa8: return done({ mn: 'test', sz: 8, d: R(0), s: I(imm8() & 255) });
      case 0xa9: return done({ mn: 'test', sz: vsz, d: R(0), s: I(immv()) });
      case 0xc0: case 0xc1: case 0xd0: case 0xd1: case 0xd2: case 0xd3: { const q = modrm(); const sz = (op & 1) ? vsz : 8; const c = op < 0xd0 ? I(imm8() & 255) : op < 0xd2 ? I(1) : R(1); return done({ mn: SHF[q.reg], sz, d: q.rm, s: c }); }
      case 0xc2: { const n = u16(m, p); p += 2; return done({ mn: 'ret', n }); }
      case 0xc3: return done({ mn: 'ret', n: 0 });
      case 0xc6: case 0xc7: { const q = modrm(); if (q.reg) return U('c6/7'); const sz = op === 0xc6 ? 8 : vsz; const v = sz === 8 ? imm8() & 255 : immv(); return done({ mn: 'mov', sz, d: q.rm, s: I(v) }); }
      case 0xc9: return done({ mn: 'leave' });
      case 0xe8: { const d = imm32(); return done({ mn: 'call', t: (p + d) | 0 }); }
      case 0xe9: { const d = imm32(); return done({ mn: 'jmp', t: (p + d) | 0 }); }
      case 0xeb: { const d = imm8(); return done({ mn: 'jmp', t: (p + d) | 0 }); }
      case 0xf6: case 0xf7: { const q = modrm(); const sz = op === 0xf6 ? 8 : vsz;
        if (q.reg < 2) { const v = sz === 8 ? imm8() & 255 : immv(); return done({ mn: 'test', sz, d: q.rm, s: I(v) }); }
        return done({ mn: ['', '', 'not', 'neg', 'mul', 'imul1', 'div', 'idiv'][q.reg], sz, d: q.rm }); }
      case 0xfe: case 0xff: { const q = modrm(); const sz = op === 0xfe ? 8 : vsz;
        if (q.reg < 2) return done({ mn: q.reg ? 'dec' : 'inc', sz, d: q.rm });
        if (op === 0xff && q.reg === 2) return done({ mn: 'call', s: q.rm });
        if (op === 0xff && q.reg === 4) return done({ mn: 'jmp', s: q.rm });
        if (op === 0xff && q.reg === 6) return done({ mn: 'push', s: q.rm });
        if (op === 0xff && q.reg === 7) return done({ mn: 'bad' }); // #UD: undefined opcode (data after a noreturn call)
        return U('ff/' + q.reg); }
    }
    return (op === 0xcc || op === 0xf4 || op === 0x00 || op === 0xff) ? null : U('op:' + op.toString(16));
  }

  // ---------------------------------------------------------------- wasm emitter
  const uleb = (a, v) => { v >>>= 0; do { let b = v & 127; v >>>= 7; if (v) b |= 128; a.push(b); } while (v); };
  const sleb = (a, v) => { v = typeof v === 'bigint' ? v : BigInt(v); for (;;) { const b = Number(v & 127n); v >>= 7n; if ((v === 0n && !(b & 64)) || (v === -1n && (b & 64))) { a.push(b); return; } a.push(b | 128); } };
  const O = { block: 2, loop: 3, if: 4, else: 5, end: 11, br: 12, br_if: 13, br_table: 14, ret: 15, call: 16, unreachable: 0, drop: 26, select: 27, get: 32, set: 33, tee: 34,
    ld32: 40, ld64: 41, ldf32: 42, ldf64: 43, ld8s: 44, ld8u: 45, ld16s: 46, ld16u: 47, st32: 54, st64: 55, stf32: 56, stf64: 57, st8: 58, st16: 59,
    eqz: 69, eq: 70, ne: 71, lt_s: 72, lt_u: 73, gt_s: 74, gt_u: 75, le_s: 76, le_u: 77, ge_s: 78, ge_u: 79, feq: 97, fne: 98, flt: 99, fgt: 100, fle: 101, fge: 102,
    add: 106, sub: 107, mul: 108, div_s: 109, div_u: 110, rem_s: 111, rem_u: 112, and: 113, or: 114, xor: 115, shl: 116, shr_s: 117, shr_u: 118, rotl: 119, rotr: 120,
    i64add: 124, i64sub: 125, i64mul: 126, i64div_s: 127, i64div_u: 128, i64rem_s: 129, i64rem_u: 130, i64and: 131, i64or: 132, i64xor: 133, i64shl: 134, i64shr_s: 135, i64shr_u: 136,
    fabs: 153, fneg: 154, fsqrt: 159, fadd: 160, fsub: 161, fmul: 162, fdiv: 163, fmin: 164, fmax: 165,
    wrap: 167, ext_s: 172, ext_u: 173, cvt_s: 183, demote: 182, promote: 187, ext8: 192, ext16: 193,
    f32add: 146, f32sub: 147, f32mul: 148, f32div: 149, f32min: 150, f32max: 151, f32sqrt: 145 };
  const LR = { eax: 0, ecx: 1, edx: 2, ebx: 3, esp: 4, ebp: 5, esi: 6, edi: 7 };
  const PC = 8, FA = 9, FB = 10, FR = 11, TA = 12, TB = 13, TC = 14, TD = 15, TE = 16, DA = 17, DB = 18, DC = 19, L1 = 20, L2 = 21, FC = 22; // FC: carry preserved across inc/dec
  const STEPPABLE = new Set(['mov', 'lea', 'movzx', 'movsx', 'xchg', 'cwde', 'cdq', 'cbw', 'cwd', 'push', 'pop', 'leave', 'pushad', 'popad', 'add', 'or', 'adc', 'sbb', 'and', 'sub', 'xor', 'cmp', 'test', 'inc', 'dec', 'neg', 'not', 'shl', 'shr', 'sar', 'rol', 'ror', 'rcl', 'rcr', 'imul', 'imul3', 'imul1', 'mul', 'div', 'idiv', 'setcc', 'cmov', 'nop']);
  const GPR = ['eax', 'ecx', 'edx', 'ebx', 'esp', 'ebp', 'esi', 'edi'];

  class Emit {
    constructor() { this.a = []; }
    b(...x) { for (const v of x) this.a.push(v); return this; }
    c(v) { this.a.push(0x41); sleb(this.a, v | 0); return this; }
    c64(v) { this.a.push(0x42); sleb(this.a, BigInt(v)); return this; }
    f64c(v) { this.a.push(0x44); const t = new Uint8Array(new Float64Array([v]).buffer); for (const x of t) this.a.push(x); return this; }
    get(i) { this.a.push(32); uleb(this.a, i); return this; }
    set(i) { this.a.push(33); uleb(this.a, i); return this; }
    tee(i) { this.a.push(34); uleb(this.a, i); return this; }
    mem(op, off) { this.a.push(op, 0); uleb(this.a, off || 0); return this; }
    br(d) { this.a.push(12); uleb(this.a, d); return this; }
    br_if(d) { this.a.push(13); uleb(this.a, d); return this; }
    call(f) { this.a.push(16); uleb(this.a, f); return this; }
  }

  function translate(mem, entry, lo, hi, cfg) {
    entry |= 0;
    const inr = typeof lo === 'function' ? lo : (a) => a >= lo && a < hi; // NanoJIT continues long functions in other chunks: any exec region counts
    // 1. discover instructions
    const ins = new Map(), work = [entry], targets = new Set([entry]);
    let ninsn = 0;
    while (work.length) {
      let a = work.pop();
      for (;;) {
        if (ins.has(a)) break;
        if (!inr(a)) throw new Unsup('outside-region', a);
        let i = decode(mem, a);
        if (i === null) { if (a === entry) throw new Unsup('bad-entry', a); i = { mn: 'bad', a, len: 1 }; }
        if (i.unsup && /^op:/.test(i.unsup)) { if (a === entry) throw new Unsup(i.unsup, a); i = { mn: 'bad', a, len: 1 }; }
        if (i.unsup) throw new Unsup(i.unsup, a);
        if (++ninsn > 100000) throw new Unsup('too-big', a);
        ins.set(a, i);
        if (i.mn === 'jcc') { if (!inr(i.t)) throw new Unsup('jcc-outside', a); targets.add(i.t); work.push(i.t); }
        else if (i.mn === 'jmp' && i.t !== undefined) { if (inr(i.t)) { targets.add(i.t); work.push(i.t); } else i.tail = true; }
        if (i.mn === 'ret' || i.mn === 'jmp' || i.mn === 'bad') break;
        a += i.len;
      }
    }
    const order = [...ins.keys()].sort((x, y) => x - y), flo = order[0], fhi = order[order.length - 1] + ins.get(order[order.length - 1]).len;
    const segs = []; for (const a of order) { const e2 = a + ins.get(a).len, l = segs[segs.length - 1]; if (l && a <= l[1] + 64) l[1] = Math.max(l[1], e2); else segs.push([a, e2]); }
    // flag liveness: a flag setter materializes its state only if a consumer follows before the next setter / call / jump
    const isSetter = (i) => (i.mn === 'x87' && i.k === 'fcomi') || ['adc', 'sbb', 'inc', 'dec', 'add', 'sub', 'and', 'or', 'xor', 'cmp', 'test', 'neg', 'ucomi', 'x87fcomi', 'shl', 'shr', 'sar', 'rol', 'ror', 'imul', 'imul1', 'mul', 'imul3'].includes(i.mn);
    const oix = new Map(order.map((a, x) => [a, x]));
    const isCons = (i) => (i.fl && (i.mn === 'inc' || i.mn === 'dec')) || i.mn === 'adc' || i.mn === 'sbb' || i.mn === 'jcc' || i.mn === 'setcc' || i.mn === 'cmov';
    for (let pass2 = 0; pass2 < 3; pass2++) // inc/dec keep CF, so a live inc/dec keeps the previous setter live (iterate for chains)
    for (let k = 0; k < order.length; k++) { const i = ins.get(order[k]); if (!isSetter(i)) continue; i.fl = false;
      let hops = 0, p = i; for (let j = k + 1; j < order.length; j++) { const n = ins.get(order[j]); if (n.a !== p.a + p.len && !(p.mn === 'jmp' && p.t === n.a)) break; p = n; if (isCons(n)) { i.fl = true; break; } if (n.mn === 'jmp' && n.t !== undefined && oix.has(n.t) && hops++ < 8) { j = oix.get(n.t) - 1; continue; } if (isSetter(n) || ['call', 'ret', 'jmp', 'bad'].includes(n.mn)) break; } }
    // 2. blocks
    const leaders = new Set(targets); for (const a of order) { const i = ins.get(a); if (i.mn === 'jcc' || i.mn === 'jmp' || i.mn === 'ret') leaders.add(a + i.len); }
    const sjPts = []; if (cfg.sj) for (const a of order) { const i = ins.get(a); if (i.mn === 'call' && i.t !== undefined && cfg.sj.has(i.t >>> 0)) { i.sjc = true; sjPts.push(a + i.len); leaders.add(a + i.len); targets.add(a + i.len); } }
    const blocks = []; for (const a of order) { const prev = blocks.length ? blocks[blocks.length - 1] : null; const last = prev && prev.ins[prev.ins.length - 1];
      if (!prev || leaders.has(a) || last.a + last.len !== a) blocks.push({ a, ins: [] }); blocks[blocks.length - 1].ins.push(ins.get(a)); }
    const bidx = new Map(blocks.map((b, i) => [b.a, i])), N = blocks.length;
    // Session 58: poor man's OSR. V8 has no on-stack replacement for wasm, so a translation that is entered once and loops for long (an AS3 method that runs
    // a whole benchmark or level-generation loop) stays in Liftoff code for that whole call (jitbench: Liftoff was ~15 % of all samples, never tiered).
    // Every 2^14 / 2^18 / 2^22 back edges the function spills its registers and calls ITSELF with a resume word (target block + 1, generation << 16) in
    // cfg.res (the last jit_sites[] pair); the new call runs whatever code V8 has tiered up meanwhile and continues at the loop header; the old frame returns
    // as soon as the inner call does (at most 3 extra frames). Only at back edges whose target block reads no incoming flags; off for setjmp users, robust
    // mode, shared memory (one resume word) and &nores.
    const CNT = 23, GEN = 24;
    let hasBack = false; for (let kk = 0; kk < N; kk++) { const l = blocks[kk].ins[blocks[kk].ins.length - 1]; if ((l.mn === 'jcc' || (l.mn === 'jmp' && l.t !== undefined && !l.tail)) && bidx.get(l.t) <= kk) hasBack = true; }
    const resOK = !!(cfg.res && !cfg.robust && !cfg.shared && !sjPts.length && N < 65535 && hasBack);
    const selfCalls = [];
    const needFl = (j) => { for (const i of blocks[j].ins) { if (isCons(i) || i.mn === 'inc' || i.mn === 'dec') return true; if (isSetter(i) || i.mn === 'call') return false; } return true; };
    // 3. code
    let e = new Emit(); const R4 = LR.esp;
    let st = null, k = 0, pass = 0, entrySt = new Map(), edgeSt = new Map(), soft = false;
    const sameSt = (a, b) => a && b && a.k === b.k && a.sz === b.sz && a.cf === b.cf;
    const edge = (j) => { if (!edgeSt.has(j)) edgeSt.set(j, st); else if (!sameSt(edgeSt.get(j), st)) edgeSt.set(j, null); };
    const reg = (n) => cfg.reg[n];
    const direct = (i) => { if (i.t === undefined || !cfg.lookup) return 0; const v = cfg.lookup(i.t >>> 0); if (v) usesTbl = true; return v; }; // Session 25: static call to a lifted function -> call_indirect with the table index known now (skips jit_call + 2 cache probes)
    let usesTbl = false, usesLk = false;
    // Session 57: per-call-site inline cache for calls that are not resolved at translation time (indirect calls, calls into JIT code). Each site owns two words
    // in runtime.c's jit_sites[] (key = last target, value = its table index, 0 = use jit_call); a miss asks jit_lookup(t) (jc cache, else ci_lookup) once per
    // target change. jc_flush() zeroes jit_sites[], so indexes of invalidated translations are never reused. Off in the threads build (shared memory) and with &nosite.
    const LK = cfg.robust ? 3 : 1;
    const callT = (a) => { // target in TE, registers spilled: call it like jit_call(TE) would; a = the call's x86 address (one site each)
      const S = cfg.site ? cfg.site(a) : 0;
      if (!S) { e.get(TE).call(0); return; }
      usesTbl = true; usesLk = true;
      e.c(S).mem(O.ld32).get(TE).b(O.ne).b(O.if, 0x40).c(S + 4).get(TE).call(LK).mem(O.st32).c(S).get(TE).mem(O.st32).b(O.end);
      e.c(S + 4).mem(O.ld32).tee(TC).b(O.if, 0x40).get(TC).b(0x11, 0, 0).b(O.else).get(TE).call(0).b(O.end);
    };
    const spill = () => { for (let r = 0; r < 8; r++) e.c(reg(r)).get(r).mem(O.st32); };
    const reload = () => { for (const r of [0, 1, 2, 4]) e.c(reg(r)).mem(O.ld32).set(r); };
    const addr = (m) => { let first = true; if (m.base >= 0) { e.get(m.base); first = false; } if (m.idx >= 0) { e.get(m.idx); if (m.sc) e.c(m.sc).b(O.shl); if (!first) e.b(O.add); first = false; } if (first) e.c(m.disp); else if (m.disp) e.c(m.disp).b(O.add); };
    const xaddr = (n) => cfg.xmm + 16 * n;
    const load = (o, sz) => { // zero-extended value of size sz on the stack
      if (o.t === 'i') e.c(o.v); else if (o.t === 'r') { if (sz === 32) e.get(o.n); else if (sz === 16) e.get(o.n).c(0xffff).b(O.and); else if (o.n < 4) e.get(o.n).c(255).b(O.and); else e.get(o.n - 4).c(8).b(O.shr_u).c(255).b(O.and); }
      else if (o.t === 'm') { addr(o); e.mem(sz === 32 ? O.ld32 : sz === 16 ? O.ld16u : O.ld8u); } else throw new Unsup('operand', 0); };
    const store = (o, sz, val) => { // val(): pushes i32
      if (o.t === 'r') { if (sz === 32) { val(); e.set(o.n); } else if (sz === 16) { e.get(o.n).c(0xffff0000 | 0).b(O.and); val(); e.c(0xffff).b(O.and, O.or).set(o.n); }
        else if (o.n < 4) { e.get(o.n).c(0xffffff00 | 0).b(O.and); val(); e.c(255).b(O.and, O.or).set(o.n); } else { e.get(o.n - 4).c(0xffff00ff | 0).b(O.and); val(); e.c(255).b(O.and).c(8).b(O.shl, O.or).set(o.n - 4); } }
      else if (o.t === 'm') { addr(o); val(); e.mem(sz === 32 ? O.st32 : sz === 16 ? O.st16 : O.st8); } else throw new Unsup('store-operand', 0); };
    const xload = (o, dbl) => { if (o.t === 'x') e.c(xaddr(o.n)).mem(dbl ? O.ldf64 : O.ldf32); else if (o.t === 'm') { addr(o); e.mem(dbl ? O.ldf64 : O.ldf32); } else throw new Unsup('xload', 0); };
    const xstore = (o, dbl, val) => { if (o.t === 'x') e.c(xaddr(o.n)); else if (o.t === 'm') addr(o); else throw new Unsup('xstore', 0); val(); e.mem(dbl ? O.stf64 : O.stf32); };
    const x64 = (o, off) => { if (o.t === 'x') e.c(xaddr(o.n)).mem(O.ld64, off); else if (o.t === 'm') { addr(o); e.mem(O.ld64, off); } else throw new Unsup('x64', 0); };
    const xdst = (o) => { if (o.t === 'x') e.c(xaddr(o.n)); else if (o.t === 'm') addr(o); else throw new Unsup('xdst', 0); };
    const fl = (i, kind, sz) => { // set flag state from TA,TB,TD (a, b, result; zero-extended sz)
      if (!i.fl) { st = null; return; }
      const s = sz === 32 ? 0 : 32 - sz, sh = () => { if (s) e.c(s).b(O.shl); };
      if (kind === 'logic') { e.get(TD); sh(); e.set(FR); st = { k: 'logic', sz }; return; }
      e.get(TA); sh(); e.set(FA); e.get(TB); sh(); e.set(FB); e.get(FA).get(FB).b(kind === 'sub' ? O.sub : O.add).set(FR); st = { k: kind, sz };
    };
    const cond = (cc) => {
      if (!st && cfg.robust) { const b = cc >> 1, T = () => e.get(TE), bit = (n) => { T(); if (n) e.c(n).b(O.shr_u); e.c(1).b(O.and); }; e.call(2).set(TE);   // eflags from the stepper: CF=0 PF=2 ZF=6 SF=7 OF=11
        switch (b) { case 0: bit(11); break; case 1: bit(0); break; case 2: bit(6); break; case 3: bit(0); bit(6); e.b(O.or); break; case 4: bit(7); break; case 5: bit(2); break; case 6: bit(7); bit(11); e.b(O.xor); break; default: bit(7); bit(11); e.b(O.xor); bit(6); e.b(O.or); }
        if (cc & 1) e.b(O.eqz); return; }
      if (!st) { if (soft) { soft = 2; e.c(0); return; } throw new Unsup('flags-unknown', 0); }
      const base = cc >> 1, G = (x) => e.get(x), sz8 = st.sz === 8;
      let sk = st.k; if (sk === 'inc' || sk === 'dec') { if (base === 1 || base === 3) { if (!st.cf) throw new Unsup('incdec-cf', 0); G(FC); if (base === 3) { G(FR); e.b(O.eqz, O.or); } if (cc & 1) e.b(O.eqz); return; } sk = sk === 'inc' ? 'add' : 'sub'; }
      if (sk === 'sub') switch (base) {
        case 0: G(FA); G(FB); e.b(O.xor); G(FA); G(FR); e.b(O.xor, O.and).c(31).b(O.shr_u); break;
        case 1: G(FA); G(FB); e.b(O.lt_u); break; case 2: G(FR); e.b(O.eqz); break; case 3: G(FA); G(FB); e.b(O.le_u); break;
        case 4: G(FR); e.c(31).b(O.shr_u); break; case 6: G(FA); G(FB); e.b(O.lt_s); break; case 7: G(FA); G(FB); e.b(O.le_s); break;
        case 5: G(FR); e.c(32 - (st.sz || 32)).b(O.shr_u); e.c(255).b(O.and, 0x69).c(1).b(O.and, O.eqz); break;
        default: throw new Unsup('cc-parity:' + st.k + base, 0); }
      else if (sk === 'add') switch (base) {
        case 0: G(FA); G(FR); e.b(O.xor); G(FB); G(FR); e.b(O.xor, O.and).c(31).b(O.shr_u); break;
        case 1: G(FR); G(FA); e.b(O.lt_u); break; case 2: G(FR); e.b(O.eqz); break; case 3: G(FR); G(FA); e.b(O.lt_u); G(FR); e.b(O.eqz, O.or); break;
        case 4: G(FR); e.c(31).b(O.shr_u); break;
        case 6: case 7: G(FR); e.c(31).b(O.shr_u); G(FA); G(FR); e.b(O.xor); G(FB); G(FR); e.b(O.xor, O.and).c(31).b(O.shr_u, O.xor); if (base === 7) { G(FR); e.b(O.eqz, O.or); } break;
        case 5: G(FR); e.c(32 - (st.sz || 32)).b(O.shr_u); e.c(255).b(O.and, 0x69).c(1).b(O.and, O.eqz); break;
        default: throw new Unsup('cc-parity:' + st.k + base, 0); }
      else if (st.k === 'logic') switch (base) {
        case 0: case 1: e.c(0); break; case 2: case 3: G(FR); e.b(O.eqz); break;
        case 4: case 6: G(FR); e.c(31).b(O.shr_u); break; case 7: G(FR); e.c(0).b(O.le_s); break;
        case 5: G(FR); e.c(32 - (st.sz || 32)).b(O.shr_u); e.c(255).b(O.and, 0x69).c(1).b(O.and, O.eqz); break;
        default: throw new Unsup('cc-parity:' + st.k + base, 0); }
      else if (st.k === 'fcmp') switch (base) {   // ucomisd: unordered -> ZF=PF=CF=1; SF=OF=0
        case 0: case 4: case 6: e.c(0); break;
        case 1: G(DA); G(DB); e.b(O.fge, O.eqz); break;
        case 2: case 7: G(DA); G(DB); e.b(O.flt); G(DA); G(DB); e.b(O.fgt, O.or, O.eqz); break;
        case 3: G(DA); G(DB); e.b(O.fgt, O.eqz); break;
        case 5: G(DA); G(DA); e.b(O.fne); G(DB); G(DB); e.b(O.fne, O.or); break;
        default: throw new Unsup('cc', 0); }
      else throw new Unsup('flags-kind', 0);
      if (cc & 1) e.b(O.eqz);
    };
    const resume = (j) => { if (!resOK || (entrySt.get(j) && needFl(j))) return;   // back edge to block j: count down, and every so often re-enter (see above)
      e.get(CNT).c(1).b(O.sub).tee(CNT).b(O.eqz, O.if, 0x40); spill();
      e.c(cfg.res).get(GEN).c(1).b(O.add).c(16).b(O.shl).c(j + 1).b(O.or).mem(O.st32);
      e.a.push(16); selfCalls.push(e.a.length); e.a.push(0x80, 0x80, 0x80, 0x80, 0); e.b(O.ret, O.end); };
    const jump = (t) => { const j = bidx.get(t); if (j === undefined) throw new Unsup('jump-target', t); edge(j); if (j > k) e.br(j - k - 1); else { resume(j); e.c(j).set(PC).br(N - 1 - k); } };
    const sse = (i) => {
      const mn = i.mn, D = i.d, S = i.s;
      const mv128 = () => { for (const h of [0, 8]) { if (D.t === 'x') e.c(xaddr(D.n)); else addr(D); x64(S, h); e.mem(O.st64, h); } };
      const arith = { add: [O.fadd, O.f32add], sub: [O.fsub, O.f32sub], mul: [O.fmul, O.f32mul], div: [O.fdiv, O.f32div], min: [O.fmin, O.f32min], max: [O.fmax, O.f32max] };
      const m2 = /^(add|sub|mul|div|min|max)(sd|ss)$/.exec(mn);
      if (m2 && (m2[1] === 'min' || m2[1] === 'max')) { // x86: d = (d < s) ? d : s (resp. >): returns s on NaN / equal zeros, unlike wasm fmin/fmax
        const dbl = m2[2] === 'sd', mn1 = m2[1] === 'min'; xstore(D, dbl, () => { xload(D, dbl); xload(S, dbl); xload(D, dbl); xload(S, dbl); e.b(dbl ? (mn1 ? O.flt : O.fgt) : (mn1 ? 93 : 94), O.select); }); return; }
      if (m2) { const dbl = m2[2] === 'sd'; xstore(D, dbl, () => { xload(D, dbl); xload(S, dbl); e.b(arith[m2[1]][dbl ? 0 : 1]); }); return; }
      switch (mn) {
        case 'sqrtsd': xstore(D, 1, () => { xload(S, 1); e.b(O.fsqrt); }); return;
        case 'sqrtss': xstore(D, 0, () => { xload(S, 0); e.b(O.f32sqrt); }); return;
        case 'movsd': if (D.t === 'x' && S.t === 'm') { xstore(D, 1, () => xload(S, 1)); e.c(xaddr(D.n)).c64(0).mem(O.st64, 8); } else xstore(D, 1, () => xload(S, 1)); return;
        case 'movss': if (D.t === 'x' && S.t === 'm') { xstore(D, 0, () => xload(S, 0)); e.c(xaddr(D.n)).c(0).mem(O.st32, 4); e.c(xaddr(D.n)).c64(0).mem(O.st64, 8); } else xstore(D, 0, () => xload(S, 0)); return;
        case 'movq': if (D.t === 'x') { xdst(D); x64(S, 0); e.mem(O.st64); e.c(xaddr(D.n)).c64(0).mem(O.st64, 8); } else { xdst(D); x64(S, 0); e.mem(O.st64); } return;
        case 'movd': if (D.t === 'x') { e.c(xaddr(D.n)); load(S, 32); e.mem(O.st32); e.c(xaddr(D.n)).c(0).mem(O.st32, 4); e.c(xaddr(D.n)).c64(0).mem(O.st64, 8); } else store(D, 32, () => e.c(xaddr(S.n)).mem(O.ld32)); return;
        case 'movaps': mv128(); return;
        case 'andp': case 'orp': case 'xorp': case 'andnp':
          for (const h of [0, 8]) { e.c(xaddr(D.n)); x64(D, h); if (mn === 'andnp') e.c64(-1).b(O.i64xor); x64(S, h); e.b(mn === 'xorp' ? O.i64xor : mn === 'orp' ? O.i64or : O.i64and); e.mem(O.st64, h); } return;
        case 'cvtsi2sd': xstore(D, 1, () => { load(S, 32); e.b(O.cvt_s); }); return;
        case 'cvtsi2ss': xstore(D, 0, () => { load(S, 32); e.b(178); }); return;
        case 'cvttsd2si': case 'cvtsd2si': case 'cvttss2si': case 'cvtss2si': {
          const dbl = mn.includes('sd'), rnd = !mn.startsWith('cvtt');
          xload(S, dbl); if (!dbl) e.b(O.promote); if (rnd) e.b(0x9e); e.set(DA);
          store(D, 32, () => { e.get(DA).b(0xfc, 2).c(0x80000000 | 0); e.get(DA).f64c(-2147483649).b(O.fgt).get(DA).f64c(2147483648).b(O.flt, O.and, O.select); }); return; }
        case 'cvtsd2ss': xstore(D, 0, () => { xload(S, 1); e.b(O.demote); }); return;
        case 'cvtss2sd': xstore(D, 1, () => { xload(S, 0); e.b(O.promote); }); return;
        case 'x87': {
          const top = () => e.c(cfg.fpuTop).mem(O.ld32), stA = (n) => { top(); if (n) e.c(n).b(O.add); e.c(7).b(O.and).c(3).b(O.shl).c(cfg.fpuSt).b(O.add); };
          const setTop = (f) => { e.c(cfg.fpuTop); f(); e.mem(O.st32); }, pop = () => setTop(() => { top(); e.c(1).b(O.add).c(7).b(O.and); });
          const push = (val) => { top(); e.c(-1).b(O.add).c(7).b(O.and).set(TC); e.get(TC).c(3).b(O.shl).c(cfg.fpuSt).b(O.add); val(); e.mem(O.stf64); setTop(() => e.get(TC)); };
          switch (i.k) {
            case 'fld64': push(() => { addr(D); e.mem(O.ldf64); }); return;
            case 'fld32': push(() => { addr(D); e.mem(O.ldf32); e.b(O.promote); }); return;
            case 'fild32': push(() => { addr(D); e.mem(O.ld32); e.b(O.cvt_s); }); return;
            case 'fild64': push(() => { addr(D); e.mem(O.ld64); e.b(185); }); return;
            case 'fld1': push(() => e.f64c(1)); return; case 'fldz': push(() => e.f64c(0)); return;
            case 'fldst': push(() => { stA(i.i); e.mem(O.ldf64); }); return;
            case 'fst64': case 'fstp64': xstore(D, 1, () => { stA(0); e.mem(O.ldf64); }); if (i.k === 'fstp64') pop(); return;
            case 'fst32': case 'fstp32': xstore(D, 0, () => { stA(0); e.mem(O.ldf64); e.b(O.demote); }); if (i.k === 'fstp32') pop(); return;
            case 'fist32': case 'fistp32': stA(0); e.mem(O.ldf64).b(0x9e).set(DA); store(D, 32, () => { e.get(DA).b(0xfc, 2).c(0x80000000 | 0); e.get(DA).f64c(-2147483649).b(O.fgt).get(DA).f64c(2147483648).b(O.flt, O.and, O.select); }); if (i.k === 'fistp32') pop(); return;
            case 'fstst': stA(i.i); stA(0); e.mem(O.ldf64).mem(O.stf64); if (i.pop) pop(); return;
            case 'fxch': stA(0); e.mem(O.ldf64).set(DA); stA(i.i); e.mem(O.ldf64).set(DB); stA(0); e.get(DB).mem(O.stf64); stA(i.i); e.get(DA).mem(O.stf64); return;
            case 'fchs': case 'fabs': case 'fsqrt': stA(0); stA(0); e.mem(O.ldf64).b(i.k === 'fchs' ? O.fneg : i.k === 'fabs' ? O.fabs : O.fsqrt).mem(O.stf64); return;
            case 'bin': { const opc = { add: O.fadd, mul: O.fmul, sub: O.fsub, div: O.fdiv }[i.op];
              stA(i.dst); const X = () => { stA(i.dst); e.mem(O.ldf64); }, Y = () => { if (i.src === 'mem') { addr(D); e.mem(i.dbl ? O.ldf64 : O.ldf32); if (!i.dbl) e.b(O.promote); } else { stA(i.src); e.mem(O.ldf64); } };
              if (i.rev) { Y(); X(); } else { X(); Y(); } e.b(opc).mem(O.stf64); if (i.pop) pop(); return; }
            case 'fcom': if (i.src === 'mem') { addr(D); e.mem(i.dbl ? O.ldf64 : O.ldf32); if (!i.dbl) e.b(O.promote); e.set(DB); } else { stA(i.src); e.mem(O.ldf64).set(DB); }
              stA(0); e.mem(O.ldf64).set(DA); st = { k: 'fcmp' }; if (i.pop) { pop(); if (i.pop === 2) pop(); } return;
            case 'fnstsw': { if (!st || st.k !== 'fcmp') throw new Unsup('fnstsw-nostate', i.a);
              const G = (n) => e.get(n);
              store(R(0), 16, () => { G(DA); G(DB); e.b(O.flt); G(DA); G(DA); e.b(O.fne); G(DB); G(DB); e.b(O.fne, O.or).set(TE); e.get(TE).b(O.or);   // C0 = lt|unord
                e.c(8).b(O.shl); e.get(TE).c(10).b(O.shl).b(O.or);   // C2 = unord
                G(DA); G(DB); e.b(O.feq); e.get(TE).b(O.or).c(14).b(O.shl).b(O.or); }); return; }
            case 'fcomi': if (i.fl) { stA(0); e.mem(O.ldf64).set(DA); stA(i.i); e.mem(O.ldf64).set(DB); st = { k: 'fcmp' }; } else st = null; if (i.pop) pop(); return;
          }
          throw new Unsup('emit:x87:' + i.k, i.a); }
        case 'ucomi': if (!i.fl) { st = null; return; } xload(D, i.dbl); if (!i.dbl) e.b(O.promote); e.set(DA); xload(S, i.dbl); if (!i.dbl) e.b(O.promote); e.set(DB); st = { k: 'fcmp' }; return;
      }
      throw new Unsup('emit:' + mn, i.a);
    };
    const entryIdx = bidx.get(entry);
    for (;; pass++) { e = new Emit(); edgeSt = new Map(); soft = pass < 3; st = null; selfCalls.length = 0;
    edgeSt.set(entryIdx, null); for (const pt of sjPts) edgeSt.set(bidx.get(pt), null);
    for (let r = 0; r < 8; r++) e.c(reg(r)).mem(O.ld32).set(r);
    e.c(entryIdx).set(PC);
    if (resOK) { e.c(0x4000).set(CNT); e.c(0).set(GEN);   // resumed call: PC from the resume word (cleared), next countdown 2^18, 2^22, then never
      e.c(cfg.res).mem(O.ld32).tee(TA).b(O.if, 0x40); e.c(cfg.res).c(0).mem(O.st32);
      e.get(TA).c(0xffff).b(O.and).c(1).b(O.sub).set(PC); e.get(TA).c(16).b(O.shr_u).set(GEN);
      e.c(0x4000).get(GEN).c(2).b(O.shl).b(O.shl).c(0x7fffffff).get(GEN).c(3).b(O.lt_u).b(O.select).set(CNT); e.b(O.end); }
    if (sjPts.length) { // re-entered by sj_run after a longjmp: sj_resume = return address of the setjmp call; regs were restored into the globals
      e.c(cfg.sjr).mem(O.ld32).b(O.if, 0x40);
      for (const pt of sjPts) { e.c(cfg.sjr).mem(O.ld32).c(pt).b(O.eq, O.if, 0x40); e.c(bidx.get(pt)).set(PC); e.b(O.end); }
      e.c(cfg.sjr).c(0).mem(O.st32); e.b(O.end); }
    e.b(O.loop, 0x40); for (let j = N - 1; j >= 0; j--) e.b(O.block, 0x40);
    e.get(PC); e.b(O.br_table); uleb(e.a, N); for (let j = 0; j < N; j++) uleb(e.a, j); uleb(e.a, 0); e.b(O.end);
    for (k = 0; k < N; k++) {
      const B = blocks[k]; if (targets.has(B.a)) st = entrySt.get(k) || null;
      for (const i of B.ins) {
        const sz = i.sz; lastA = i.a;
        // Session 30 robust mode (cfg.robust, used by NJit as the fallback when the fast translation throws Unsup): integer flag setters whose flags are live, and
        // any straight-line integer instruction the fast emitter rejects, are executed by the host stepper (import xs(addr)); flags then live in the stepper (import gf()).
        const mark = e.a.length;
        const stepIt = () => { e.a.length = mark; spill(); e.c(i.a).call(1); for (let r = 0; r < 8; r++) e.c(reg(r)).mem(O.ld32).set(r); st = null; };
        if (cfg.robust && STEPPABLE.has(i.mn) && (cfg.force ? (i.mn !== 'setcc' && i.mn !== 'cmov' || !st) : (isSetter(i) && i.fl))) { stepIt(); continue; }
        try {
        switch (i.mn) {
          case 'nop': break;
          case 'bad': e.b(O.unreachable); break;
          case 'mov': store(i.d, sz, () => load(i.s, sz)); break;
          case 'lea': store(i.d, 32, () => addr(i.s)); break;
          case 'movzx': store(i.d, sz, () => load(i.s, i.ssz)); break;
          case 'movsx': store(i.d, sz, () => { load(i.s, i.ssz); e.b(i.ssz === 8 ? O.ext8 : O.ext16); }); break;
          case 'xchg': load(i.d, sz); e.set(TA); load(i.s, sz); e.set(TB); store(i.d, sz, () => e.get(TB)); store(i.s, sz, () => e.get(TA)); break;
          case 'cwde': e.get(0).b(O.ext16).set(0); break;
          case 'cdq': e.get(0).c(31).b(O.shr_s).set(2); break;
          case 'push': load(i.s, 32); e.set(TD); e.get(R4).c(4).b(O.sub).set(R4); e.get(R4).get(TD).mem(O.st32); break;
          case 'pop': e.get(R4).mem(O.ld32).set(TD); e.get(R4).c(4).b(O.add).set(R4); if (i.d.t === 'm' && i.d.base === R4) throw new Unsup('pop-esp-mem', i.a); store(i.d, 32, () => e.get(TD)); break;
          case 'pushad': e.get(R4).set(TD); for (let r = 0; r < 8; r++) { e.get(R4).c(4 * (r + 1)).b(O.sub).get(r === 4 ? TD : r).mem(O.st32); } e.get(R4).c(32).b(O.sub).set(R4); break;   // eax,ecx,edx,ebx,orig esp,ebp,esi,edi
          case 'popad': for (const [r, o] of [[7, 0], [6, 4], [5, 8], [3, 16], [2, 20], [1, 24], [0, 28]]) { e.get(R4).mem(O.ld32, o).set(r); } e.get(R4).c(32).b(O.add).set(R4); break;   // esp slot (+12) skipped
          case 'leave': e.get(5).set(R4); e.get(R4).mem(O.ld32).set(5); e.get(R4).c(4).b(O.add).set(R4); break;
          case 'add': case 'sub': case 'and': case 'or': case 'xor': case 'cmp': case 'test': {
            load(i.d, sz); e.set(TA); load(i.s, sz); e.set(TB);
            const opc = { add: O.add, sub: O.sub, cmp: O.sub, and: O.and, test: O.and, or: O.or, xor: O.xor }[i.mn];
            e.get(TA).get(TB).b(opc).set(TD);
            if (i.mn !== 'cmp' && i.mn !== 'test') store(i.d, sz, () => e.get(TD));
            fl(i, (i.mn === 'add') ? 'add' : (i.mn === 'sub' || i.mn === 'cmp') ? 'sub' : 'logic', sz); break; }
          case 'adc': case 'sbb': { if (i.fl) throw new Unsup(i.mn + '-fl', i.a); cond(2); e.set(TE); load(i.d, sz); e.set(TA); load(i.s, sz); e.set(TB);
            const o2 = i.mn === 'adc' ? O.add : O.sub; e.get(TA).get(TB).b(o2).get(TE).b(o2).set(TD); store(i.d, sz, () => e.get(TD)); st = null; break; }
          case 'inc': case 'dec': { const o2 = i.mn === 'inc' ? O.add : O.sub; const cf = !!(i.fl && st); if (cf) { cond(2); e.set(FC); } load(i.d, sz); e.set(TA); e.c(1).set(TB);
            e.get(TA).get(TB).b(o2).set(TD); store(i.d, sz, () => e.get(TD)); fl(i, i.mn === 'inc' ? 'add' : 'sub', sz); if (st) { st.k = i.mn; st.cf = cf; } break; }
          case 'neg': load(i.d, sz); e.set(TB); e.c(0).set(TA); e.c(0).get(TB).b(O.sub).set(TD); store(i.d, sz, () => e.get(TD)); fl(i, 'sub', sz); break;
          case 'not': store(i.d, sz, () => { load(i.d, sz); e.c(-1).b(O.xor); }); break;
          case 'shl': case 'shr': case 'sar': case 'rol': case 'ror': {
            if (sz !== 32) throw new Unsup('shift' + sz, i.a);
            const opc = { shl: O.shl, shr: O.shr_u, sar: O.shr_s, rol: O.rotl, ror: O.rotr }[i.mn];
            if (i.s.t === 'i' && (i.s.v & 31) === 0) break;
            store(i.d, 32, () => { load(i.d, 32); if (i.s.t === 'i') e.c(i.s.v & 31); else e.get(1); e.b(opc); }); st = null; break; }
          case 'imul': if (sz !== 32) throw new Unsup('imul16', i.a); store(i.d, 32, () => { load(i.d, 32); load(i.s, 32); e.b(O.mul); }); st = null; break;
          case 'imul3': if (sz !== 32) throw new Unsup('imul16', i.a); store(i.d, 32, () => { load(i.s, 32); e.c(i.imm).b(O.mul); }); st = null; break;
          case 'mul': case 'imul1': { if (sz !== 32) throw new Unsup('mul8', i.a); const sg = i.mn === 'imul1', x = sg ? O.ext_s : O.ext_u;
            e.get(0).b(x); load(i.d, 32); e.b(x, O.i64mul).set(L1); e.get(L1).b(O.wrap).set(0); e.get(L1).c64(32).b(O.i64shr_u, O.wrap).set(2); st = null; break; }
          case 'div': case 'idiv': { if (sz !== 32) throw new Unsup('div8', i.a); const sg = i.mn === 'idiv', x = sg ? O.ext_s : O.ext_u;
            e.get(2).b(x).c64(32).b(O.i64shl); e.get(0).b(O.ext_u, O.i64or).set(L1); load(i.d, 32); e.b(x).set(L2);
            e.get(L1).get(L2).b(sg ? O.i64div_s : O.i64div_u, O.wrap).set(TA); e.get(L1).get(L2).b(sg ? O.i64rem_s : O.i64rem_u, O.wrap).set(2); e.get(TA).set(0); st = null; break; }
          case 'setcc': cond(i.cc); e.set(TD); store(i.d, 8, () => e.get(TD)); break;
          case 'cmov': if (sz !== 32) throw new Unsup('cmov16', i.a); load(i.s, 32); e.get(i.d.n); cond(i.cc); e.b(O.select).set(i.d.n); break;
          case 'jcc': { cond(i.cc); const j = bidx.get(i.t); edge(j); if (j > k) e.br_if(j - k - 1); else { e.b(O.if, 0x40); resume(j); e.c(j).set(PC).br(N - 1 - k + 1); e.b(O.end); } break; }
          case 'jmp':
            if (i.t !== undefined && !i.tail) jump(i.t);
            else { const di = direct(i); if (i.t !== undefined) e.c(i.t); else load(i.s, 32); e.set(TE); spill(); if (di) e.c(di).b(0x11, 0, 0); else callT(i.a); e.b(O.ret); }
            st = null; break;
          case 'ret': e.get(R4).c(4 + i.n).b(O.add).set(R4); spill(); e.b(O.ret); st = null; break;
          case 'call':
            if (i.t !== undefined) e.c(i.t); else load(i.s, 32); e.set(TE); spill();
            e.c(reg(R4)).get(R4).c(4).b(O.sub).tee(TD).mem(O.st32); e.get(TD).c(i.a + i.len).mem(O.st32);
            { const di = direct(i); if (di) e.c(di).b(0x11, 0, 0); else if (i.sjc) e.get(TE).call(0); else callT(i.a); } reload(); st = null; break;
          default: sse(i);
        }
        } catch (err) { if (cfg.robust && err instanceof Unsup && STEPPABLE.has(i.mn)) stepIt(); else throw err; }
      }
      const last = B.ins[B.ins.length - 1];
      if (!['ret', 'jmp', 'bad'].includes(last.mn) && k < N - 1) edge(k + 1);
      if (k < N - 1) e.b(O.end); else if (!['ret', 'jmp', 'bad'].includes(last.mn)) e.b(O.unreachable);
    }
    e.b(O.end); // loop
    const nx = new Map(); for (const [j, v] of edgeSt) if (v && targets.has(blocks[j].a)) nx.set(j, v);
    let same = nx.size === entrySt.size; if (same) for (const [j, v] of nx) if (!sameSt(entrySt.get(j), v)) same = false;
    entrySt = nx; if (!soft || (same && soft !== 2)) break; }
    // 4. module
    const out = [0, 0x61, 0x73, 0x6d, 1, 0, 0, 0], put = (id, a) => { out.push(id); uleb(out, a.length); for (const x of a) out.push(x); };
    const rb = !!cfg.robust; put(1, [4, 0x60, 0, 0, 0x60, 1, 0x7f, 0, 0x60, 0, 1, 0x7f, 0x60, 1, 0x7f, 1, 0x7f]);
    const str = (s) => [s.length, ...[...s].map((c) => c.charCodeAt(0))];
    const impF = [...str('env'), ...str('jit_call'), 0, 1, ...(rb ? [...str('env'), ...str('xs'), 0, 1, ...str('env'), ...str('gf'), 0, 2] : []), ...(usesLk ? [...str('env'), ...str('jit_lookup'), 0, 3] : [])], nimp = 2 + (rb ? 2 : 0) + (usesLk ? 1 : 0) + (usesTbl ? 1 : 0);
    put(2, [nimp, ...str('env'), ...str('memory'), 2, ...(cfg.shared ? [3, 1, 0x80, 0x80, 4] : [0, 1]), ...impF, ...(usesTbl ? [...str('env'), ...str('tbl'), 1, 0x70, 0, 0] : [])]);
    put(3, [1, 0]); put(7, [1, ...str('f'), 0, (rb ? 3 : 1) + (usesLk ? 1 : 0)]);
    { const self = 1 + (rb ? 2 : 0) + (usesLk ? 1 : 0); for (const pos of selfCalls) { e.a[pos] = 0x80 | (self & 127); e.a[pos + 1] = 0x80 | ((self >> 7) & 127); e.a[pos + 2] = 0x80; e.a[pos + 3] = 0x80; e.a[pos + 4] = 0; } }   // own function index = number of imported functions
    const loc = resOK ? [5, 17, 0x7f, 3, 0x7c, 2, 0x7e, 1, 0x7f, 2, 0x7f] : [4, 17, 0x7f, 3, 0x7c, 2, 0x7e, 1, 0x7f], body = [...loc]; for (const x of e.a) body.push(x); body.push(0x0b);
    const code = []; uleb(code, body.length); for (const x of body) code.push(x); put(10, [1, ...code]);
    return { res: selfCalls.length, tbl: usesTbl, sj: sjPts.length > 0, bytes: new Uint8Array(out), lo: flo, hi: fhi, segs, n: order.length, blocks: N };
  }


  // ---------------------------------------------------------------- host stepper (Session 30): executes ONE straight-line integer instruction against the register globals.
  // Used by robust-mode translations (cfg.robust) for flag setters and for anything the fast emitter rejects, so an "unsupported" function still runs correctly (slower).
  // It keeps the architectural EFLAGS (CF PF ZF SF OF) in this.ef; translated code reads them through import gf().
  class Stepper {
    constructor(getMem, cfg) { this.getMem = getMem; this.cfg = cfg; this.ef = 0; this.buf = null; this.dv = null; this.u8 = null; }
    step(a) {
      const m = this.getMem(); if (this.buf !== m.buffer) { this.buf = m.buffer; this.dv = new DataView(m.buffer); this.u8 = new Uint8Array(m.buffer); }
      const i = decode(this.u8, a >>> 0); if (!i || i.unsup) throw new Error('stepper: cannot decode ' + (a >>> 0).toString(16));
      this.exec(i);
    }
    r32(n) { return this.dv.getUint32(this.cfg.reg[n], true); }
    w32(n, v) { this.dv.setUint32(this.cfg.reg[n], v >>> 0, true); }
    ea(o) { let v = o.disp; if (o.base >= 0) v += this.r32(o.base); if (o.idx >= 0) v += this.r32(o.idx) * (1 << o.sc); return v >>> 0; }
    rd(o, sz) {
      if (o.t === 'i') return (sz === 32 ? o.v : o.v & ((1 << sz) - 1)) >>> 0;
      if (o.t === 'r') { if (sz === 32) return this.r32(o.n); if (sz === 16) return this.r32(o.n) & 0xffff; return o.n < 4 ? this.r32(o.n) & 255 : (this.r32(o.n - 4) >>> 8) & 255; }
      const x = this.ea(o); return sz === 32 ? this.dv.getUint32(x, true) : sz === 16 ? this.dv.getUint16(x, true) : this.dv.getUint8(x);
    }
    wr(o, sz, v) {
      v >>>= 0;
      if (o.t === 'r') { if (sz === 32) this.w32(o.n, v); else if (sz === 16) this.w32(o.n, (this.r32(o.n) & 0xffff0000) | (v & 0xffff)); else if (o.n < 4) this.w32(o.n, (this.r32(o.n) & 0xffffff00) | (v & 255)); else this.w32(o.n - 4, (this.r32(o.n - 4) & 0xffff00ff) | ((v & 255) << 8)); return; }
      const x = this.ea(o); if (sz === 32) this.dv.setUint32(x, v, true); else if (sz === 16) this.dv.setUint16(x, v & 0xffff, true); else this.dv.setUint8(x, v & 255);
    }
    flags(cf, of, res, sz) { const M = sz === 32 ? 0xffffffff : (1 << sz) - 1; res = (res & M) >>> 0; let p = res & 255; p ^= p >> 4; p ^= p >> 2; p ^= p >> 1;
      this.ef = (cf ? 1 : 0) | ((p & 1) ? 0 : 4) | (res === 0 ? 0x40 : 0) | ((res >>> (sz - 1)) & 1 ? 0x80 : 0) | (of ? 0x800 : 0); }
    cc(c) { const f = this.ef, CF = f & 1, PF = (f >> 2) & 1, ZF = (f >> 6) & 1, SF = (f >> 7) & 1, OF = (f >> 11) & 1; let r;
      switch (c >> 1) { case 0: r = OF; break; case 1: r = CF; break; case 2: r = ZF; break; case 3: r = CF | ZF; break; case 4: r = SF; break; case 5: r = PF; break; case 6: r = SF ^ OF; break; default: r = ZF | (SF ^ OF); }
      return (c & 1) ? !r : !!r; }
    push(v) { const sp = (this.r32(4) - 4) >>> 0; this.dv.setUint32(sp, v >>> 0, true); this.w32(4, sp); }
    pop() { const sp = this.r32(4), v = this.dv.getUint32(sp, true); this.w32(4, (sp + 4) >>> 0); return v; }
    alu(mn, a, b, sz, cin) { // returns result; sets flags (cmp/test too). sz in 8/16/32
      const M = sz === 32 ? 0xffffffff : (1 << sz) - 1, top = 2 ** sz; let r, cf = 0, of = 0; const sb = sz - 1, sg = (x) => (x >>> sb) & 1;
      switch (mn) {
        case 'add': case 'adc': { const c = mn === 'adc' ? cin : 0, t = a + b + c; r = t % top; cf = t >= top ? 1 : 0; of = sg(a) === sg(b) && sg(r) !== sg(a) ? 1 : 0; break; }
        case 'sub': case 'cmp': case 'sbb': { const c = mn === 'sbb' ? cin : 0, t = a - b - c; r = ((t % top) + top) % top; cf = t < 0 ? 1 : 0; of = sg(a) !== sg(b) && sg(r) !== sg(a) ? 1 : 0; break; }
        case 'and': case 'test': r = (a & b) >>> 0; break; case 'or': r = (a | b) >>> 0; break; default: r = (a ^ b) >>> 0; }
      r = (r & M) >>> 0; this.flags(cf, of, r, sz); return r; }
    exec(i) {
      const sz = i.sz || 32, M = sz === 32 ? 0xffffffff : (1 << sz) - 1, sext = (v, b) => (b === 32 ? v | 0 : (v << (32 - b)) >> (32 - b)), cin = this.ef & 1;
      switch (i.mn) {
        case 'nop': return;
        case 'mov': this.wr(i.d, sz, this.rd(i.s, sz)); return;
        case 'lea': this.w32(i.d.n, this.ea(i.s)); return;
        case 'movzx': this.wr(i.d, sz, this.rd(i.s, i.ssz)); return;
        case 'movsx': this.wr(i.d, sz, sext(this.rd(i.s, i.ssz), i.ssz) & M); return;
        case 'xchg': { const x = this.rd(i.d, sz), y = this.rd(i.s, sz); this.wr(i.d, sz, y); this.wr(i.s, sz, x); return; }
        case 'cwde': this.w32(0, sext(this.r32(0) & 0xffff, 16)); return;
        case 'cdq': this.w32(2, (this.r32(0) | 0) < 0 ? 0xffffffff : 0); return;
        case 'cbw': this.wr(R(0), 16, sext(this.r32(0) & 255, 8) & 0xffff); return;
        case 'cwd': this.wr(R(2), 16, (this.r32(0) & 0x8000) ? 0xffff : 0); return;
        case 'push': { const v = this.rd(i.s, 32); this.push(v); return; }
        case 'pop': { const v = this.pop(); this.wr(i.d, 32, v); return; }
        case 'leave': this.w32(4, this.r32(5)); this.w32(5, this.pop()); return;
        case 'pushad': { const sp = this.r32(4); for (let r = 0; r < 8; r++) this.push(r === 4 ? sp : this.r32(r)); return; }
        case 'popad': { for (const r of [7, 6, 5, -1, 3, 2, 1, 0]) { const v = this.pop(); if (r >= 0) this.w32(r, v); } return; }
        case 'add': case 'adc': case 'sub': case 'sbb': case 'and': case 'or': case 'xor': { const a = this.rd(i.d, sz), b = this.rd(i.s, sz); this.wr(i.d, sz, this.alu(i.mn, a, b, sz, cin)); return; }
        case 'cmp': case 'test': this.alu(i.mn, this.rd(i.d, sz), this.rd(i.s, sz), sz, 0); return;
        case 'inc': case 'dec': { const a = this.rd(i.d, sz), r = ((i.mn === 'inc' ? a + 1 : a - 1) & M) >>> 0, sb = 1 << (sz - 1) >>> 0; this.flags(cin, i.mn === 'inc' ? a === (sb - 1 >>> 0) : a === sb, r, sz); this.ef = (this.ef & ~1) | cin; this.wr(i.d, sz, r); return; }
        case 'neg': { const a = this.rd(i.d, sz); this.wr(i.d, sz, this.alu('sub', 0, a, sz, 0)); return; }
        case 'not': this.wr(i.d, sz, ~this.rd(i.d, sz) & M); return;
        case 'shl': case 'shr': case 'sar': case 'rol': case 'ror': case 'rcl': case 'rcr': {
          let c = this.rd(i.s, i.s.t === 'i' ? 8 : 8) & 31; if (i.s.t === 'r') c = this.r32(1) & 31; if (!c) return;
          const a = this.rd(i.d, sz), top = 2 ** sz; let r, cf, of = 0;
          if (i.mn === 'shl') { r = Number((BigInt(a) << BigInt(c)) & BigInt(M)); cf = c <= sz ? Number((BigInt(a) >> BigInt(sz - c)) & 1n) : 0; of = ((r >>> (sz - 1)) & 1) ^ cf; this.flags(cf, of, r, sz); }
          else if (i.mn === 'shr') { r = c >= sz ? 0 : Math.floor(a / 2 ** c); cf = c > sz ? 0 : Math.floor(a / 2 ** (c - 1)) % 2; of = (a >>> (sz - 1)) & 1; this.flags(cf, of, r, sz); }
          else if (i.mn === 'sar') { const sa = sext(a, sz); r = (c >= sz ? (sa < 0 ? -1 : 0) : sa >> c) & M; cf = c >= sz ? (sa < 0 ? 1 : 0) : (sa >> (c - 1)) & 1; this.flags(cf, 0, r, sz); }
          else if (i.mn === 'rol' || i.mn === 'ror') { const k = c % sz; r = k ? (i.mn === 'rol' ? ((a << k) | (a >>> (sz - k))) : ((a >>> k) | (a << (sz - k)))) & M : a; r >>>= 0; cf = i.mn === 'rol' ? r & 1 : (r >>> (sz - 1)) & 1; of = i.mn === 'rol' ? ((r >>> (sz - 1)) & 1) ^ cf : ((r >>> (sz - 1)) ^ (r >>> (sz - 2))) & 1; this.ef = (this.ef & ~0x801) | (cf ? 1 : 0) | (of ? 0x800 : 0); }
          else { let v = BigInt(a), cy = BigInt(cin); const B = BigInt(sz); for (let k = 0; k < c % (sz + 1); k++) { if (i.mn === 'rcl') { const out = (v >> (B - 1n)) & 1n; v = ((v << 1n) | cy) & BigInt(M); cy = out; } else { const out = v & 1n; v = (v >> 1n) | (cy << (B - 1n)); cy = out; } } r = Number(v); cf = Number(cy); this.ef = (this.ef & ~0x801) | (cf ? 1 : 0); }
          this.wr(i.d, sz, r); return; }
        case 'imul': case 'imul3': { const a = BigInt(sext(this.rd(i.mn === 'imul' ? i.d : i.s, sz), sz)), b = BigInt(i.mn === 'imul' ? sext(this.rd(i.s, sz), sz) : i.imm), full = a * b, r = BigInt.asUintN(sz, full), ov = BigInt.asIntN(sz, full) !== full; this.wr(i.d, sz, Number(r)); this.flags(ov, ov, Number(r), sz); return; }
        case 'mul': case 'imul1': { const sg = i.mn === 'imul1', cv = (v) => BigInt(sg ? sext(v, sz) : v), full = cv(this.rd(R(0), sz)) * cv(this.rd(i.d, sz)), lo = Number(BigInt.asUintN(sz, full)), hi = Number(BigInt.asUintN(sz, full >> BigInt(sz)));
          if (sz === 8) this.wr(R(0), 16, lo | (hi << 8)); else { this.wr(R(0), sz, lo); this.wr(R(2), sz, hi); } const ov = sg ? BigInt.asIntN(sz, full) !== full : hi !== 0; this.flags(ov, ov, lo, sz); return; }
        case 'div': case 'idiv': { const sg = i.mn === 'idiv', cv = (v) => BigInt(sg ? sext(v, sz) : v), B = BigInt(sz), dv = cv(this.rd(i.d, sz));
          if (dv === 0n) throw new Error('stepper: #DE');
          const raw = sz === 8 ? BigInt(this.rd(R(0), 16)) : (BigInt(this.rd(R(2), sz)) << B) | BigInt(this.rd(R(0), sz)), num2 = sg ? BigInt.asIntN(sz * 2, raw) : raw, q = num2 / dv, rem = num2 % dv;
          if (sg ? (BigInt.asIntN(sz, q) !== q) : (q >> B) !== 0n) throw new Error('stepper: #DE overflow');
          if (sz === 8) this.wr(R(0), 16, Number(BigInt.asUintN(8, q)) | (Number(BigInt.asUintN(8, rem)) << 8)); else { this.wr(R(0), sz, Number(BigInt.asUintN(sz, q))); this.wr(R(2), sz, Number(BigInt.asUintN(sz, rem))); } return; }
        case 'setcc': this.wr(i.d, 8, this.cc(i.cc) ? 1 : 0); return;
        case 'cmov': if (this.cc(i.cc)) this.wr(i.d, sz, this.rd(i.s, sz)); return;
      }
      throw new Error('stepper: unhandled ' + i.mn);
    }
  }

  // ---------------------------------------------------------------- host glue (browser)
  class NJit {
    // &jitforce: every translation in forced-stepper mode (stress test of the robust path); &norobust: old behaviour
    constructor(p) { this.p = p; this.fn = new Map(); this.bad = new Map(); this.regions = []; this.pend = new Map(); this.stats = { ok: 0, fail: 0, unsup: {}, insns: 0, x86Bytes: 0, wasmBytes: 0, ms: 0, inval: 0 }; this.nlog = 0; this.nrlog = 0; this.force = /[?&]jitforce/.test(typeof location !== 'undefined' ? location.search : ''); this.norobust = /[?&]norobust/.test(typeof location !== 'undefined' ? location.search : ''); const q = typeof location !== 'undefined' ? location.search : ''; this.dump = /[?&]jitdump=[12]/.test(q); this.dumps = []; this.dump2 = /[?&]jitdump=2/.test(q); }
    cfg() { if (!this._cfg) { const EX = this.p.EX; this._cfg = { shared: typeof SharedArrayBuffer !== 'undefined' && this.p.memory.buffer instanceof SharedArrayBuffer, reg: GPR.map((n) => EX[n].value), xmm: EX.xmm.value, fpuTop: EX.fpu_top.value, fpuSt: EX.fpu_st.value, sj: new Set([0x80c5028, 0xf000030]), sjr: EX.sj_resume ? EX.sj_resume.value : 0, site: (EX.rt_jit_sites && EX.jit_lookup && !(typeof SharedArrayBuffer !== 'undefined' && this.p.memory.buffer instanceof SharedArrayBuffer) && !/[?&]nosite/.test(typeof location !== 'undefined' ? location.search : '')) ? (() => { const b = EX.rt_jit_sites() >>> 0, n = EX.rt_jit_nsites(); const m = this.sites = new Map(); return (a) => { let v = m.get(a); if (v === undefined) { v = m.size < n - 1 ? b + 8 * m.size : 0; m.set(a, v); } return v; }; })() : null, lookup: (!EX.ci_lookup || /[?&]nodirect/.test(typeof location !== 'undefined' ? location.search : '')) ? null : (t) => (this.regions.some((q) => t >= q.base && t < q.end) ? 0 : EX.ci_lookup(t) >>> 0) }; const c = this._cfg; if (c.site && !/[?&]nores/.test(typeof location !== 'undefined' ? location.search : '')) c.res = (EX.rt_jit_sites() >>> 0) + 8 * (EX.rt_jit_nsites() - 1); } return this._cfg; }
    log(s) { this.p.log(s + '\n'); }
    stepper() { return this._st || (this._st = new Stepper(() => this.p.memory, this.cfg())); }
    prot(base, len, prot) { // host_jit_prot: every mmap/mprotect; returns 1 when translations were dropped (C flushes its cache)
      base >>>= 0; len >>>= 0; if (!(prot & 4)) return 0;
      if (!this.regions.some((r) => r.base <= base && base + len <= r.end)) this.regions.push({ base, end: base + len });
      let dropped = 0; const m = new Uint8Array(this.p.memory.buffer);
      for (const [t, f] of this.fn) if (f.segs.some(([lo, hi]) => lo < base + len && base < hi)) { let same = true; for (const [lo, hi, src] of f.segs) { for (let i = 0; i < src.length; i++) if (m[lo + i] !== src[i]) { same = false; break; } if (!same) break; } if (!same) { this.fn.delete(t); dropped = 1; this.stats.inval++; } }
      for (const [t] of this.bad) if (t >= base && t < base + len) { this.bad.delete(t); }
      return dropped;
    }
    reserve(n = 32768) { const tbl = this.p.EX.__indirect_function_table; this.slot = tbl.grow(n); this.slotEnd = this.slot + n; } // grow the table once, before any wasm runs: growing it under suspended frames crashed V8
    alloc(tbl) { return this.slot < this.slotEnd ? this.slot++ : tbl.grow(1); }
    install(bytes, idx, wbU, idx2) { // instantiate the translated body (and the sj_run wrapper) and put it in the table
      const EX = this.p.EX, tbl = EX.__indirect_function_table, inst = new WebAssembly.Instance(new WebAssembly.Module(bytes), { env: { memory: this.p.memory, jit_call: EX.jit_call, jit_lookup: EX.jit_lookup, xs: (a) => this.stepper().step(a), gf: () => this.stepper().ef, tbl } });
      if (tbl.length <= idx) tbl.grow(idx + 1 - tbl.length); tbl.set(idx, inst.exports.f);
      if (wbU) { const wi = new WebAssembly.Instance(new WebAssembly.Module(wbU), { env: { sj_run: EX.sj_run } }); if (tbl.length <= idx2) tbl.grow(idx2 + 1 - tbl.length); tbl.set(idx2, wi.exports.w); } }
    translate(t) { t >>>= 0; const f = this.fn.get(t); if (f) return f.idx; if (this.bad.has(t)) return 0; return this._tr(t); } // synchronous: no JSPI suspension per new function
    _tr(t) {
      const t0 = performance.now(), m = new Uint8Array(this.p.memory.buffer);
      const rg = this.regions.filter((r) => t >= r.base && t < r.end).sort((a, b) => (b.end - b.base) - (a.end - a.base))[0];
      if (!rg) { this.bad.set(t, 'no-region'); return 0; }
      try {
        const R = this.regions, inr = (a) => R.some((q) => a >= q.base && a < q.end); let r;
        try { if (this.force) throw new Unsup('forced', t); r = translate(m, t, inr, 0, this.cfg()); }
        catch (e0) { if (!(e0 instanceof Unsup) || this.norobust) throw e0;   // Session 30: fall back to a robust translation (host-stepped flag setters / unsupported straight-line ops) instead of leaving the entry unregistered
          this.stats.robust = (this.stats.robust || 0) + 1; this.stats.rwhy = this.stats.rwhy || {}; this.stats.rwhy[e0.why] = (this.stats.rwhy[e0.why] || 0) + 1; if (this.nrlog++ < 20) this.log(`JITR robust entry=${t.toString(16)} fast-failed at=${(e0.a >>> 0).toString(16)} why=${e0.why}`);
          r = translate(m, t, inr, 0, Object.assign({}, this.cfg(), { robust: 1, force: this.force ? 1 : 0 })); }
        if (!WebAssembly.validate(r.bytes)) { this.stats.unsup['invalid-wasm'] = (this.stats.unsup['invalid-wasm'] || 0) + 1; this.stats.fail++; this.bad.set(t, 'invalid'); this.log('JITX invalid wasm ' + t.toString(16) + ' ' + r.bytes.length + 'B'); return 0; }
        const tbl = this.p.EX.__indirect_function_table; let idx = this.alloc(tbl); let fidx = idx, wbU = null, idx2 = 0;
        if (r.sj) { // calls _setjmp: run the body under sj_run (sjlj.cpp) so a longjmp lands back in the body (see Session 23)
          idx2 = this.alloc(tbl); const wb = [0, 0x61, 0x73, 0x6d, 1, 0, 0, 0, 1, 8, 2, 0x60, 1, 0x7f, 0, 0x60, 0, 0, 2, 14, 1, 3, 101, 110, 118, 6, 115, 106, 95, 114, 117, 110, 0, 0, 3, 2, 1, 1, 7, 5, 1, 1, 119, 0, 1, 10];
          const cb = [0, 0x41]; let v = idx; for (;;) { const bt = v & 127; v >>= 7; if ((v === 0 && !(bt & 64)) || (v === -1 && (bt & 64))) { cb.push(bt); break; } cb.push(bt | 128); } cb.push(0x10, 0, 0x0b);
          wb.push(cb.length + 2, 1, cb.length, ...cb); wbU = new Uint8Array(wb); fidx = idx2; this.stats.sj = (this.stats.sj || 0) + 1; }
        this.install(r.bytes, idx, wbU, idx2);
        const idx0 = idx; idx = fidx;
        if (this.dump) for (const [lo, hi] of r.segs) { let h = ''; for (let i = lo; i < hi; i++) h += (m[i] < 16 ? '0' : '') + m[i].toString(16); this.dumps.push([t, lo, h]); if (this.dump2) for (let o = 0; o < h.length; o += 200) console.log(`JITD ${t.toString(16)} ${lo.toString(16)} ${(o / 2).toString(16)} ${h.slice(o, o + 200)}`); }   // &jitdump=1: x86 bytes of every translation for tools/jitsurvey/njit_diff.py dump
        this.fn.set(t, { idx, segs: r.segs.map(([lo, hi]) => [lo, hi, m.slice(lo, hi)]) }); if (this.publish) this.publish(t, r.bytes, idx0, wbU, idx2);   // threads build (web/pp_worker.js): broadcast to the other workers
        const S = this.stats; S.ok++; if (r.res) S.res = (S.res || 0) + 1; S.insns += r.n; S.x86Bytes += r.segs.reduce((n, [lo, hi]) => n + hi - lo, 0); S.wasmBytes += r.bytes.length; S.ms += performance.now() - t0;
        if (this.nlog++ < 12) this.log(`JIT ok ${t.toString(16)} x86=${r.segs.length}seg insns=${r.n} blocks=${r.blocks} wasm=${r.bytes.length}B idx=${idx}`);
        return idx;
      } catch (err) {
        this.stats.fail++; const why = err instanceof Unsup ? err.why : 'exception:' + err.message; this.stats.unsup[why] = (this.stats.unsup[why] || 0) + 1; this.bad.set(t, why);
        const at = (err instanceof Unsup && err.a) ? err.a : t; this.log(`JITX unsupported entry=${t.toString(16)} at=${(at >>> 0).toString(16)} why=${why} bytes=${[...m.slice(at, at + 10)].map((x) => x.toString(16).padStart(2, '0')).join(' ')}`);
        if (!(err instanceof Unsup)) this.log(String(err.stack).slice(0, 400));
        return 0;
      }
    }
  }
  root.NJitStepper = Stepper; root.NJit = NJit; root.NJitDecode = decode; root.NJitTranslate = translate;
  if (typeof module !== 'undefined') module.exports = { decode, translate, Unsup, NJit, Stepper };
})(typeof window !== 'undefined' ? window : globalThis);
