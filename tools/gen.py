#!/usr/bin/env python3
"""Driver: discover functions in the ELF, lift to C, write chunked .c files + dispatch tables."""
import sys, os, re, argparse, collections
sys.path.insert(0, os.path.dirname(__file__))
from lifter import *

NORETURN = {'exit', '_exit', 'abort', '__stack_chk_fail', '__assert_fail', '__cxa_pure_virtual',
            'pthread_exit', '__longjmp_chk', 'longjmp', '_longjmp', 'siglongjmp', 'g_assertion_message',
            '__chk_fail', 'g_error', '__fortify_fail'}

def discover(img, seeds, cache):
    funcs = set(seeds)
    work = list(seeds)
    bodies = {}
    while work:
        f = work.pop()
        if f in bodies or not img.in_text(f):
            continue
        body = {}          # addr -> insn
        q = [f]
        while q:
            a = q.pop()
            while True:
                if a in body or not img.in_text(a): break
                ins = disasm_at(img, a, cache)
                if not ins: break
                body[a] = ins
                m = ins.mnemonic.split()[-1]
                nxt = a + ins.size
                ops = ins.operands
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
            a = q.pop()
            while True:
                if a in body or not img.in_text(a): break
                ins = disasm_at(img, a, cache)
                if not ins: break
                body[a] = ins
                m = ins.mnemonic.split()[-1]; ops = ins.operands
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
    for name in ('.data.rel.ro', '.data', '.init_array', '.fini_array', '.ctors', '.dtors'):
        sec = img.elf.get_section_by_name(name)
        if not sec: continue
        d = sec.data()
        for o in range(0, len(d) - 3, 4):
            v = struct.unpack_from('<I', d, o)[0]
            if img.in_text(v): s.add(v)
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
def emit_function(L, img, f, body, funcs, mask_for_ind):
    leaders = {f}
    for a, ins in body.items():
        m = ins.mnemonic.split()[-1]
        if m.startswith('j') and ins.operands and ins.operands[0].type == X.X86_OP_IMM:
            leaders.add(ins.operands[0].imm)
        if m == 'jmp' and ins.operands[0].type == X.X86_OP_MEM:
            tbl = jump_table(img, ins, f)
            if tbl: leaders.update(tbl)
    leaders = {l for l in leaders if l in body}
    out = [f'void f_{f:08x}(void){{ CCVARS;' + (f' rt_trace(0x{f:x}u);' if TRACE else '')]
    for a in sorted(body):
        ins = body[a]
        if a in leaders: out.append(f'L_{a:08x}:;' + (f' rt_trace(0x{a:x}u);' if TRACE else ''))
        lines = L.lift(ins, f)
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
    return '\n'.join(out)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('elf'); ap.add_argument('outdir')
    ap.add_argument('--chunk', type=int, default=200, help='functions per .c file')
    ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--no-data-seeds', action='store_true')
    ap.add_argument('--trace', action='store_true')
    a = ap.parse_args()
    global TRACE
    TRACE = a.trace
    img = Image(a.elf)
    cache = {}
    seeds = {img.entry}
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
    for ci in range(0, len(order), a.chunk):
        with open(f'{a.outdir}/chunk_{nfiles:04d}.c', 'w') as fh:
            fh.write('#include "rt.h"\n#include "funcs.h"\n')
            for f in order[ci:ci+a.chunk]:
                fh.write(emit_function(L, img, f, bodies[f], funcs, None) + '\n')
        nfiles += 1
    with open(f'{a.outdir}/funcs.h', 'w') as fh:
        for f in sorted(funcs): fh.write(f'void f_{f:08x}(void);\n')
    with open(f'{a.outdir}/dispatch.c', 'w') as fh:
        fh.write('#include "rt.h"\n#include "funcs.h"\n')
        for f in funcs - set(order): fh.write(f'void f_{f:08x}(void){{ UNIMPL("notlifted",0x{f:x}); }}\n')
        fh.write('void call_ind(u32 t){ switch(t){\n')
        for f in sorted(funcs): fh.write(f'case 0x{f:x}u: f_{f:08x}(); return;\n')
        for pa, nm in sorted(img.plt.items()): fh.write(f'case 0x{pa:x}u: imp_{nm}(); esp+=4; return;\n')
        fh.write('default: call_ind_miss(t);} }\n')
        fh.write('void tail_ind(u32 t){ call_ind(t); }\n')
        # import stubs
        fh.write(f'const u32 ENTRY=0x{img.entry:x}u;\n')
    names = sorted(set(img.plt.values()))
    with open(f'{a.outdir}/imports.h', 'w') as fh:
        for n in names: fh.write(f'void imp_{n}(void);\n')
    print(f'functions: {len(funcs)} lifted: {len(order)} files: {nfiles} imports: {len(names)}')
    for m, c in L.unimpl.most_common(400): print('unimpl', m, c)

if __name__ == '__main__':
    main()
