#!/usr/bin/env python3
"""Static x86-32 -> C lifter (for later compilation to wasm32 with clang).

Model: wasm linear memory *is* the x86 address space (ELF loaded at its vaddr).
Registers are globals (declared in rt.h).  Flags are lazy (cc_* vars, see rt.h).
Every discovered function becomes `void f_XXXXXXXX(void)`; calls push a return
address on the emulated stack for fidelity, then call the C function directly.
"""
import sys, struct, collections
from elftools.elf.elffile import ELFFile
import capstone
from capstone import x86_const as X
from simd import SimdMixin

R32 = ['eax','ecx','edx','ebx','esp','ebp','esi','edi']
REGMAP = {}
for i, n in enumerate(R32):
    REGMAP[n] = (n, 0, 32)
    REGMAP[n[1:]] = (n, 0, 16)
for r in 'abcd':
    REGMAP[r+'l'] = ('e'+r+'x', 0, 8)
    REGMAP[r+'h'] = ('e'+r+'x', 8, 8)

CC = {  # condition -> expression
 'o':'F_OF()','no':'!F_OF()','b':'F_CF()','ae':'!F_CF()','e':'F_ZF()','ne':'!F_ZF()',
 'be':'(F_CF()||F_ZF())','a':'!(F_CF()||F_ZF())','s':'F_SF()','ns':'!F_SF()',
 'p':'F_PF()','np':'!F_PF()','l':'(F_SF()!=F_OF())','ge':'(F_SF()==F_OF())',
 'le':'(F_ZF()||(F_SF()!=F_OF()))','g':'(!F_ZF()&&(F_SF()==F_OF()))',
}
CCALIAS = {'nae':'b','c':'b','nc':'ae','nb':'ae','z':'e','nz':'ne','na':'be','nbe':'a',
           'pe':'p','po':'np','nge':'l','nl':'ge','ng':'le','nle':'g'}

def cc_of(m):
    m = m.lower()
    return CC[CCALIAS.get(m, m)]

class Image:
    def __init__(self, path):
        self.f = open(path, 'rb'); self.elf = ELFFile(self.f)
        self.segs = []
        for s in self.elf.iter_segments():
            if s['p_type'] == 'PT_LOAD':
                self.segs.append((s['p_vaddr'], s['p_memsz'], s.data(), s['p_flags']))
        t = self.elf.get_section_by_name('.init'); u = self.elf.get_section_by_name('.fini')
        self.text = (t['sh_addr'], u['sh_addr'] + u['sh_size'])
        p = self.elf.get_section_by_name('.plt')
        self.pltrange = (p['sh_addr'], p['sh_addr'] + p['sh_size'])
        self.entry = self.elf['e_entry']
        self.plt = self._plt()
        self.gotplt = self.elf.get_section_by_name('.got.plt')['sh_addr']
        self.exports = {}; self.initfn = None
        import os, json
        sc = os.path.splitext(path)[0] + '.json'
        if os.path.exists(sc):
            j = json.load(open(sc))
            for nm, a in j['imports'].items(): self.plt[a] = nm
            self.exports = {k: v for k, v in j['exports'].items() if self.in_text(v)}
            self.initfn = j['init']
    def read(self, addr, n):
        for va, ms, data, fl in self.segs:
            if va <= addr and addr + n <= va + ms:
                o = addr - va
                chunk = data[o:o+n]
                return chunk + b'\0' * (n - len(chunk))
        return None
    def u32(self, a):
        b = self.read(a, 4)
        return struct.unpack('<I', b)[0] if b else None
    def in_text(self, a):
        return self.text[0] <= a < self.text[1] and not (self.pltrange[0] <= a < self.pltrange[1])
    def _plt(self):
        """map plt stub address -> imported symbol name"""
        res = {}
        dynsym = self.elf.get_section_by_name('.dynsym')
        rel = self.elf.get_section_by_name('.rel.plt')
        got2name = {}
        for r in rel.iter_relocations():
            got2name[r['r_offset']] = dynsym.get_symbol(r['r_info_sym']).name
        plt = self.elf.get_section_by_name('.plt')
        a = plt['sh_addr']
        end = a + plt['sh_size']
        self.got2name = got2name
        while a < end:
            b = self.read(a, 6)
            if b[:2] == b'\xff\x25':       # jmp *got
                g = struct.unpack('<I', b[2:6])[0]
                if g in got2name: res[a] = got2name[g]
            elif b[:2] == b'\xff\xa3':     # PIC plt: jmp *disp32(%ebx), ebx = .got.plt
                g = (self.elf.get_section_by_name('.got.plt')['sh_addr'] + struct.unpack('<i', b[2:6])[0]) & 0xffffffff
                if g in got2name: res[a] = got2name[g]
            a += 1
        return res

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
md.detail = True

