#!/usr/bin/env python3
"""Session 57: fold x86 displacements into wasm load/store offsets.

Lifted memory accesses look like LD32((u32)(r_edx+40u)). The u32 add wraps, so clang keeps an explicit i32.add and every load has
memarg offset 0. Rewriting the access as pointer arithmetic, LDO32((r_edx),40u) = *(u32 *)((u8 *)base + 40), lets clang/wasm-ld put 40
into the load's offset field (one add less per access). Only non-negative displacements below 0x80000000 are folded (wasm offsets are
unsigned; ebp-0x420 stays as it is). The base is the whole address expression before the last top-level "+Nu", and it is only taken when
every top-level operator in it binds at least as tightly as + (so "a&b+36" is never split). Semantics differ only if base+N would wrap past
2^32, which an x86 base pointer plus a positive field offset does not do.

Run LAST, after gen.py and every other post-lift patcher (regpromo, simdrelift, simdpromo, spinpatch, tailcall, trace_patch, lcpatch):
those match LD32/VLD text. The macros live in runtime/memofs.h (copied by build.sh); each rewritten chunk gets #include "memofs.h".
Usage: memofs.py <gendir> all | chunk_x.c,... ; --undo all|chunk_x.c,... reverses it (needed before re-running another patcher).
Idempotent."""
import os, re, sys, glob

OPS = {'LD8': 'LDO8', 'LD16': 'LDO16', 'LD32': 'LDO32', 'LD64': 'LDO64', 'ST8': 'STO8', 'ST16': 'STO16', 'ST32': 'STO32', 'ST64': 'STO64',
       'ldf32': 'ldfo32', 'ldf64': 'ldfo64', 'stf32': 'stfo32', 'stf64': 'stfo64', 'VST': 'VSTO'}
HEAD = re.compile(r'\b(LD8|LD16|LD32|LD64|ST8|ST16|ST32|ST64|ldf32|ldf64|stf32|stf64|VST|VLD)\(')
INC = '#include "memofs.h"\n'
TAIL = re.compile(r'\+(\d+)u$')


def match_paren(s, i):
    """s[i] == '(' -> index of the matching ')' or -1"""
    d = 0
    for j in range(i, len(s)):
        c = s[j]
        if c == '(':
            d += 1
        elif c == ')':
            d -= 1
            if d == 0:
                return j
        elif c == '\n':
            return -1
    return -1


def top_ok(e):
    """every top-level char of e is an identifier/number char, space, or one of + - * (and no unary/binary op of lower precedence)"""
    d = 0
    for c in e:
        if c == '(':
            d += 1
        elif c == ')':
            d -= 1
        elif d == 0 and not (c.isalnum() or c in '_+-* '):
            return False
    return d == 0 and e.strip() != ''


def rewrite(src):
    out, i, n = [], 0, 0
    while True:
        m = HEAD.search(src, i)
        if not m:
            out.append(src[i:])
            break
        name, j = m.group(1), m.end()   # j: just after "NAME("
        k = j
        if name == 'VLD':   # VLD(T,(u32)(...))
            c = src.find(',', j)
            if c < 0 or '(' in src[j:c] or '\n' in src[j:c]:
                out.append(src[i:j]); i = j; continue
            k = c + 1
        if not src.startswith('(u32)(', k):
            out.append(src[i:j]); i = j; continue
        p = k + 5   # '(' of the address
        q = match_paren(src, p)
        if q < 0:
            out.append(src[i:j]); i = j; continue
        addr = src[p + 1:q]
        t = TAIL.search(addr)
        if not t or int(t.group(1)) >= 0x80000000 or not top_ok(addr[:t.start()]):
            out.append(src[i:j]); i = j; continue
        base, off = addr[:t.start()], t.group(1)
        new = ('VLDO' if name == 'VLD' else OPS[name]) + '(' + src[j:k] + '(' + base + '),' + off + 'u'
        out.append(src[i:m.start()]); out.append(new)
        i = q + 1; n += 1
    return ''.join(out), n


UNDO = re.compile(r'\b(LDO8|LDO16|LDO32|LDO64|STO8|STO16|STO32|STO64|ldfo32|ldfo64|stfo32|stfo64|VSTO|VLDO)\(')
REV = {v: k for k, v in OPS.items()}; REV['VLDO'] = 'VLD'


def undo(src):
    out, i = [], 0
    while True:
        m = UNDO.search(src, i)
        if not m:
            out.append(src[i:])
            break
        name, j = m.group(1), m.end()
        k = j
        if name == 'VLDO':
            k = src.find(',', j) + 1
        b = match_paren(src, k)   # "(base)"
        c = src.index(',', b)
        e = c + 1
        while src[e].isdigit():
            e += 1
        off = src[c + 1:e]   # digits, then 'u'
        out.append(src[i:m.start()]); out.append(REV[name] + '(' + src[j:k] + '(u32)(' + src[k + 1:b] + '+' + off + 'u)')
        i = e + 1
    s = ''.join(out)
    return s.replace(INC, '', 1)


def files(g, sel):
    if sel == 'all':
        return sorted(glob.glob(os.path.join(g, 'chunk_*.c')))
    return [os.path.join(g, f) for f in sel.split(',')]


def main():
    a = sys.argv[1:]
    un = '--undo' in a
    a = [x for x in a if x != '--undo']
    g, sel = a[0], a[1] if len(a) > 1 else 'all'
    tot = ch = 0
    for f in files(g, sel):
        s = open(f).read()
        if un:
            if INC not in s:
                continue
            s2 = undo(s)
        else:
            if INC in s:
                continue
            s2, n = rewrite(s)
            if not n:
                continue
            i = s2.index('#include "funcs.h"\n') + len('#include "funcs.h"\n') if '#include "funcs.h"\n' in s2 else 0
            s2 = s2[:i] + INC + s2[i:]
            tot += n
        open(f, 'w').write(s2); ch += 1
    print(('undid' if un else 'rewrote %d accesses in' % tot), ch, 'chunks')


if __name__ == '__main__':
    main()
