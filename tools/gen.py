#!/usr/bin/env python3
"""Driver: discover functions in the ELF, lift to C, write chunked .c files + dispatch tables."""
import sys, os, re, argparse, collections
sys.path.insert(0, os.path.dirname(__file__))
from lifter import *
import dispatch_table, tailcall, directgoto

NORETURN = {'exit', '_exit', 'abort', '__stack_chk_fail', '__assert_fail', '__cxa_pure_virtual',
            'pthread_exit', '__longjmp_chk', 'longjmp', '_longjmp', 'siglongjmp', 'g_assertion_message',
            '__chk_fail', 'g_error', '__fortify_fail'}

def discover(img, seeds, cache, known=frozenset()):
    funcs = set(seeds) | set(known)
    work = list(seeds)
    bodies = {}
    while work:
        f = work.pop()
        if f in bodies or not img.in_text(f):
            continue
        body = {}          # addr -> insn
        q = [f]
        while q:
            a = q.pop(); hist = []
            while True:
                if a in body or not img.in_text(a): break
                ins = disasm_at(img, a, cache)
                if not ins: break
                body[a] = ins
                hist.append(ins)
                m = ins.mnemonic.split()[-1]
                if m == 'jmp' and len(hist) >= 3:
                    tb = pic_table(img, ins, hist[-2], hist[-3])
                    if tb: q.extend(t for t in tb if t not in body)
                nxt = a + ins.size
                ops = ins.operands
                if m in ('mov', 'push', 'lea') and ops:
                    for o in ops:
                        v = None
                        if o.type == X.X86_OP_IMM: v = o.imm & 0xffffffff
                        elif o.type == X.X86_OP_MEM and m == 'lea' and o.mem.base == 0 and o.mem.index == 0: v = o.mem.disp & 0xffffffff
                        elif o.type == X.X86_OP_MEM and m == 'lea' and o.mem.base == X.X86_REG_EBX and o.mem.index == 0: v = (img.gotplt + o.mem.disp) & 0xffffffff
                        if v is not None and img.in_text(v) and v not in img.plt and v not in funcs and v >= img.text[0] and looks_like_start(img, v):
                            funcs.add(v); work.append(v)
                if m == 'call':
                    if ops[0].type == X.X86_OP_IMM:
                        t = ops[0].imm
                        if img.in_text(t) and t not in img.plt and t not in funcs:
                            funcs.add(t); work.append(t)
                        if t in img.plt and img.plt[t] in NORETURN: break
                elif m == 'jmp':
                    if ops[0].type == X.X86_OP_IMM:
                        q.append(ops[0].imm)
                    break
                elif m.startswith('j') and ops and ops[0].type == X.X86_OP_IMM:
                    q.append(ops[0].imm)
                elif m in ('ret', 'retf', 'hlt', 'ud2', 'int3'):
                    break
                a = nxt
        # resolve jump tables for indirect jmps
        for a, ins in list(body.items()):
            if ins.mnemonic == 'jmp' and ins.operands[0].type == X.X86_OP_MEM:
                tbl = jump_table(img, ins, f)
                if tbl:
                    for t in tbl:
                        if t not in body: q.append(t)
        # second sweep for table targets
        while q:
            a = q.pop(); hist = []
            while True:
                if a in body or not img.in_text(a): break
                ins = disasm_at(img, a, cache)
                if not ins: break
                body[a] = ins
                hist.append(ins)
                m = ins.mnemonic.split()[-1]; ops = ins.operands
                if m == 'jmp' and len(hist) >= 3:
                    tb = pic_table(img, ins, hist[-2], hist[-3])
                    if tb: q.extend(t for t in tb if t not in body)
                if m == 'call' and ops[0].type == X.X86_OP_IMM:
                    t = ops[0].imm
                    if img.in_text(t) and t not in img.plt and t not in funcs:
                        funcs.add(t); work.append(t)
                elif m == 'jmp':
                    if ops[0].type == X.X86_OP_IMM: q.append(ops[0].imm)
                    elif ops[0].type == X.X86_OP_MEM:
                        tbl = jump_table(img, ins, f)
                        if tbl: q.extend(t for t in tbl if t not in body)
                    break
                elif m.startswith('j') and ops and ops[0].type == X.X86_OP_IMM: q.append(ops[0].imm)
                elif m in ('ret', 'retf', 'hlt', 'ud2', 'int3'): break
                a += ins.size
        bodies[f] = body
    return funcs, bodies


