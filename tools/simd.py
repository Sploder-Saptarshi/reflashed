"""x87 / MMX / SSE / misc-integer instruction lifting (mixin for Lifter)."""
from capstone import x86_const as X

ELT_BYTES = {'u8':1,'s8':1,'u16':2,'s16':2,'u32':4,'s32':4,'u64':8,'s64':8,'f32':4,'f64':8}

def vt(elt, nbytes): return f'{elt}x{nbytes // ELT_BYTES[elt]}'

# name -> (elt, expr)  expr uses a_, b_  (same-type vectors)
BIN = {
 'paddb':('u8','a_+b_'),'paddw':('u16','a_+b_'),'paddd':('u32','a_+b_'),'paddq':('u64','a_+b_'),
 'psubb':('u8','a_-b_'),'psubw':('u16','a_-b_'),'psubd':('u32','a_-b_'),'psubq':('u64','a_-b_'),
 'paddsb':('s8','__builtin_elementwise_add_sat(a_,b_)'),'paddsw':('s16','__builtin_elementwise_add_sat(a_,b_)'),
 'paddusb':('u8','__builtin_elementwise_add_sat(a_,b_)'),'paddusw':('u16','__builtin_elementwise_add_sat(a_,b_)'),
 'psubsb':('s8','__builtin_elementwise_sub_sat(a_,b_)'),'psubsw':('s16','__builtin_elementwise_sub_sat(a_,b_)'),
 'psubusb':('u8','__builtin_elementwise_sub_sat(a_,b_)'),'psubusw':('u16','__builtin_elementwise_sub_sat(a_,b_)'),
 'pmullw':('s16','a_*b_'),
 'pand':('u64','a_&b_'),'por':('u64','a_|b_'),'pxor':('u64','a_^b_'),'pandn':('u64','~a_&b_'),
 'andps':('u64','a_&b_'),'orps':('u64','a_|b_'),'xorps':('u64','a_^b_'),'andnps':('u64','~a_&b_'),
 'andpd':('u64','a_&b_'),'orpd':('u64','a_|b_'),'xorpd':('u64','a_^b_'),'andnpd':('u64','~a_&b_'),
 'pcmpeqb':('s8','a_==b_'),'pcmpeqw':('s16','a_==b_'),'pcmpeqd':('s32','a_==b_'),
 'pcmpgtb':('s8','a_>b_'),'pcmpgtw':('s16','a_>b_'),'pcmpgtd':('s32','a_>b_'),
 'pminub':('u8','__builtin_elementwise_min(a_,b_)'),'pmaxub':('u8','__builtin_elementwise_max(a_,b_)'),
 'pminsw':('s16','__builtin_elementwise_min(a_,b_)'),'pmaxsw':('s16','__builtin_elementwise_max(a_,b_)'),
 'pavgb':('u8','__builtin_wasm_avgr_u_i8x16(a_,b_)'),'pavgw':('u16','__builtin_wasm_avgr_u_i16x8(a_,b_)'),
 'addps':('f32','a_+b_'),'subps':('f32','a_-b_'),'mulps':('f32','a_*b_'),'divps':('f32','a_/b_'),
 'addpd':('f64','a_+b_'),'subpd':('f64','a_-b_'),'mulpd':('f64','a_*b_'),'divpd':('f64','a_/b_'),
 'minps':('f32','__builtin_elementwise_min(a_,b_)'),'maxps':('f32','__builtin_elementwise_max(a_,b_)'),
 'cmpeqps':('f32','a_==b_'),'cmpltps':('f32','a_<b_'),'cmpleps':('f32','a_<=b_'),'cmpneqps':('f32','a_!=b_'),
 'cmpnltps':('f32','~(a_<b_)'),'cmpnleps':('f32','~(a_<=b_)'),
}
SHIFT = {  # name -> (elt, kind)
 'psllw':('u16','l'),'pslld':('u32','l'),'psllq':('u64','l'),
 'psrlw':('u16','r'),'psrld':('u32','r'),'psrlq':('u64','r'),
 'psraw':('s16','a'),'psrad':('s32','a'),
}
UNPACK = {'b':'u8','w':'u16','d':'u32','q':'u64'}

def is_xmm(i, op): return op.type == X.X86_OP_REG and i.reg_name(op.reg).startswith('xmm')
def is_mm(i, op): return op.type == X.X86_OP_REG and i.reg_name(op.reg).startswith('mm')
def regnum(i, op): return int(i.reg_name(op.reg)[-1])