def sz_t(bits): return {8:'u8',16:'u16',32:'u32',64:'u64'}[bits]
def sx_t(bits): return {8:'s8',16:'s16',32:'s32',64:'s64'}[bits]
MASK = {8:'0xffu',16:'0xffffu',32:'0xffffffffu'}

class Lifter(SimdMixin):
    def __init__(self, img):
        self.img = img
        self.unimpl = collections.Counter()
        self.funcs = {}
    # ---------- operand helpers ----------
    def reg_rd(self, name):
        full, sh, w = REGMAP[name]
        if w == 32: return full
        if w == 16: return f'(u16){full}'
        if sh == 0: return f'(u8){full}'
        return f'(u8)({full}>>8)'
    def reg_wr(self, name, v):
        full, sh, w = REGMAP[name]
        if w == 32: return f'{full}=(u32)({v});'
        if w == 16: return f'{full}=({full}&0xffff0000u)|(u16)({v});'
        if sh == 0: return f'{full}=({full}&0xffffff00u)|(u8)({v});'
        return f'{full}=({full}&0xffff00ffu)|((u32)(u8)({v})<<8);'
    def addr(self, i, op):
        m = op.mem
        parts = []
        if m.base: parts.append(self.reg_rd(i.reg_name(m.base)))
        if m.index:
            r = self.reg_rd(i.reg_name(m.index))
            parts.append(r if m.scale == 1 else f'({r}*{m.scale}u)')
        if m.disp or not parts: parts.append(f'{m.disp & 0xffffffff}u')
        a = '+'.join(parts)
        if m.segment:
            sg = i.reg_name(m.segment)
            if sg in ('fs','gs'): a = f'{sg}_base+{a}'
        return f'(u32)({a})'
    def rd(self, i, op, bits=None):
        bits = bits or op.size * 8
        if op.type == X.X86_OP_REG: return self.reg_rd(i.reg_name(op.reg))
        if op.type == X.X86_OP_IMM: return f'({sz_t(bits)}){op.imm & ((1<<bits)-1)}u'
        if op.type == X.X86_OP_MEM: return f'LD{bits}({self.addr(i, op)})'
        raise ValueError
    def wr(self, i, op, v, bits=None):
        bits = bits or op.size * 8
        if op.type == X.X86_OP_REG: return self.reg_wr(i.reg_name(op.reg), v)
        if op.type == X.X86_OP_MEM: return f'ST{bits}({self.addr(i, op)},{v});'
        raise ValueError

    # ---------- lifting one instruction -> list of C lines ----------
    def lift(self, i, fn):
        m = i.mnemonic
        ops = i.operands
        a = i.address
        nxt = a + i.size
        o = []
        pre = ''
        # strip rep prefixes: handled for string ops
        rep = None
        parts = m.split()
        if parts[0] in ('rep', 'repe'): rep = X.X86_PREFIX_REP
        elif parts[0] == 'repne': rep = X.X86_PREFIX_REPNE
        if len(parts) > 1: m = parts[-1]
        fnc = getattr(self, 'i_' + m.replace('.', '_'), None)
        if fnc is None and m.startswith('set'): fnc = self.i_setcc
        elif fnc is None and m.startswith('cmov'): fnc = self.i_cmovcc
        elif fnc is None and m.startswith('j') and m != 'jmp': fnc = self.i_jcc
        if fnc is None:
            self.unimpl[m] += 1
            return [f'UNIMPL("{m}", 0x{a:x}); /* {i.mnemonic} {i.op_str} */']
        try:
            r = fnc(i, ops, m, nxt, fn, rep)
        except Exception as e:  # noqa
            self.unimpl[m + '!err'] += 1
            return [f'UNIMPL("{m}!{type(e).__name__}", 0x{a:x}); /* {i.mnemonic} {i.op_str} */']
        return r

    # ---- data movement ----
    def i_mov(self, i, ops, *_):
        return [self.wr(i, ops[0], self.rd(i, ops[1]))]
    def i_movzx(self, i, ops, *_):
        return [self.wr(i, ops[0], f'(u32){self.rd(i, ops[1])}')]
    def i_movsx(self, i, ops, *_):
        db = ops[0].size * 8; sb = ops[1].size * 8
        return [self.wr(i, ops[0], f'({sx_t(db)})({sx_t(sb)}){self.rd(i, ops[1])}')]
    def i_movsxd(self, i, ops, *_): return self.i_movsx(i, ops)
    def i_lea(self, i, ops, *_):
        return [self.wr(i, ops[0], self.addr(i, ops[1]))]
    def i_push(self, i, ops, *_):
        return [f'{{u32 v_={self.rd(i, ops[0], 32) if ops[0].type!=X.X86_OP_IMM else str(ops[0].imm & 0xffffffff)+"u"}; esp-=4; ST32(esp,v_);}}']
    def i_pop(self, i, ops, *_):
        return [f'{{u32 v_=LD32(esp); esp+=4; {self.wr(i, ops[0], "v_", 32)}}}']
    def i_xchg(self, i, ops, *_):
        b = ops[0].size * 8
        return [f'{{{sz_t(b)} t_={self.rd(i, ops[0])}; {self.wr(i, ops[0], self.rd(i, ops[1]))} {self.wr(i, ops[1], "t_")}}}']
    def i_nop(self, *_): return []
    def i_endbr32(self, *_): return []
    def i_leave(self, *_): return ['esp=ebp; ebp=LD32(esp); esp+=4;']
    def i_cdq(self, *_): return ['edx=(u32)((s32)eax>>31);']
    def i_cwde(self, *_): return ['eax=(u32)(s32)(s16)eax;']
    def i_cwd(self, *_): return ['edx=(edx&0xffff0000u)|(u16)((s16)eax>>15);']
    def i_cld(self, *_): return ['df=0;']
    def i_std(self, *_): return ['df=1;']
    def i_bswap(self, i, ops, *_):
        r = self.rd(i, ops[0]); return [self.wr(i, ops[0], f'__builtin_bswap32({r})')]

    # ---- ALU ----
    def _alu(self, i, ops, kind, store=True):
        b = ops[0].size * 8
        t = sz_t(b)
        d = self.rd(i, ops[0])
        s = self.rd(i, ops[1], b) if ops[1].type != X.X86_OP_IMM else \
            f'({t})' + str(ops[1].imm & ((1 << b) - 1)) + 'u'
        L = [f'{{{t} a_={d}, b_={s}, r_;']
        if kind == 'add': L += [f'r_=a_+b_; SETF(CC_ADD,{b},r_,a_,b_);']
        elif kind == 'sub': L += [f'r_=a_-b_; SETF(CC_SUB,{b},r_,a_,b_);']
        elif kind == 'adc': L += [f'{{u32 c_=F_CF(); r_=a_+b_+c_; SETX({b},r_,c_?(r_<=a_):(r_<a_),(((a_^r_)&(b_^r_))>>{b-1})&1);}}']
        elif kind == 'sbb': L += [f'{{u32 c_=F_CF(); r_=a_-b_-c_; SETX({b},r_,c_?(a_<=b_):(a_<b_),(((a_^b_)&(a_^r_))>>{b-1})&1);}}']
        elif kind == 'and': L += [f'r_=a_&b_; SETF(CC_LOGIC,{b},r_,a_,b_);']
        elif kind == 'or': L += [f'r_=a_|b_; SETF(CC_LOGIC,{b},r_,a_,b_);']
        elif kind == 'xor': L += [f'r_=a_^b_; SETF(CC_LOGIC,{b},r_,a_,b_);']
        elif kind == 'cmp': L += [f'r_=a_-b_; SETF(CC_SUB,{b},r_,a_,b_);']
        elif kind == 'test': L += [f'r_=a_&b_; SETF(CC_LOGIC,{b},r_,a_,b_);']
        if store and kind not in ('cmp', 'test'): L.append(self.wr(i, ops[0], 'r_'))
        L.append('}')
        return L
    def i_add(self, i, ops, *_): return self._alu(i, ops, 'add')
    def i_sub(self, i, ops, *_): return self._alu(i, ops, 'sub')
    def i_adc(self, i, ops, *_): return self._alu(i, ops, 'adc')
    def i_sbb(self, i, ops, *_): return self._alu(i, ops, 'sbb')
    def i_and(self, i, ops, *_): return self._alu(i, ops, 'and')
    def i_or(self, i, ops, *_): return self._alu(i, ops, 'or')
    def i_xor(self, i, ops, *_): return self._alu(i, ops, 'xor')
    def i_cmp(self, i, ops, *_): return self._alu(i, ops, 'cmp')
    def i_test(self, i, ops, *_): return self._alu(i, ops, 'test')
    def _incdec(self, i, ops, d):
        b = ops[0].size * 8; t = sz_t(b)
        op = '+' if d > 0 else '-'
        ov = f'(r_==({t})(1u<<{b-1}))' if d > 0 else f'(r_==({t})((1u<<{b-1})-1))'
        return [f'{{u32 c_=F_CF(); {t} r_={self.rd(i, ops[0])}{op}1; SETX({b},r_,c_,{ov}); {self.wr(i, ops[0], "r_")}}}']
    def i_inc(self, i, ops, *_): return self._incdec(i, ops, 1)
    def i_dec(self, i, ops, *_): return self._incdec(i, ops, -1)
    def i_neg(self, i, ops, *_):
        b = ops[0].size * 8; t = sz_t(b)
        return [f'{{{t} a_={self.rd(i, ops[0])}, r_=({t})(0-a_); SETF(CC_SUB,{b},r_,0,a_); {self.wr(i, ops[0], "r_")}}}']
    def i_not(self, i, ops, *_):
        return [self.wr(i, ops[0], f'~{self.rd(i, ops[0])}')]

    def _shift(self, i, ops, kind):
        b = ops[0].size * 8; t = sz_t(b); s = sx_t(b)
        cnt = self.rd(i, ops[1], 8) if len(ops) > 1 else '1'
        d = self.rd(i, ops[0])
        L = [f'{{u32 n_=(u32)({cnt})&31; {t} a_={d};', 'if(n_){ ' + f'{t} r_; u32 cf_,of_=0;']
        if kind == 'shl':
            L.append(f'r_=({t})(a_<<n_); cf_=(n_<={b})?((a_>>({b}-n_))&1):0; of_=((r_>>{b-1})&1)^cf_;')
        elif kind == 'shr':
            L.append(f'r_=({t})(a_>>n_); cf_=(a_>>(n_-1))&1; of_=(a_>>{b-1})&1;')
        elif kind == 'sar':
            L.append(f'r_=({t})(({s})a_>>n_); cf_=(({s})a_>>(n_-1))&1; of_=0;')
        L.append(f'SETX({b},r_,cf_,of_); {self.wr(i, ops[0], "r_")} }}')
        L.append('}')
        return L
    def i_shl(self, i, ops, *_): return self._shift(i, ops, 'shl')
    def i_sal(self, i, ops, *_): return self._shift(i, ops, 'shl')
    def i_shr(self, i, ops, *_): return self._shift(i, ops, 'shr')
    def i_sar(self, i, ops, *_): return self._shift(i, ops, 'sar')
    def _rot(self, i, ops, left):
        b = ops[0].size * 8; t = sz_t(b)
        cnt = self.rd(i, ops[1], 8) if len(ops) > 1 else '1'
        d = self.rd(i, ops[0])
        # flags: CF = bit rotated; OF approximated; ZF/SF untouched -> keep via explicit save
        if left:
            core = f'r_=({t})((a_<<k_)|(a_>>({b}-k_))); cf_=r_&1;'
        else:
            core = f'r_=({t})((a_>>k_)|(a_<<({b}-k_))); cf_=(r_>>{b-1})&1;'
        return [f'{{u32 n_=(u32)({cnt})&31; if(n_){{ {t} a_={d}, r_; u32 k_=n_%{b}, cf_; if(k_==0){{ r_=a_; cf_={"a_&1" if left else f"(a_>>{b-1})&1"}; }} else {{ {core} }} '
                f'RFLAGS_ROT({b},cf_,r_,{1 if left else 0}); {self.wr(i, ops[0], "r_")} }} }}']
    def i_rol(self, i, ops, *_): return self._rot(i, ops, True)
    def i_ror(self, i, ops, *_): return self._rot(i, ops, False)

    def i_imul(self, i, ops, *_):
        b = ops[0].size * 8
        if len(ops) == 1:
            sz = b
            if sz == 32:
                return [f'{{s64 r_=(s64)(s32)eax*(s64)(s32){self.rd(i, ops[0])}; eax=(u32)r_; edx=(u32)(r_>>32); SETMUL(r_!=(s64)(s32)r_);}}']
            if sz == 16:
                return [f'{{s32 r_=(s32)(s16)eax*(s32)(s16){self.rd(i, ops[0])}; eax=(eax&0xffff0000u)|(u16)r_; edx=(edx&0xffff0000u)|(u16)(r_>>16); SETMUL(r_!=(s32)(s16)r_);}}']
            return [f'{{s32 r_=(s32)(s8)(u8)eax*(s32)(s8){self.rd(i, ops[0])}; eax=(eax&0xffff0000u)|(u16)r_; SETMUL(r_!=(s32)(s8)r_);}}']
        if len(ops) == 2: x, y = ops[0], ops[1]
        else: x, y = ops[1], ops[2]
        if b == 32:
            return [f'{{s64 r_=(s64)(s32){self.rd(i, x)}*(s64)(s32){self.rd(i, y, 32)}; {self.wr(i, ops[0], "(u32)r_")} SETMUL(r_!=(s64)(s32)r_);}}']
        return [f'{{s32 r_=(s32)({sx_t(b)}){self.rd(i, x)}*(s32)({sx_t(b)}){self.rd(i, y, b)}; {self.wr(i, ops[0], "(u32)r_")} SETMUL(r_!=(s32)({sx_t(b)})r_);}}']
    def i_mul(self, i, ops, *_):
        b = ops[0].size * 8
        if b == 32:
            return [f'{{u64 r_=(u64)eax*(u64){self.rd(i, ops[0])}; eax=(u32)r_; edx=(u32)(r_>>32); SETMUL(edx!=0);}}']
        if b == 16:
            return [f'{{u32 r_=(u32)(u16)eax*(u32){self.rd(i, ops[0])}; eax=(eax&0xffff0000u)|(u16)r_; edx=(edx&0xffff0000u)|(u16)(r_>>16); SETMUL((r_>>16)!=0);}}']
        return [f'{{u32 r_=(u32)(u8)eax*(u32){self.rd(i, ops[0])}; eax=(eax&0xffff0000u)|(u16)r_; SETMUL((r_>>8)!=0);}}']
    def i_div(self, i, ops, *_):
        b = ops[0].size * 8
        if b == 32:
            return [f'{{u32 d_={self.rd(i, ops[0])}; if(!d_) TRAP_DIV(); u64 n_=((u64)edx<<32)|eax; eax=(u32)(n_/d_); edx=(u32)(n_%d_);}}']
        if b == 16:
            return [f'{{u32 d_={self.rd(i, ops[0])}; if(!d_) TRAP_DIV(); u32 n_=((u32)(u16)edx<<16)|(u16)eax; eax=(eax&0xffff0000u)|(u16)(n_/d_); edx=(edx&0xffff0000u)|(u16)(n_%d_);}}']
        return [f'{{u32 d_={self.rd(i, ops[0])}; if(!d_) TRAP_DIV(); u32 n_=(u16)eax; eax=(eax&0xffff0000u)|(u8)(n_/d_)|((u32)(u8)(n_%d_)<<8);}}']
    def i_idiv(self, i, ops, *_):
        b = ops[0].size * 8
        if b == 32:
            return [f'{{s32 d_=(s32){self.rd(i, ops[0])}; if(!d_) TRAP_DIV(); s64 n_=(s64)(((u64)edx<<32)|eax); eax=(u32)(s32)(n_/d_); edx=(u32)(s32)(n_%d_);}}']
        if b == 16:
            return [f'{{s32 d_=(s16){self.rd(i, ops[0])}; if(!d_) TRAP_DIV(); s32 n_=(s32)(((u32)(u16)edx<<16)|(u16)eax); eax=(eax&0xffff0000u)|(u16)(n_/d_); edx=(edx&0xffff0000u)|(u16)(n_%d_);}}']
        return [f'{{s32 d_=(s8){self.rd(i, ops[0])}; if(!d_) TRAP_DIV(); s32 n_=(s16)eax; eax=(eax&0xffff0000u)|(u8)(n_/d_)|((u32)(u8)(n_%d_)<<8);}}']

    def i_setcc(self, i, ops, m, *_):
        return [self.wr(i, ops[0], f'({cc_of(m[3:])})?1:0')]
    def i_cmovcc(self, i, ops, m, *_):
        return [f'if({cc_of(m[4:])}){{ {self.wr(i, ops[0], self.rd(i, ops[1]))} }}']

    def i_bt(self, i, ops, *_):
        b = ops[0].size * 8
        return [f'{{u32 n_=(u32)({self.rd(i, ops[1], b)})&{b-1}; SETCF(({self.rd(i, ops[0])}>>n_)&1);}}']
    def i_bsf(self, i, ops, *_):
        return [f'{{u32 v_={self.rd(i, ops[1])}; if(v_){{ {self.wr(i, ops[0], "__builtin_ctz(v_)")} SETZF(0);}} else SETZF(1);}}']
    def i_bsr(self, i, ops, *_):
        return [f'{{u32 v_={self.rd(i, ops[1])}; if(v_){{ {self.wr(i, ops[0], "31-__builtin_clz(v_)")} SETZF(0);}} else SETZF(1);}}']
    def i_sahf(self, *_): return ['SAHF();']
    def i_lahf(self, *_): return ['LAHF();']
    def i_cpuid(self, *_): return ['CPUID();']
    def i_rdtsc(self, *_): return ['RDTSC();']
    def i_pause(self, *_): return []

    # ---- string ops ----
    def _str(self, i, ops, m, nxt, fn, rep, kind):
        b = {'b':8,'w':16,'d':32}[m[-1]]; t = sz_t(b); step = b // 8
        body = {
            'movs': f'ST{b}(edi,LD{b}(esi)); esi+=D_*{step}; edi+=D_*{step};',
            'stos': f'ST{b}(edi,({t})eax); edi+=D_*{step};',
            'lods': f'{{ {t} v_=LD{b}(esi); {self.reg_wr({8:"al",16:"ax",32:"eax"}[b], "v_")} }} esi+=D_*{step};',
            'cmps': f'{{ {t} a_=LD{b}(esi), b_=LD{b}(edi), r_=a_-b_; SETF(CC_SUB,{b},r_,a_,b_); esi+=D_*{step}; edi+=D_*{step}; }}',
            'scas': f'{{ {t} a_=({t})eax, b_=LD{b}(edi), r_=a_-b_; SETF(CC_SUB,{b},r_,a_,b_); edi+=D_*{step}; }}',
        }[kind]
        if rep is None:
            return [f'{{ s32 D_=df?-1:1; {body} }}']
        cond = ''
        if kind in ('cmps', 'scas'):
            cond = ' if(F_ZF()==0) break;' if rep == X.X86_PREFIX_REP else ' if(F_ZF()!=0) break;'
        return [f'{{ s32 D_=df?-1:1; while(ecx){{ {body} ecx--;{cond} }} }}']
    def i_movsb(self, i, ops, m, nxt, fn, rep): return self._str(i, ops, m, nxt, fn, rep, 'movs')
    def i_movsw(self, i, ops, m, nxt, fn, rep): return self._str(i, ops, m, nxt, fn, rep, 'movs')
    def i_movsd(self, i, ops, m, nxt, fn, rep):
        if ops and not (ops[0].type == X.X86_OP_MEM and ops[1].type == X.X86_OP_MEM): return self.sse_movsd(i, ops)
        return self._str(i, ops, m, nxt, fn, rep, 'movs')
    def i_stosb(self, i, ops, m, nxt, fn, rep): return self._str(i, ops, m, nxt, fn, rep, 'stos')
    def i_stosw(self, i, ops, m, nxt, fn, rep): return self._str(i, ops, m, nxt, fn, rep, 'stos')
    def i_stosd(self, i, ops, m, nxt, fn, rep): return self._str(i, ops, m, nxt, fn, rep, 'stos')
    def i_lodsb(self, i, ops, m, nxt, fn, rep): return self._str(i, ops, m, nxt, fn, rep, 'lods')
    def i_lodsd(self, i, ops, m, nxt, fn, rep): return self._str(i, ops, m, nxt, fn, rep, 'lods')
    def i_cmpsb(self, i, ops, m, nxt, fn, rep): return self._str(i, ops, m, nxt, fn, rep, 'cmps')
    def i_scasb(self, i, ops, m, nxt, fn, rep): return self._str(i, ops, m, nxt, fn, rep, 'scas')

    # ---- control flow (these return lines with GOTO/CALL markers resolved by the driver) ----
    def i_jmp(self, i, ops, m, nxt, fn, rep):
        o = ops[0]
        if o.type == X.X86_OP_IMM:
            return [f'JMP_T({o.imm});']
        return [f'JMP_IND({self.rd(i, o, 32)}, 0x{i.address:x});']
    def i_jcc(self, i, ops, m, nxt, fn, rep):
        o = ops[0]
        if m in ('jecxz',): c = '(ecx==0)'
        elif m == 'jcxz': c = '((u16)ecx==0)'
        else: c = cc_of(m[1:])
        return [f'if({c}) JMP_T({o.imm});']
    def i_call(self, i, ops, m, nxt, fn, rep):
        o = ops[0]
        if o.type == X.X86_OP_IMM:
            if o.imm == nxt: return [f'esp-=4; ST32(esp,{nxt}u);']   # call .+5 (get-pc idiom): just push the address
            return [f'CALL_T({o.imm},{nxt});']
        return [f'CALL_IND({self.rd(i, o, 32)},{nxt});']
    def i_ret(self, i, ops, *_):
        n = ops[0].imm if ops else 0
        return [f'RET({n});']
    def i_hlt(self, *_): return ['TRAP_HLT();']
    def i_ud2(self, *_): return ['TRAP_HLT();']
    def i_int3(self, *_): return ['TRAP_HLT();']
    def i_int(self, i, ops, *_): return [f'SYSCALL_INT({ops[0].imm});']
    def i_sysenter(self, *_): return ['SYSCALL_INT(0x80);']

# ---------- discovery ----------
FLOW_END = ('jmp', 'ret', 'retf', 'hlt', 'ud2', 'int3')

def disasm_at(img, addr, cache):
    ins = cache.get(addr)
    if ins is None:
        b = img.read(addr, 16)
        for ins in md.disasm(b, addr, 1):
            break
        else:
            ins = False
        cache[addr] = ins
    return ins