def looks_like_start(img, v):
    if v % 16 == 0: return True
    hb = img.read(v, 4)
    if hb and bytes(hb) in (b'\x81\x44\x24\x04', b'\x83\x44\x24\x04', b'\x81\x6c\x24\x04', b'\x83\x6c\x24\x04'): return True   # this-adjusting vtable thunk
    b5 = img.read(v - 5, 1)
    if b5 and b5[0] == 0xe9 and any(0 <= e - v < 0x400 for e in img.exports.values()): return True
    pb = img.read(v - 1, 1)
    return bool(pb) and pb[0] in (0xc3, 0x90, 0xcc)

def pic_table(img, ins, p1, p2):
    """jmp R preceded by `add R, ebx` and `mov R,[ebx+i*4+disp]` (GOT-relative switch)."""
    if not (p1 and p2 and ins.operands[0].type == X.X86_OP_REG): return None
    R = ins.operands[0].reg
    if p1.mnemonic != 'add' or len(p1.operands) != 2 or p1.operands[0].type != X.X86_OP_REG or p1.operands[0].reg != R: return None
    if p1.operands[1].type != X.X86_OP_REG or p1.operands[1].reg != X.X86_REG_EBX: return None
    if p2.mnemonic != 'mov' or p2.operands[0].type != X.X86_OP_REG or p2.operands[0].reg != R or p2.operands[1].type != X.X86_OP_MEM: return None
    m = p2.operands[1].mem
    if m.base != X.X86_REG_EBX or not m.index or m.scale != 4: return None
    got = img.elf.get_section_by_name('.got.plt')['sh_addr']
    base = (got + m.disp) & 0xffffffff
    res = []
    for k in range(0, 512):
        v = img.u32(base + 4 * k)
        if v is None: break
        t = (v + got) & 0xffffffff
        if not img.in_text(t) or abs(t - ins.address) > 0x8000: break
        res.append(t)
    return res or None

def jump_table(img, ins, fstart):
    m = ins.operands[0].mem
    if m.base or not m.index or m.scale != 4: return None
    base = m.disp & 0xffffffff
    res = []
    for k in range(0, 4096):
        v = img.u32(base + 4 * k)
        if v is None or not img.in_text(v): break
        if abs(v - ins.address) > 0x40000: break
        res.append(v)
    return res or None

def seeds_from_data(img):
    s = set()
    seeds_extra = [img.elf.get_section_by_name(n)['sh_addr'] for n in ('.init', '.fini')]
    s.update(seeds_extra)
    for name in ('.data.rel.ro', '.rodata', '.data', '.init_array', '.fini_array', '.ctors', '.dtors'):
        sec = img.elf.get_section_by_name(name)
        if not sec: continue
        d = sec.data()
        for o in range(0, len(d) - 3, 4):
            v = struct.unpack_from('<I', d, o)[0]
            if img.in_text(v) and (name != '.rodata' or looks_like_start(img, v)): s.add(v)
    return s

def fixup(lines, fn, funcs, img, leaders, table_cache):
    out = []
    for ln in lines:
        def callt(mo):
            t = int(mo.group(1)); ret = int(mo.group(2))
            if t in img.plt:
                nm = img.plt[t]
                return f'esp-=4; ST32(esp,{ret}u); imp_{nm}(); esp+=4;' + ('NORET();' if nm in NORETURN else '')
            if t in funcs: return f'esp-=4; ST32(esp,{ret}u); f_{t:08x}();'
            return f'UNIMPL("call_unknown", 0x{t:x});'
        def jmpt(mo):
            t = int(mo.group(1))
            if t in img.plt:
                return '{ imp_%s(); RET(0); }' % img.plt[t]
            if t in funcs and t != fn and t not in leaders:
                return '{ f_%08x(); return; }' % t
            if t in leaders: return f'goto L_{t:08x};'
            return f'UNIMPL("jmp_unknown", 0x{t:x});'
        ln = re.sub(r'CALL_T\((\d+),(\d+)\);', callt, ln)
        ln = re.sub(r'JMP_T\((\d+)\);', jmpt, ln)
        ln = re.sub(r'CALL_IND\((.*),(\d+)\);', lambda mo: f'{{u32 t_={mo.group(1)}; esp-=4; ST32(esp,{mo.group(2)}u); call_ind(t_);}}', ln)
        out.append(ln)
    return out