class SimdMixin:
    # ---------- vector operand access ----------
    # Session 37: MMX ops are computed in the 128-bit domain on the low half (wasm simd128 has no 64-bit vectors; the old u16x4/u8x8 forms were
    # widened + scalarised by clang). mm[n] is read by duplicating the 64-bit lane and written back from lane 0.
    _wide = True
    def vsz(self, i, ops, mm_ok=True):
        for o in ops:
            if is_xmm(i, o): self._wide = True; return 16
            if is_mm(i, o): self._wide = mm_ok; return 16 if mm_ok else 8
        self._wide = True; return 16
    def V(self, i, op, T):
        w64 = ELT_BYTES[T.split('x')[0]] * int(T.split('x')[1]) == 8
        if op.type == X.X86_OP_REG:
            n = regnum(i, op)
            if is_xmm(i, op): return f'(({T})xmm[{n}])'
            return f'(({T})mm[{n}])' if w64 else f'(({T})__builtin_shufflevector(mm[{n}],mm[{n}],0,0))'
        if op.type == X.X86_OP_MEM:
            if w64 or not any(is_mm(i, o) for o in i.operands): return f'VLD({T},{self.addr(i, op)})'
            return f'({{ u64 m_=LD64({self.addr(i, op)}); ({T})(u64x2){{m_,m_}}; }})'
        raise ValueError
    def W(self, i, op, expr, wide=None):
        wide = self._wide if wide is None else wide
        if op.type == X.X86_OP_REG:
            n = regnum(i, op)
            if is_xmm(i, op): return f'xmm[{n}]=(u64x2)({expr});'
            return f'mm[{n}]=(u64x1){{((u64x2)({expr}))[0]}};' if wide else f'mm[{n}]=(u64x1)({expr});'
        return f'VST({self.addr(i, op)},{expr});'

    def _bin(self, i, ops, elt, expr):
        vs = self.vsz(i, ops); T = vt(elt, vs)
        return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; {self.W(i, ops[0], expr)} }}']
    def _vshift(self, i, ops, elt, kind):
        vs = self.vsz(i, ops); T = vt(elt, vs); w = ELT_BYTES[elt] * 8
        if ops[1].type == X.X86_OP_IMM: cnt = f'(u64){ops[1].imm & 0xff}'
        elif ops[1].type == X.X86_OP_REG:
            n = regnum(i, ops[1]); cnt = f'xmm[{n}][0]' if is_xmm(i, ops[1]) else f'mm[{n}][0]'
        else: cnt = f'LD64({self.addr(i, ops[1])})'
        if kind == 'l': e = f'n_>={w}?a_-a_:a_<<(int)n_'
        elif kind == 'r': e = f'n_>={w}?a_-a_:a_>>(int)n_'
        else: e = f'a_>>(int)(n_>={w}?{w-1}:n_)'
        return [f'{{ {T} a_={self.V(i, ops[0], T)}; u64 n_={cnt}; {self.W(i, ops[0], f"({e})")} }}']

    def __getattr__(self, name):
        # table-driven dispatch for i_<mnemonic>
        if not name.startswith('i_'): raise AttributeError(name)
        m = name[2:]
        if m in BIN:
            elt, expr = BIN[m]
            return lambda i, ops, *_: self._bin(i, ops, elt, expr)
        if m in SHIFT:
            elt, k = SHIFT[m]
            return lambda i, ops, *_: self._vshift(i, ops, elt, k)
        if m.startswith('punpck'):
            return lambda i, ops, *_: self._unpack(i, ops, m)
        if m.startswith('pack'):
            return lambda i, ops, *_: self._pack(i, ops, m)
        import re as _re
        mm_ = _re.fullmatch(r'(add|sub|mul|div|min|max|sqrt)(ss|sd)', m)
        if mm_:
            return lambda i, ops, *_: self._sarith(i, ops, mm_.group(2) == 'sd', mm_.group(1))
        mm_ = _re.fullmatch(r'cmp(eq|lt|le|unord|neq|nlt|nle|ord)(ss|sd|ps|pd)', m)
        if mm_:
            return lambda i, ops, *_: self._cmpgen(i, ops, self.PREDS[mm_.group(1)], 's' if mm_.group(2)[1] == 's' else 'p', mm_.group(2)[1] == 'd' if mm_.group(2)[0] != 'p' else mm_.group(2) == 'pd')
        if m.startswith('cmov') or m.startswith('set'):
            raise AttributeError(name)
        raise AttributeError(name)

    def _unpack(self, i, ops, m):
        # punpck{l,h}{bw,wd,dq,qdq}
        hi = m[6] == 'h'; kind = m[7:]
        elt = {'bw':'u8','wd':'u16','dq':'u32','qdq':'u64'}[kind]
        vs = self.vsz(i, ops); T = vt(elt, vs); n = vs // ELT_BYTES[elt]
        mmop = any(is_mm(i, o) for o in ops); nm = n // 2 if mmop else n   # valid lanes (mm: low 64 bits only)
        base = nm // 2 if hi else 0
        idx = []
        for k in range(nm // 2): idx += [base + k, n + base + k]
        idx += [0] * (n - len(idx))
        return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; {self.W(i, ops[0], f"__builtin_shufflevector(a_,b_,{",".join(map(str,idx))})")} }}']
    def _pack(self, i, ops, m):
        vs = self.vsz(i, ops)
        src, nb = {'packsswb': ('s16', '__builtin_wasm_narrow_s_i8x16_i16x8'), 'packuswb': ('s16', '__builtin_wasm_narrow_u_i8x16_i16x8'),
                   'packssdw': ('s32', '__builtin_wasm_narrow_s_i16x8_i32x4')}[m]
        T = vt(src, 16); n = 16 // ELT_BYTES[src]
        mmop = any(is_mm(i, o) for o in ops)
        if mmop:   # mm: pack(a.lo64, b.lo64) -> gather the two low halves, narrow once
            h = n // 2; idx = ','.join(map(str, list(range(h)) + [n + k for k in range(h)] + [0] * (n - 2 * h)))
            return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; {T} c_=__builtin_shufflevector(a_,b_,{idx}); {self.W(i, ops[0], f"{nb}(c_,c_)")} }}']
        return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; {self.W(i, ops[0], f"{nb}(a_,b_)")} }}']

    def i_pmulhw(self, i, ops, *_): return self._mulh(i, ops, 's16', 's32', 16)
    def i_pmulhuw(self, i, ops, *_): return self._mulh(i, ops, 'u16', 'u32', 16)
    def _mulh(self, i, ops, e, w, sh):
        vs = self.vsz(i, ops); T = vt(e, vs); lo, hi = ('lo_', 'hi_')
        W4 = f'{w}x4'; sx = f'{e}x4'
        ext = lambda part, v: f'__builtin_convertvector(__builtin_shufflevector({v},{v},{"0,1,2,3" if part == "lo_" else "4,5,6,7"}),{W4})'
        return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; {W4} lo_={ext("lo_", "a_")}*{ext("lo_", "b_")}, hi_={ext("hi_", "a_")}*{ext("hi_", "b_")}; '
                f'{self.W(i, ops[0], f"__builtin_shufflevector(({T})lo_,({T})hi_,1,3,5,7,9,11,13,15)")} }}']
    def i_pmaddwd(self, i, ops, *_):
        vs = self.vsz(i, ops); T = vt('s16', vs)
        return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; {self.W(i, ops[0], "__builtin_wasm_dot_s_i32x4_i16x8(a_,b_)")} }}']
    def i_pmuludq(self, i, ops, *_):
        vs = self.vsz(i, ops); T = vt('u32', vs); n = vs // 4
        ev = ','.join(str(k) for k in range(0, n, 2)); TQ = f'u64x{n//2}'
        return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; '
                f'{self.W(i, ops[0], f"__builtin_convertvector(__builtin_shufflevector(a_,a_,{ev}),{TQ})*__builtin_convertvector(__builtin_shufflevector(b_,b_,{ev}),{TQ})")} }}']
    def i_psadbw(self, i, ops, *_):
        vs = self.vsz(i, ops); T = vt('u8', vs)
        return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; u8x16 d_=__builtin_elementwise_max(a_,b_)-__builtin_elementwise_min(a_,b_); '
                f'u32x4 s_=__builtin_wasm_extadd_pairwise_i16x8_u_i32x4(__builtin_wasm_extadd_pairwise_i8x16_u_i16x8(d_)); '
                f'{self.W(i, ops[0], "(u64x2)(__builtin_shufflevector(s_,s_-s_,0,4,4,4)+__builtin_shufflevector(s_,s_-s_,1,4,4,4))" if any(is_mm(i, o) for o in ops) else "(u64x2)(__builtin_shufflevector(s_,s_-s_,0,4,2,4)+__builtin_shufflevector(s_,s_-s_,1,4,3,4))")} }}']
    def i_pabsw(self, i, ops, *_):
        vs = self.vsz(i, ops); T = vt('s16', vs)
        return [f'{{ {T} a_={self.V(i, ops[1], T)}; {self.W(i, ops[0], "__builtin_elementwise_abs(a_)")} }}']
    def _hadd(self, i, ops, e):
        vs = self.vsz(i, ops, False); T = vt(e, vs); n = vs // ELT_BYTES[e]
        ev = ','.join(str(k) for k in range(0, 2 * n, 2)); od = ','.join(str(k) for k in range(1, 2 * n, 2))
        return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; {self.W(i, ops[0], f"__builtin_shufflevector(a_,b_,{ev})+__builtin_shufflevector(a_,b_,{od})")} }}']
    def i_phaddw(self, i, ops, *_): return self._hadd(i, ops, 'u16')
    def i_phaddd(self, i, ops, *_): return self._hadd(i, ops, 'u32')
    def i_pshufb(self, i, ops, *_):
        vs = self.vsz(i, ops); T = vt('u8', vs)
        if vs == 16: return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; {self.W(i, ops[0], "__builtin_wasm_swizzle_i8x16(a_,b_&(u8x16){0x8f,0x8f,0x8f,0x8f,0x8f,0x8f,0x8f,0x8f,0x8f,0x8f,0x8f,0x8f,0x8f,0x8f,0x8f,0x8f})")} }}']
        return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; {self.W(i, ops[0], f"pshufb{vs}(a_,b_)")} }}']
    def i_pshufd(self, i, ops, *_):
        im = ops[2].imm; s = ','.join(str((im >> (2 * k)) & 3) for k in range(4))
        return [f'{{ u32x4 a_={self.V(i, ops[1], "u32x4")}; {self.W(i, ops[0], f"__builtin_shufflevector(a_,a_,{s})")} }}']
    def i_pshuflw(self, i, ops, *_):
        im = ops[2].imm; s = ','.join(str((im >> (2 * k)) & 3) for k in range(4)) + ',4,5,6,7'
        return [f'{{ u16x8 a_={self.V(i, ops[1], "u16x8")}; {self.W(i, ops[0], f"__builtin_shufflevector(a_,a_,{s})")} }}']
    def i_pshufhw(self, i, ops, *_):
        im = ops[2].imm; s = '0,1,2,3,' + ','.join(str(4 + ((im >> (2 * k)) & 3)) for k in range(4))
        return [f'{{ u16x8 a_={self.V(i, ops[1], "u16x8")}; {self.W(i, ops[0], f"__builtin_shufflevector(a_,a_,{s})")} }}']
    def i_pshufw(self, i, ops, *_):
        im = ops[2].imm; s = ','.join(str((im >> (2 * k)) & 3) for k in range(4))
        return [f'{{ u16x4 a_={self.V(i, ops[1], "u16x4")}; {self.W(i, ops[0], f"__builtin_shufflevector(a_,a_,{s})", wide=False)} }}']
    def i_shufps(self, i, ops, *_):
        im = ops[2].imm
        s = f'{im&3},{(im>>2)&3},{4+((im>>4)&3)},{4+((im>>6)&3)}'
        return [f'{{ u32x4 a_={self.V(i, ops[0], "u32x4")}, b_={self.V(i, ops[1], "u32x4")}; {self.W(i, ops[0], f"__builtin_shufflevector(a_,b_,{s})")} }}']
    def i_unpcklpd(self, i, ops, *_):
        return [f'{{ u64x2 a_={self.V(i, ops[0], "u64x2")}, b_={self.V(i, ops[1], "u64x2")}; {self.W(i, ops[0], "__builtin_shufflevector(a_,b_,0,2)")} }}']
    def i_unpckhpd(self, i, ops, *_):
        return [f'{{ u64x2 a_={self.V(i, ops[0], "u64x2")}, b_={self.V(i, ops[1], "u64x2")}; {self.W(i, ops[0], "__builtin_shufflevector(a_,b_,1,3)")} }}']
    def i_psrldq(self, i, ops, *_):
        n = min(ops[1].imm, 16); idx = ','.join(str(n + k) for k in range(16))
        return [f'{{ u8x16 a_={self.V(i, ops[0], "u8x16")}; u8x16 z_=a_-a_; {self.W(i, ops[0], f"__builtin_shufflevector(a_,z_,{idx})")} }}']
    def i_pslldq(self, i, ops, *_):
        n = min(ops[1].imm, 16); idx = ','.join(str(16 + k - n) if k >= n else '0' for k in range(16))
        return [f'{{ u8x16 a_={self.V(i, ops[0], "u8x16")}; u8x16 z_=a_-a_; {self.W(i, ops[0], f"__builtin_shufflevector(z_,a_,{idx})")} }}']
    def i_pextrw(self, i, ops, *_):
        vs = self.vsz(i, ops[1:]); T = vt('u16', vs); lanes = vs // 2
        return [self.reg_wr(i.reg_name(ops[0].reg), f'(u32){self.V(i, ops[1], T)}[{ops[2].imm % lanes}]')]
    def i_pinsrw(self, i, ops, *_):
        vs = self.vsz(i, ops); T = vt('u16', vs); lanes = vs // 2
        v = f'(u16){self.reg_rd(i.reg_name(ops[1].reg))}' if ops[1].type == X.X86_OP_REG else f'LD16({self.addr(i, ops[1])})'
        return [f'{{ {T} a_={self.V(i, ops[0], T)}; a_[{ops[2].imm % lanes}]={v}; {self.W(i, ops[0], "a_")} }}']

    # ---- moves ----
    def _mov(self, i, ops, T=None):
        vs = 16
        return [self.W(i, ops[0], self.V(i, ops[1], 'u64x2'))]
    i_movdqa = i_movdqu = i_movaps = i_movups = i_movapd = i_movupd = i_lddqu = i_movntdq = i_movntps = lambda self, i, ops, *_: self._mov(i, ops)
    def i_movq(self, i, ops, *_):
        d, s = ops
        if is_mm(i, d): return [self.W(i, d, self.V(i, s, 'u64x1'), wide=False)] if (s.type == X.X86_OP_MEM or is_mm(i, s)) else [self.W(i, d, f'(u64x1){{ xmm[{regnum(i, s)}][0] }}', wide=False)]
        if is_xmm(i, d):
            if s.type == X.X86_OP_MEM: return [f'xmm[{regnum(i, d)}]=(u64x2){{LD64({self.addr(i, s)}),0}};']
            return [f'xmm[{regnum(i, d)}]=(u64x2){{xmm[{regnum(i, s)}][0],0}};']
        # store form
        if is_xmm(i, s): return [f'ST64({self.addr(i, d)},xmm[{regnum(i, s)}][0]);']
        return [f'ST64({self.addr(i, d)},mm[{regnum(i, s)}][0]);']
    def i_movntq(self, i, ops, *_): return [f'ST64({self.addr(i, ops[0])},mm[{regnum(i, ops[1])}][0]);']
    def i_movdq2q(self, i, ops, *_): return [f'mm[{regnum(i, ops[0])}]=(u64x1){{xmm[{regnum(i, ops[1])}][0]}};']
    def i_movd(self, i, ops, *_):
        d, s = ops
        if is_xmm(i, d) or is_mm(i, d):
            v = self.rd(i, s, 32)
            if is_xmm(i, d): return [f'xmm[{regnum(i, d)}]=(u64x2){{(u64)(u32)({v}),0}};']
            return [f'mm[{regnum(i, d)}]=(u64x1){{(u64)(u32)({v})}};']
        src = f'(u32)xmm[{regnum(i, s)}][0]' if is_xmm(i, s) else f'(u32)mm[{regnum(i, s)}][0]'
        return [self.wr(i, d, src, 32)]
    def i_movss(self, i, ops, *_):
        d, s = ops
        if is_xmm(i, d):
            if s.type == X.X86_OP_MEM: return [f'xmm[{regnum(i, d)}]=(u64x2){{LD32({self.addr(i, s)}),0}};']
            return [f'{{ u32x4 t_=(u32x4)xmm[{regnum(i, d)}]; t_[0]=((u32x4)xmm[{regnum(i, s)}])[0]; xmm[{regnum(i, d)}]=(u64x2)t_; }}']
        return [f'ST32({self.addr(i, d)},((u32x4)xmm[{regnum(i, s)}])[0]);']
    def sse_movsd(self, i, ops):
        d, s = ops
        if is_xmm(i, d):
            if s.type == X.X86_OP_MEM: return [f'xmm[{regnum(i, d)}]=(u64x2){{LD64({self.addr(i, s)}),0}};']
            return [f'xmm[{regnum(i, d)}][0]=xmm[{regnum(i, s)}][0];']
        return [f'ST64({self.addr(i, d)},xmm[{regnum(i, s)}][0]);']
    def i_movlps(self, i, ops, *_):
        d, s = ops
        if is_xmm(i, d): return [f'xmm[{regnum(i, d)}][0]={"LD64("+self.addr(i, s)+")" if s.type == X.X86_OP_MEM else f"xmm[{regnum(i, s)}][0]"};']
        return [f'ST64({self.addr(i, d)},xmm[{regnum(i, s)}][0]);']
    i_movlpd = i_movlps
    def i_movhps(self, i, ops, *_):
        d, s = ops
        if is_xmm(i, d): return [f'xmm[{regnum(i, d)}][1]=LD64({self.addr(i, s)});']
        return [f'ST64({self.addr(i, d)},xmm[{regnum(i, s)}][1]);']
    i_movhpd = i_movhps
    def i_movhlps(self, i, ops, *_): return [f'xmm[{regnum(i, ops[0])}][0]=xmm[{regnum(i, ops[1])}][1];']
    def i_movlhps(self, i, ops, *_): return [f'xmm[{regnum(i, ops[0])}][1]=xmm[{regnum(i, ops[1])}][0];']
    def i_emms(self, *_): return []
    def i_sfence(self, *_): return []
    def i_lfence(self, *_): return []
    def i_mfence(self, *_): return []
    i_prefetcht0 = i_prefetcht1 = i_prefetcht2 = i_prefetchnta = i_prefetchw = i_prefetch = lambda self, *_: []
    def i_ldmxcsr(self, *_): return []
    def i_stmxcsr(self, i, ops, *_): return [f'ST32({self.addr(i, ops[0])},0x1f80);']
    def i_xgetbv(self, *_): return ['eax=3; edx=0;']

    # ---- scalar / packed float conversion ----
    def i_cvttsd2si(self, i, ops, *_):
        s = f'ldf64v({self.V(i, ops[1], "u64x2")}[0])' if is_xmm(i, ops[1]) else f'ldf64({self.addr(i, ops[1])})'
        if is_xmm(i, ops[1]): s = f'u64tof64(xmm[{regnum(i, ops[1])}][0])'
        return [self.wr(i, ops[0], f'cvtt_d2i({s})', 32)]
    def i_cvttss2si(self, i, ops, *_):
        s = f'u32tof32(((u32x4)xmm[{regnum(i, ops[1])}])[0])' if is_xmm(i, ops[1]) else f'ldf32({self.addr(i, ops[1])})'
        return [self.wr(i, ops[0], f'cvtt_d2i((double)({s}))', 32)]
    def i_cvtdq2ps(self, i, ops, *_):
        return [f'{{ s32x4 a_={self.V(i, ops[1], "s32x4")}; {self.W(i, ops[0], "__builtin_convertvector(a_,f32x4)")} }}']
    def i_cvtdq2pd(self, i, ops, *_):
        return [f'{{ s32x4 a_={self.V(i, ops[1], "s32x4")}; {self.W(i, ops[0], "__builtin_convertvector(__builtin_shufflevector(a_,a_,0,1),f64x2)")} }}']
    def i_cvtps2pd(self, i, ops, *_):
        return [f'{{ f32x4 a_={self.V(i, ops[1], "f32x4")}; {self.W(i, ops[0], "__builtin_convertvector(__builtin_shufflevector(a_,a_,0,1),f64x2)")} }}']
    def i_cvtpd2ps(self, i, ops, *_):
        return [f'{{ f64x2 a_={self.V(i, ops[1], "f64x2")}; f32x2 h_=__builtin_convertvector(a_,f32x2); {self.W(i, ops[0], "__builtin_shufflevector(h_,h_-h_,0,1,2,3)")} }}']
    def i_cvttpd2dq(self, i, ops, *_):
        return [f'{{ f64x2 a_={self.V(i, ops[1], "f64x2")}; s32x2 h_=__builtin_convertvector(a_,s32x2); {self.W(i, ops[0], "__builtin_shufflevector(h_,h_-h_,0,1,2,3)")} }}']
    def i_cvtps2dq(self, i, ops, *_):
        return [f'{{ f32x4 a_={self.V(i, ops[1], "f32x4")}; {self.W(i, ops[0], "__builtin_convertvector(__builtin_elementwise_rint(a_),s32x4)")} }}']
    def i_sqrtps(self, i, ops, *_):
        return [f'{{ f32x4 a_={self.V(i, ops[1], "f32x4")}; {self.W(i, ops[0], "__builtin_elementwise_sqrt(a_)")} }}']
    # ---- scalar SSE/SSE2 float ----
    def _sf(self, i, op, d):   # read scalar float/double from xmm lane0 or memory
        if is_xmm(i, op): n = regnum(i, op); return f'u32tof32(((u32x4)xmm[{n}])[0])' if not d else f'u64tof64(xmm[{n}][0])'
        a = self.addr(i, op); return f'ldf64({a})' if d else f'ldf32({a})'
    def _sw(self, i, op, d, e):  # write lane0
        n = regnum(i, op); T = 'f64x2' if d else 'f32x4'
        return f'{{ {T} a_=({T})xmm[{n}]; a_[0]={e}; xmm[{n}]=(u64x2)a_; }}'
    def _sarith(self, i, ops, d, kind):
        a = self._sf(i, ops[0], d); b = self._sf(i, ops[1], d)
        T = 'double' if d else 'float'; sq = '__builtin_sqrt' if d else '__builtin_sqrtf'
        e = {'add': f'a__+b__', 'sub': 'a__-b__', 'mul': 'a__*b__', 'div': 'a__/b__',
             'min': '(a__<b__?a__:b__)', 'max': '(a__>b__?a__:b__)', 'sqrt': f'{sq}(b__)'}[kind]
        return [f'{{ {T} a__={a}; {T} b__={b}; {self._sw(i, ops[0], d, e)} }}']
    def _cmpf(self, i, ops, d):
        pass
    def i_ucomiss(self, i, ops, *_): return [f'FCOMI((double)({self._sf(i, ops[0], False)}),(double)({self._sf(i, ops[1], False)}));']
    def i_ucomisd(self, i, ops, *_): return [f'FCOMI({self._sf(i, ops[0], True)},{self._sf(i, ops[1], True)});']
    i_comiss = i_ucomiss; i_comisd = i_ucomisd
    def i_cvtsi2ss(self, i, ops, *_): return [self._sw(i, ops[0], False, f'(float)(s32){self.rd(i, ops[1], 32)}')]
    def i_cvtsi2sd(self, i, ops, *_): return [self._sw(i, ops[0], True, f'(double)(s32){self.rd(i, ops[1], 32)}')]
    def i_cvtss2sd(self, i, ops, *_): return [self._sw(i, ops[0], True, f'(double){self._sf(i, ops[1], False)}')]
    def i_cvtsd2ss(self, i, ops, *_): return [self._sw(i, ops[0], False, f'(float){self._sf(i, ops[1], True)}')]
    def i_cvtss2si(self, i, ops, *_): return [self.wr(i, ops[0], f'cvtt_d2i(__builtin_rint((double){self._sf(i, ops[1], False)}))', 32)]
    def i_cvtsd2si(self, i, ops, *_): return [self.wr(i, ops[0], f'cvtt_d2i(__builtin_rint({self._sf(i, ops[1], True)}))', 32)]
    def i_cvttps2dq(self, i, ops, *_):
        return [f'{{ f32x4 a_={self.V(i, ops[1], "f32x4")}; s32x4 r_; for(int k_=0;k_<4;k_++) r_[k_]=cvtt_d2i((double)a_[k_]); {self.W(i, ops[0], "r_")} }}']
    def i_unpcklps(self, i, ops, *_):
        return [f'{{ u32x4 a_={self.V(i, ops[0], "u32x4")}, b_={self.V(i, ops[1], "u32x4")}; {self.W(i, ops[0], "__builtin_shufflevector(a_,b_,0,4,1,5)")} }}']
    def i_unpckhps(self, i, ops, *_):
        return [f'{{ u32x4 a_={self.V(i, ops[0], "u32x4")}, b_={self.V(i, ops[1], "u32x4")}; {self.W(i, ops[0], "__builtin_shufflevector(a_,b_,2,6,3,7)")} }}']
    def i_pmovmskb(self, i, ops, *_):
        if is_xmm(i, ops[1]): return [self.wr(i, ops[0], f'(u32)__builtin_wasm_bitmask_i8x16((s8x16)xmm[{regnum(i, ops[1])}])', 32)]
        return [self.wr(i, ops[0], f'(u32)(__builtin_wasm_bitmask_i8x16((s8x16)__builtin_shufflevector((u8x8)mm[{regnum(i, ops[1])}],(u8x8)mm[{regnum(i, ops[1])}],0,1,2,3,4,5,6,7,0,1,2,3,4,5,6,7))&0xff)', 32)]
    def i_movmskps(self, i, ops, *_): return [self.wr(i, ops[0], f'(u32)__builtin_wasm_bitmask_i32x4((s32x4)xmm[{regnum(i, ops[1])}])', 32)]
    def i_movmskpd(self, i, ops, *_): return [self.wr(i, ops[0], f'(u32)__builtin_wasm_bitmask_i64x2((s64x2)xmm[{regnum(i, ops[1])}])', 32)]
    # Session 34: scalar reciprocal / MMX<->SSE conversions / shufpd / movq2dq (were UNIMPL; hit once CPUID reports SSE2)
    def i_rcpss(self, i, ops, *_): return [self._sw(i, ops[0], False, f'1.0f/{self._sf(i, ops[1], False)}')]
    def i_rsqrtss(self, i, ops, *_): return [self._sw(i, ops[0], False, f'1.0f/__builtin_sqrtf({self._sf(i, ops[1], False)})')]
    def _ps2pi(self, i, ops, rnd):   # mm <- 2 floats (low half of xmm / m64)
        src = f'((f32x4)xmm[{regnum(i, ops[1])}])' if is_xmm(i, ops[1]) else f'VLD(f32x2,{self.addr(i, ops[1])})'
        cv = (lambda k: f'(u32)cvtt_d2i(__builtin_rint((double)a_[{k}]))') if rnd else (lambda k: f'(u32)cvtt_d2i((double)a_[{k}])')
        return [f'{{ __typeof__({src}) a_={src}; u32x2 r_={{ {cv(0)}, {cv(1)} }}; mm[{regnum(i, ops[0])}]=(u64x1)r_; }}']
    def i_cvttps2pi(self, i, ops, *_): return self._ps2pi(i, ops, False)
    def i_cvtps2pi(self, i, ops, *_): return self._ps2pi(i, ops, True)
    def i_cvtpi2ps(self, i, ops, *_):
        n = regnum(i, ops[0])
        src = f'((u32x2)mm[{regnum(i, ops[1])}])' if not is_xmm(i, ops[1]) and ops[1].type == X.X86_OP_REG else f'VLD(u32x2,{self.addr(i, ops[1])})'
        return [f'{{ u32x2 s_={src}; f32x4 d_=(f32x4)xmm[{n}]; d_[0]=(float)(s32)s_[0]; d_[1]=(float)(s32)s_[1]; xmm[{n}]=(u64x2)d_; }}']
    def i_movq2dq(self, i, ops, *_): return [f'xmm[{regnum(i, ops[0])}]=(u64x2){{ mm[{regnum(i, ops[1])}][0], 0 }};']
    def i_shufpd(self, i, ops, *_):
        imm = int(ops[2].imm)
        return [f'{{ u64x2 a_={self.V(i, ops[0], "u64x2")}, b_={self.V(i, ops[1], "u64x2")}; {self.W(i, ops[0], f"__builtin_shufflevector(a_,b_,{imm & 1},{2 + ((imm >> 1) & 1)})")} }}']
    def i_rcpps(self, i, ops, *_): return [f'{{ f32x4 a_={self.V(i, ops[1], "f32x4")}; {self.W(i, ops[0], "1.0f/a_")} }}']
    def i_rsqrtps(self, i, ops, *_): return [f'{{ f32x4 a_={self.V(i, ops[1], "f32x4")}; {self.W(i, ops[0], "1.0f/__builtin_elementwise_sqrt(a_)")} }}']
    def i_movsldup(self, i, ops, *_): return [f'{{ u32x4 a_={self.V(i, ops[1], "u32x4")}; {self.W(i, ops[0], "__builtin_shufflevector(a_,a_,0,0,2,2)")} }}']
    def i_cmpps(self, i, ops, *_): return self._cmpgen(i, ops[:2], int(ops[2].imm), 'p', False)
    def i_cmppd(self, i, ops, *_): return self._cmpgen(i, ops[:2], int(ops[2].imm), 'p', True)
    def i_cmpss(self, i, ops, *_): return self._cmpgen(i, ops[:2], int(ops[2].imm), 's', False)
    def i_cmpsd(self, i, ops, *_):
        if len(ops) == 3 and ops[0].type == X.X86_OP_REG and is_xmm(i, ops[0]): return self._cmpgen(i, ops[:2], int(ops[2].imm), 's', True)
        raise AttributeError('cmpsd')
    PREDS = {'eq': 0, 'lt': 1, 'le': 2, 'unord': 3, 'neq': 4, 'nlt': 5, 'nle': 6, 'ord': 7}
    def _cmpgen(self, i, ops, pred, kind, d):
        P = ['a_==b_', 'a_<b_', 'a_<=b_', '(a_!=a_)|(b_!=b_)', 'a_!=b_', '!(a_<b_)', '!(a_<=b_)', '(a_==a_)&(b_==b_)'][pred]
        if kind == 's':
            T = 'double' if d else 'float'; U = 'u64' if d else 'u32'; VU = 'u64x2' if d else 'u32x4'
            a = self._sf(i, ops[0], d); b = self._sf(i, ops[1], d); n = regnum(i, ops[0])
            return [f'{{ {T} a_={a}, b_={b}; {VU} r_=({VU})xmm[{n}]; r_[0]=({P})?({U})-1:0; xmm[{n}]=(u64x2)r_; }}']
        T = 'f64x2' if d else 'f32x4'; VU = 's64x2' if d else 's32x4'
        P = ['a_==b_', 'a_<b_', 'a_<=b_', '(a_!=a_)|(b_!=b_)', 'a_!=b_', '!(a_<b_)', '!(a_<=b_)', '(a_==a_)&(b_==b_)'][pred]
        if pred in (5, 6): P = ['', '', '', '', '', '~(a_<b_)', '~(a_<=b_)', ''][pred]
        if pred == 3: P = '(a_!=a_)|(b_!=b_)'
        if pred == 7: P = '(a_==a_)&(b_==b_)'
        return [f'{{ {T} a_={self.V(i, ops[0], T)}, b_={self.V(i, ops[1], T)}; {self.W(i, ops[0], f"({VU})({P})")} }}']

    # ================= x87 =================
    def st(self, i, op):
        return f'ST({stn(i, op)})'
    def fmem(self, i, op):
        a = self.addr(i, op); sz = op.size
        if sz == 4: return f'((double)ldf32({a}))'
        if sz == 8: return f'ldf64({a})'
        if sz == 10: return f'ld_m80({a})'
        raise ValueError
    def i_fld(self, i, ops, *_):
        o = ops[0]
        v = self.st(i, o) if o.type == X.X86_OP_REG else self.fmem(i, o)
        return [f'{{ double v_={v}; FPUSH(v_); }}']
    def i_fild(self, i, ops, *_):
        o = ops[0]; b = o.size * 8
        return [f'FPUSH((double)({sx_t2(b)}){self.rd(i, o)});']
    def i_fld1(self, *_): return ['FPUSH(1.0);']
    def i_fldz(self, *_): return ['FPUSH(0.0);']
    def i_fldpi(self, *_): return ['FPUSH(3.14159265358979323846);']
    def i_fldl2e(self, *_): return ['FPUSH(1.44269504088896340736);']
    def i_fldl2t(self, *_): return ['FPUSH(3.32192809488736234787);']
    def i_fldlg2(self, *_): return ['FPUSH(0.30102999566398119521);']
    def i_fldln2(self, *_): return ['FPUSH(0.69314718055994530942);']
    def _fst(self, i, ops, pop):
        o = ops[0]
        if o.type == X.X86_OP_REG: L = [f'ST({stn(i, o)})=ST(0);']
        else:
            a = self.addr(i, o); sz = o.size
            L = [{4: f'stf32({a},(float)ST(0));', 8: f'stf64({a},ST(0));', 10: f'st_m80({a},ST(0));'}[sz]]
        if pop: L.append('FPOP();')
        return L
    def i_fst(self, i, ops, *_): return self._fst(i, ops, False)
    def i_fstp(self, i, ops, *_): return self._fst(i, ops, True)
    def _fist(self, i, ops, pop, trunc=False):
        o = ops[0]; b = o.size * 8; a = self.addr(i, o)
        fn = 'fist_trunc' if trunc else 'fist_round'
        L = [f'ST{b}({a},{fn}(ST(0),{b}));']
        if pop: L.append('FPOP();')
        return L
    def i_fist(self, i, ops, *_): return self._fist(i, ops, False)
    def i_fistp(self, i, ops, *_): return self._fist(i, ops, True)
    def i_fisttp(self, i, ops, *_): return self._fist(i, ops, True, True)
    def i_fxch(self, i, ops, *_):
        n = 1
        for o in ops:
            k = stn(i, o)
            if k: n = k
        return [f'{{ double t_=ST(0); ST(0)=ST({n}); ST({n})=t_; }}']
    def _arith(self, i, ops, base, pop, intform=False):
        if intform:
            o = ops[0]; src = f'(double)({sx_t2(o.size*8)}){self.rd(i, o)}'; dst = 'ST(0)'; dsts = 'ST(0)'
        elif len(ops) == 2:
            dsts = self.st(i, ops[0]); dst = dsts; src = self.st(i, ops[1])
        else:
            o = ops[0]
            if o.type == X.X86_OP_MEM: dsts = dst = 'ST(0)'; src = self.fmem(i, o)
            elif pop: dsts = dst = self.st(i, o); src = 'ST(0)'
            else: dsts = dst = 'ST(0)'; src = self.st(i, o)
        if not ops: dsts = dst = 'ST(1)'; src = 'ST(0)'   # faddp with no operand
        e = {'add': f'{dst}+{src}', 'sub': f'{dst}-{src}', 'subr': f'{src}-{dst}', 'mul': f'{dst}*{src}',
             'div': f'{dst}/{src}', 'divr': f'{src}/{dst}'}[base]
        L = [f'{{ double r_={e}; {dsts}=r_; }}']
        if pop: L.append('FPOP();')
        return L
    def __arith_gen(base):  # noqa
        def f(self, i, ops, *_): return self._arith(i, ops, base, False)
        def fp(self, i, ops, *_): return self._arith(i, ops, base, True)
        def fi(self, i, ops, *_): return self._arith(i, ops, base, False, True)
        return f, fp, fi
    i_fadd, i_faddp, i_fiadd = __arith_gen('add')
    i_fsub, i_fsubp, i_fisub = __arith_gen('sub')
    i_fsubr, i_fsubrp, i_fisubr = __arith_gen('subr')
    i_fmul, i_fmulp, i_fimul = __arith_gen('mul')
    i_fdiv, i_fdivp, i_fidiv = __arith_gen('div')
    i_fdivr, i_fdivrp, i_fidivr = __arith_gen('divr')
    def i_fchs(self, *_): return ['ST(0)=-ST(0);']
    def i_fabs(self, *_): return ['ST(0)=__builtin_fabs(ST(0));']
    def i_fsqrt(self, *_): return ['ST(0)=__builtin_sqrt(ST(0));']
    def i_frndint(self, *_): return ['ST(0)=fpu_rint(ST(0));']
    def i_fsin(self, *_): return ['ST(0)=__builtin_sin(ST(0));']
    def i_fcos(self, *_): return ['ST(0)=__builtin_cos(ST(0));']
    def i_fsincos(self, *_): return ['{ double v_=ST(0); ST(0)=__builtin_sin(v_); FPUSH(__builtin_cos(v_)); }']
    def i_fptan(self, *_): return ['ST(0)=__builtin_tan(ST(0)); FPUSH(1.0);']
    def i_fpatan(self, *_): return ['ST(1)=__builtin_atan2(ST(1),ST(0)); FPOP();']
    def i_fyl2x(self, *_): return ['ST(1)=ST(1)*__builtin_log2(ST(0)); FPOP();']
    def i_fyl2xp1(self, *_): return ['ST(1)=ST(1)*__builtin_log2(ST(0)+1.0); FPOP();']
    def i_f2xm1(self, *_): return ['ST(0)=__builtin_exp2(ST(0))-1.0;']
    def i_fscale(self, *_): return ['ST(0)=__builtin_ldexp(ST(0),(int)__builtin_trunc(ST(1)));']
    def i_fprem(self, *_): return ['ST(0)=__builtin_fmod(ST(0),ST(1)); fpu_sw&=~0x400;']
    def i_fprem1(self, *_): return ['ST(0)=__builtin_remainder(ST(0),ST(1)); fpu_sw&=~0x400;']
    def i_fxam(self, *_): return ['FXAM();']
    def i_ftst(self, *_): return ['FCOM(ST(0),0.0);']
    def i_fwait(self, *_): return []
    def i_fnop(self, *_): return []
    def i_fincstp(self, *_): return ['fpu_top=(fpu_top+1)&7;']
    def i_fdecstp(self, *_): return ['fpu_top=(fpu_top-1)&7;']
    def i_ffree(self, *_): return []
    def i_fninit(self, *_): return ['fpu_cw=0x37f; fpu_sw=0; fpu_top=0;']
    i_finit = i_fninit
    def i_fnclex(self, *_): return ['fpu_sw&=0x7f00;']
    def i_fnstcw(self, i, ops, *_): return [f'ST16({self.addr(i, ops[0])},fpu_cw);']
    def i_fldcw(self, i, ops, *_): return [f'fpu_cw=LD16({self.addr(i, ops[0])});']
    def i_fnstsw(self, i, ops, *_):
        v = '((fpu_sw&~0x3800)|(fpu_top<<11))'
        if ops[0].type == X.X86_OP_REG: return [f'eax=(eax&0xffff0000u)|{v};']
        return [f'ST16({self.addr(i, ops[0])},{v});']
    def i_fnstenv(self, i, ops, *_): return [f'FNSTENV({self.addr(i, ops[0])});']
    def i_fldenv(self, i, ops, *_): return [f'FLDENV({self.addr(i, ops[0])});']
    def _fcom(self, i, ops, pops, flags=False):
        o = ops[0] if ops else None
        if o is None: b = 'ST(1)'
        elif o.type == X.X86_OP_MEM: b = self.fmem(i, o)
        else: b = self.st(i, o)
        L = [f'FCOMI(ST(0),{b});' if flags else f'FCOM(ST(0),{b});']
        L += ['FPOP();'] * pops
        return L
    def i_fcom(self, i, ops, *_): return self._fcom(i, ops, 0)
    def i_fcomp(self, i, ops, *_): return self._fcom(i, ops, 1)
    def i_fcompp(self, i, ops, *_): return self._fcom(i, [], 2)
    def i_fucom(self, i, ops, *_): return self._fcom(i, ops, 0)
    def i_fucomp(self, i, ops, *_): return self._fcom(i, ops, 1)
    def i_fucompp(self, i, ops, *_): return self._fcom(i, [], 2)
    def i_fcomi(self, i, ops, *_): return self._fcom(i, ops[-1:], 0, True)
    def i_fcompi(self, i, ops, *_): return self._fcom(i, ops[-1:], 1, True)
    def i_fucomi(self, i, ops, *_): return self._fcom(i, ops[-1:], 0, True)
    def i_fucompi(self, i, ops, *_): return self._fcom(i, ops[-1:], 1, True)
    def _fcmov(self, i, ops, c):
        return [f'if({c}) ST(0)={self.st(i, ops[1])};']
    def i_fcmovb(self, i, ops, *_): return self._fcmov(i, ops, 'F_CF()')
    def i_fcmove(self, i, ops, *_): return self._fcmov(i, ops, 'F_ZF()')
    def i_fcmovbe(self, i, ops, *_): return self._fcmov(i, ops, '(F_CF()||F_ZF())')
    def i_fcmovu(self, i, ops, *_): return self._fcmov(i, ops, 'F_PF()')
    def i_fcmovnb(self, i, ops, *_): return self._fcmov(i, ops, '!F_CF()')
    def i_fcmovne(self, i, ops, *_): return self._fcmov(i, ops, '!F_ZF()')
    def i_fcmovnbe(self, i, ops, *_): return self._fcmov(i, ops, '!(F_CF()||F_ZF())')
    def i_fcmovnu(self, i, ops, *_): return self._fcmov(i, ops, '!F_PF()')

    # ================= misc integer =================
    def _dshift(self, i, ops, left):
        b = ops[0].size * 8; t = {16: 'u16', 32: 'u32'}[b]; w = {16: 'u32', 32: 'u64'}[b]
        cnt = self.rd(i, ops[2], 8)
        if left:
            core = f'r_=({t})((({w})a_<<n_)|((({w})s_)>>({b}-n_))); cf_=(a_>>({b}-n_))&1;'
        else:
            core = f'r_=({t})((({w})a_>>n_)|(({w})s_<<({b}-n_))); cf_=(a_>>(n_-1))&1;'
        return [f'{{ u32 n_=(u32)({cnt})&31; if(n_){{ {t} a_={self.rd(i, ops[0])}, s_={self.rd(i, ops[1], b)}, r_; u32 cf_; {core} '
                f'SETX({b},r_,cf_,(((a_^r_)>>{b-1})&1)); {self.wr(i, ops[0], "r_")} }} }}']
    def i_shld(self, i, ops, *_): return self._dshift(i, ops, True)
    def i_shrd(self, i, ops, *_): return self._dshift(i, ops, False)
    def i_cbw(self, i, ops, *_): return ['eax=(eax&0xffff0000u)|(u16)(s16)(s8)eax;']
    def i_clc(self, *_): return ['SETCF(0);']
    def i_stc(self, *_): return ['SETCF(1);']
    def i_cmc(self, *_): return ['SETCF(!F_CF());']
    def i_pushfd(self, *_): return ['{ u32 v_=GETFLAGS(); esp-=4; ST32(esp,v_); }']
    def i_popfd(self, *_): return ['{ u32 v_=LD32(esp); esp+=4; SETFLAGS(v_); }']
    def i_bts(self, i, ops, *_):
        b = ops[0].size * 8
        return [f'{{ u32 n_=(u32)({self.rd(i, ops[1], b)})&{b-1}; u32 v_={self.rd(i, ops[0])}; SETCF((v_>>n_)&1); {self.wr(i, ops[0], f"v_|(1u<<n_)")} }}']
    def i_btr(self, i, ops, *_):
        b = ops[0].size * 8
        return [f'{{ u32 n_=(u32)({self.rd(i, ops[1], b)})&{b-1}; u32 v_={self.rd(i, ops[0])}; SETCF((v_>>n_)&1); {self.wr(i, ops[0], f"v_&~(1u<<n_)")} }}']
    def i_btc(self, i, ops, *_):
        b = ops[0].size * 8
        return [f'{{ u32 n_=(u32)({self.rd(i, ops[1], b)})&{b-1}; u32 v_={self.rd(i, ops[0])}; SETCF((v_>>n_)&1); {self.wr(i, ops[0], f"v_^(1u<<n_)")} }}']
    def i_xadd(self, i, ops, *_):
        b = ops[0].size * 8; t = {8: 'u8', 16: 'u16', 32: 'u32'}[b]
        return [f'{{ {t} a_={self.rd(i, ops[0])}, b_={self.rd(i, ops[1])}, r_=a_+b_; SETF(CC_ADD,{b},r_,a_,b_); {self.wr(i, ops[1], "a_")} {self.wr(i, ops[0], "r_")} }}']
    def i_cmpxchg(self, i, ops, *_):
        b = ops[0].size * 8; t = {8: 'u8', 16: 'u16', 32: 'u32'}[b]
        acc = {8: 'al', 16: 'ax', 32: 'eax'}[b]
        return [f'{{ {t} d_={self.rd(i, ops[0])}, a_={self.reg_rd(acc)}, r_=a_-d_; SETF(CC_SUB,{b},r_,a_,d_); '
                f'if(a_==d_){{ {self.wr(i, ops[0], self.rd(i, ops[1]))} }} else {{ {self.reg_wr(acc, "d_")} }} }}']
    def i_loop(self, i, ops, m, *_): return [f'{{ ecx--; if(ecx) JMP_T({ops[0].imm}); }}']
    def i_loope(self, i, ops, m, *_): return [f'{{ ecx--; if(ecx&&F_ZF()) JMP_T({ops[0].imm}); }}']
    def i_loopne(self, i, ops, m, *_): return [f'{{ ecx--; if(ecx&&!F_ZF()) JMP_T({ops[0].imm}); }}']
    def i_salc(self, *_): return ['eax=(eax&0xffffff00u)|(F_CF()?0xff:0);']

def stn(i, op):
    import re
    m = re.search(r'(\d+)', i.reg_name(op.reg))
    return int(m.group(1)) if m else 0

def sx_t2(b): return {8: 's8', 16: 's16', 32: 's32', 64: 's64'}[b]