TRACE = False
NOFLAGOPT = bool(os.environ.get('NOFLAGOPT'))
TRACE_FUNCS = False
import capstone.x86_const as XC
_FL = ['CF', 'PF', 'AF', 'ZF', 'SF', 'OF']
def _fmask(eflags, kinds):
    m = 0
    for b, n in enumerate(_FL):
        for k in kinds:
            if eflags & getattr(XC, f'X86_EFLAGS_{k}_{n}'): m |= 1 << b
    return m
ALLF = 63
def flag_rw(ins):
    mn = ins.mnemonic.split()[-1]
    if mn in ('pushf', 'pushfd', 'lahf', 'int', 'int3', 'into', 'iret', 'iretd', 'syscall', 'sysenter') or mn.startswith('fcmov'): return ALLF, 0
    if mn in ('popf', 'popfd', 'sahf'): return 0, 0       # never strip, never claim kill
    return _fmask(ins.eflags, ('TEST',)), _fmask(ins.eflags, ('MODIFY', 'RESET', 'SET', 'UNDEFINED'))

def dead_flag_writers(body, funcs_plt=None):
    """addresses of instructions whose flag writes are never read (backward liveness over body)."""
    addrs = sorted(body)
    info = {a: flag_rw(body[a]) for a in addrs}
    live_in = {a: ALLF for a in addrs}
    changed = True
    while changed:
        changed = False
        for a in reversed(addrs):
            ins = body[a]; mn = ins.mnemonic.split()[-1]; r, w = info[a]
            nxt = a + ins.size
            ops = ins.operands
            if mn in ('ret', 'retf', 'hlt', 'ud2'): out = 0
            elif mn == 'call': out = 0
            elif mn == 'jmp': out = live_in.get(ops[0].imm, ALLF) if ops and ops[0].type == X.X86_OP_IMM else ALLF
            elif mn.startswith('j') and ops and ops[0].type == X.X86_OP_IMM:
                out = live_in.get(ops[0].imm, ALLF) | live_in.get(nxt, ALLF)
            else: out = live_in.get(nxt, ALLF)
            if mn in ('popf', 'popfd', 'sahf', 'cld', 'std', 'clc', 'stc', 'cmc'): out |= ALLF
            li = r | (out & ~w)
            if li != live_in[a]: live_in[a] = li; changed = True
    dead = set()
    for a in addrs:
        ins = body[a]; mn = ins.mnemonic.split()[-1]; r, w = info[a]
        if not w or mn in ('popf', 'popfd', 'sahf', 'cld', 'std', 'clc', 'stc', 'cmc'): continue
        nxt = a + ins.size; ops = ins.operands
        if mn in ('ret', 'retf', 'hlt', 'ud2') or mn == 'call': out = 0
        elif mn == 'jmp': out = live_in.get(ops[0].imm, ALLF) if ops and ops[0].type == X.X86_OP_IMM else ALLF
        elif mn.startswith('j') and ops and ops[0].type == X.X86_OP_IMM: out = live_in.get(ops[0].imm, ALLF) | live_in.get(nxt, ALLF)
        else: out = live_in.get(nxt, ALLF)
        if not (w & out): dead.add(a)
    return dead

_SETTERS = ('SETF(', 'SETX(', 'SETCF(', 'SETZF(', 'SETMUL(', 'RFLAGS_ROT(', 'SETFL(', 'FCOMI(')
def strip_flag_sets(line):
    if 'F_ZF()' in line and 'while(ecx)' in line: return line   # rep cmps/scas read ZF internally
    out = []; i = 0; n = len(line)
    while i < n:
        hit = None
        for t in _SETTERS:
            if line.startswith(t, i) and (i == 0 or not (line[i-1].isalnum() or line[i-1] == '_')): hit = t; break
        if not hit: out.append(line[i]); i += 1; continue
        j = i + len(hit); depth = 1
        while j < n and depth:
            if line[j] == '(': depth += 1
            elif line[j] == ')': depth -= 1
            j += 1
        if j < n and line[j] == ';': j += 1
        i = j; out.append(';')
    return ''.join(out)

SJ_RE = re.compile(r'(esp-=4; ST32\(esp,(\d+)u\); imp__setjmp\(\); esp\+=\d+;)')
def sjlj_wrap(txt, f):
    """functions calling _setjmp become f_X(){sj_run(f_X_sjb);}; the body gets resume labels after each setjmp call (see runtime/sjlj.cpp)"""
    rets = [int(m[1]) for m in SJ_RE.findall(txt)]
    if not rets: return txt
    txt = SJ_RE.sub(lambda m: m.group(1) + f' SJ_{int(m.group(2)):08x}:;', txt)
    cases = ''.join(f'case {r}u: goto SJ_{r:08x};' for r in rets)
    hdr = f'void f_{f:08x}(void){{ CCVARS;'
    assert txt.startswith(hdr), txt[:80]
    pre = 'void sj_run(void(*)(void)); extern u32 sj_resume;\n'
    return (pre + f'void f_{f:08x}_sjb(void){{ CCVARS; if(sj_resume){{ u32 r_=sj_resume; sj_resume=0; switch(r_){{ {cases} default: break; }} }}'
            + txt[len(hdr):] + f'\nvoid f_{f:08x}(void){{ sj_run(f_{f:08x}_sjb); }}')

def emit_function(L, img, f, body, funcs, mask_for_ind):
    # Session 56: branches to an address inside the same function become direct gotos (tools/directgoto.py) instead of `pc_=X; goto D_`
    return directgoto.rewrite(sjlj_wrap(emit_function0(L, img, f, body, funcs, mask_for_ind), f))[0]

def emit_function0(L, img, f, body, funcs, mask_for_ind):
    leaders = {f}
    e2i = {a + i.size: i for a, i in body.items()}
    def pic(ins):
        p1 = e2i.get(ins.address); p2 = e2i.get(p1.address) if p1 else None
        return pic_table(img, ins, p1, p2)
    for a, ins in body.items():
        if ins.mnemonic == 'jmp':
            tb = pic(ins)
            if tb: leaders.update(tb)
        m = ins.mnemonic.split()[-1]
        if m.startswith('j') and ins.operands and ins.operands[0].type == X.X86_OP_IMM:
            leaders.add(ins.operands[0].imm)
        if m == 'jmp' and ins.operands[0].type == X.X86_OP_MEM:
            tbl = jump_table(img, ins, f)
            if tbl: leaders.update(tbl)
    leaders = {l for l in leaders if l in body}
    dead = dead_flag_writers(body) if not NOFLAGOPT else set()
    out = [f'void f_{f:08x}(void){{ CCVARS;' + (f' rt_trace(0x{f:x}u);' if (TRACE or TRACE_FUNCS) else '')]
    if body and min(body) != f: out.append(f'goto L_{f:08x};')
    for a in sorted(body):
        ins = body[a]
        if a in leaders: out.append(f'L_{a:08x}:;' + (f' rt_trace(0x{a:x}u);' if TRACE else ''))
        lines = L.lift(ins, f)
        if a in dead: lines = [strip_flag_sets(x) for x in lines]
        m = ins.mnemonic.split()[-1]
        if m == 'jmp' and ins.operands[0].type == X.X86_OP_MEM:
            tbl = jump_table(img, ins, f)
            op = ins.operands[0]
            if tbl:
                idx = L.addr(ins, op)
                sw = ''.join(f'case 0x{t:x}u: goto L_{t:08x};' for t in sorted(set(tbl)) if t in body)
                out.append(f'{{u32 t_=LD32({idx}); switch(t_){{{sw} default: {{ tail_ind(t_); return; }}}} }}')
                continue
        if m == 'jmp' and ins.operands[0].type == X.X86_OP_REG:
            tb = pic(ins)
            if tb:
                sw = ''.join(f'case 0x{t:x}u: goto L_{t:08x};' for t in sorted(set(tb)) if t in body)
                out.append(f'{{u32 t_={L.rd(ins, ins.operands[0], 32)}; switch(t_){{{sw} default: {{ tail_ind(t_); return; }}}} }}'); continue
            out.append(f'{{ tail_ind({L.rd(ins, ins.operands[0], 32)}); return; }}'); continue
        if m == 'jmp' and ins.operands[0].type == X.X86_OP_MEM:
            out.append(f'{{ tail_ind(LD32({L.addr(ins, ins.operands[0])})); return; }}'); continue
        out.extend(fixup(lines, f, funcs, img, leaders, None))
        # fall off the end of known flow into undecoded/other code
        nxt = a + ins.size
        if m not in ('jmp', 'ret', 'retf', 'hlt', 'ud2', 'int3') and nxt not in body:
            if m == 'call' and ins.operands[0].type == X.X86_OP_IMM and ins.operands[0].imm in img.plt and img.plt[ins.operands[0].imm] in NORETURN:
                out.append('TRAP_HLT();')
            else:
                out.append(f'FALLOFF(0x{nxt:x});')
    out.append('}')
    if len(leaders) >= SWITCH_MODE_LABELS:
        # many labels => irreducible CFG that makes wasm-ld's backend quadratic; use a dispatch loop instead
        hdr, body = out[0], out[1:-1]
        txt = '\n'.join(body)
        txt = re.sub(r'^L_([0-9a-f]{8}):;', lambda m: f'case 0x{m.group(1)}u:;', txt, flags=re.M)
        txt = re.sub(r'goto L_([0-9a-f]{8});', lambda m: f'{{pc_=0x{m.group(1)}u;goto D_;}}', txt)
        return hdr + f' u32 pc_=0x{f:x}u;\nD_: switch(pc_){{\n' + txt + '\n}\n}'
    return '\n'.join(out)

SWITCH_MODE_LABELS = 24

EXTRA_FILE = os.environ.get('GEN_EXTRA') or os.path.join(os.path.dirname(os.path.abspath(__file__)), 'extra_entries.txt')
def load_extra():
    try: return {int(x, 16) for x in open(EXTRA_FILE).read().split()}
    except OSError: return set()
def save_extra(s):
    open(EXTRA_FILE, 'w').write(''.join(f'{x:08x}\n' for x in sorted(s)))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('elf'); ap.add_argument('outdir')
    ap.add_argument('--chunk', type=int, default=200, help='functions per .c file')
    ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--no-data-seeds', action='store_true')
    ap.add_argument('--add', help='incremental: comma-separated hex addresses to lift into an extra chunk of an existing outdir')
    ap.add_argument('--trace', action='store_true')
    ap.add_argument('--trace-funcs', action='store_true')
    a = ap.parse_args()
    global TRACE, TRACE_FUNCS
    TRACE = a.trace; TRACE_FUNCS = a.trace_funcs
    img = Image(a.elf)
    cache = {}
    if a.add:
        import re
        txt = open(f'{a.outdir}/funcs.h').read()
        known = {int(x, 16) for x in re.findall(r'void f_([0-9a-f]{8})\(void\);', txt)}
        req = {int(x, 16) for x in (open(a.add[1:]).read().strip() if a.add.startswith('@') else a.add).split(',')}
        save_extra(load_extra() | req)
        newseeds = req - known
        f2, b2 = discover(img, newseeds, cache, known)
        funcs = known | f2
        L = Lifter(img)
        parts = [emit_function(L, img, f, b2[f], funcs, None) for f in sorted(b2)]
        if parts:
            name = f'{a.outdir}/chunk_xtra_{min(b2):08x}.c'
            open(name, 'w').write('#include "rt.h"\n#include "funcs.h"\n' + '\n'.join(parts) + '\n')
        stubs = [l for l in open(f'{a.outdir}/dispatch.c') if l.startswith('void f_') and 'notlifted' in l]
        stubs += [f'void f_{f:08x}(void){{ UNIMPL("notlifted",0x{f:x}); }}\n' for f in sorted((f2 - known) - set(b2))]
        with open(f'{a.outdir}/funcs.h', 'w') as fh:
            for f in sorted(funcs): fh.write(f'void f_{f:08x}(void);\n')
        with open(f'{a.outdir}/dispatch.c', 'w') as fh:
            fh.write('#include "rt.h"\n#include "funcs.h"\nvoid call_ind_miss_r(u32 t);\n')
            fh.writelines(stubs)
            fh.write('void call_ind(u32 t){ switch(t){\n')
            for f in sorted(funcs): fh.write(f'case 0x{f:x}u: f_{f:08x}(); return;\n')
            for pa, nm in sorted(img.plt.items()): fh.write(f'case 0x{pa:x}u: imp_{nm}(); esp+=4; return;\n')
            fh.write('default: call_ind_miss_r(t);} }\n')
            fh.write('void tail_ind(u32 t){ call_ind(t); }\n')
            fh.write(f'const u32 ENTRY=0x{img.entry:x}u;\n')
        dispatch_table.rewrite(f'{a.outdir}/dispatch.c'); tailcall.run(a.outdir)
        print('added', len(b2), 'functions;', len((f2 - known) - set(b2)), 'unlifted stubs')
        return
    seeds = {img.entry} | set(img.exports.values())
    if img.initfn: seeds.add(img.initfn)
    seeds |= load_extra()
    if not a.no_data_seeds: seeds |= seeds_from_data(img)
    funcs, bodies = discover(img, seeds, cache)
    # _start passes main in pushed args; ensure targets referenced by `push imm` into .text are seeds too
    extra = set()
    for body in bodies.values():
        for ins in body.values():
            if ins.mnemonic == 'push' and ins.operands[0].type == X.X86_OP_IMM and img.in_text(ins.operands[0].imm):
                extra.add(ins.operands[0].imm)
    extra -= funcs
    if extra:
        f2, b2 = discover(img, extra, cache)
        funcs |= f2; bodies.update(b2)
    order = sorted(bodies)
    if a.limit: order = order[:a.limit]
    os.makedirs(a.outdir, exist_ok=True)
    L = Lifter(img)
    nfiles = 0
    import glob
    # stable address-bucketed chunks: a change only rewrites the buckets it touches
    buckets = {}
    for f in order:
        buckets.setdefault(f >> 13, []).append(emit_function(L, img, f, bodies[f], funcs, None))
    keep = set()
    for b, parts in sorted(buckets.items()):
        name = f'{a.outdir}/chunk_{b:05x}.c'; keep.add(name)
        txt = '#include "rt.h"\n#include "funcs.h"\n' + '\n'.join(parts) + '\n'
        try:
            if open(name).read() == txt: continue
        except OSError: pass
        open(name, 'w').write(txt)
    for old in glob.glob(f'{a.outdir}/chunk_*'):
        if old not in keep and not (old.endswith('.o') and old[:-2] + '.c' in keep) and os.path.exists(old):
            os.remove(old)
            if old.endswith('.c') and os.path.exists(old[:-2] + '.o'): os.remove(old[:-2] + '.o')
    nfiles = len(keep)
    with open(f'{a.outdir}/funcs.h', 'w') as fh:
        for f in sorted(funcs): fh.write(f'void f_{f:08x}(void);\n')
    with open(f'{a.outdir}/dispatch.c', 'w') as fh:
        fh.write('#include "rt.h"\n#include "funcs.h"\nvoid call_ind_miss_r(u32 t);\n')
        for f in funcs - set(order): fh.write(f'void f_{f:08x}(void){{ UNIMPL("notlifted",0x{f:x}); }}\n')
        fh.write('void call_ind(u32 t){ switch(t){\n')
        for f in sorted(funcs): fh.write(f'case 0x{f:x}u: f_{f:08x}(); return;\n')
        for pa, nm in sorted(img.plt.items()): fh.write(f'case 0x{pa:x}u: imp_{nm}(); esp+=4; return;\n')
        fh.write('default: call_ind_miss_r(t);} }\n')
        fh.write('void tail_ind(u32 t){ call_ind(t); }\n')
        # import stubs
        fh.write(f'const u32 ENTRY=0x{img.entry:x}u;\n')
    dispatch_table.rewrite(f'{a.outdir}/dispatch.c'); tailcall.run(a.outdir)
    names = sorted(set(img.plt.values()))
    with open(f'{a.outdir}/imports.h', 'w') as fh:
        for n in names: fh.write(f'void imp_{n}(void);\n')
    print(f'functions: {len(funcs)} lifted: {len(order)} files: {nfiles} imports: {len(names)}')
    for m, c in L.unimpl.most_common(400): print('unimpl', m, c)

if __name__ == '__main__':
    main()
