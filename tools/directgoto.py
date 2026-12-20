#!/usr/bin/env python3
"""Session 56: direct intra-function branches in lifted chunks.
The lifter emits every branch to an address inside the same function as `{pc_=0xADDRu;goto D_;}`, i.e. back through the function's
`switch(pc_)` dispatcher (a br_table in wasm). Every loop back-edge then goes through the dispatcher, and the lazy-flag locals
(cc_op, cc_dst, ...) and promoted registers all merge at D_, which keeps clang from specialising F_ZF()/F_CF() per branch.
This rewrites such branches to `{goto L_ADDR;}` with a label `L_ADDR:;` placed right after the target's `case 0xADDRu:;` line,
so the CFG is the program's own. The switch stays for entries that are only known at run time (function entry, jump tables,
setjmp resume). Idempotent; only the chunks holding the listed functions change.
usage: directgoto.py <gen_dir> f_08475fee,f_0846f260,... | @listfile | all   [--report]"""
import sys, re, glob, os

FUNC = re.compile(r'^void (f_[0-9a-f]{8}\w*)\(void\)\{', re.M)
CASE = re.compile(r'^case 0x([0-9a-f]{8})u:;', re.M)
GOTO = re.compile(r'\{pc_=0x([0-9a-f]{8})u;goto D_;\}')


def rewrite(body):
    if 'switch(pc_)' not in body or re.search(r'\bL_[0-9a-f]{8}:;', body):
        return body, 0
    cases = set(CASE.findall(body))
    used = set()

    def g(m):
        a = m.group(1)
        if a in cases:
            used.add(a)
            return '{goto L_%s;}' % a
        return m.group(0)
    body = GOTO.sub(g, body)
    if not used:
        return body, 0
    body = CASE.sub(lambda m: m.group(0) + (' L_%s:;' % m.group(1) if m.group(1) in used else ''), body)
    return body, len(used)


def undo(src):
    """inverse of rewrite() (for bisecting a regression): direct gotos back to the dispatcher, labels removed"""
    src = re.sub(r'\{goto L_([0-9a-f]{8});\}', lambda m: '{pc_=0x%su;goto D_;}' % m.group(1), src)
    return re.sub(r'(^case 0x[0-9a-f]{8}u:;) L_[0-9a-f]{8}:;', r'\1', src, flags=re.M)


def main():
    if sys.argv[2] == '--undo':   # directgoto.py <gen_dir> --undo chunk_x.c,chunk_y.c | @file
        names = open(sys.argv[3][1:]).read().split() if sys.argv[3].startswith('@') else sys.argv[3].split(',')
        for n in names:
            path = os.path.join(sys.argv[1], n); src = open(path).read(); u = undo(src)
            if u != src: open(path, 'w').write(u)
        return
    gen, which = sys.argv[1], sys.argv[2]
    report = '--report' in sys.argv
    if which.startswith('@'):
        want = set(x for x in re.split(r'[\s,]+', open(which[1:]).read()) if x and not x.startswith('#'))
    elif which == 'all':
        want = None
    else:
        want = set(which.split(','))
    total = 0
    for path in sorted(glob.glob(os.path.join(gen, 'chunk_*.c'))):
        src = open(path).read()
        if want is not None and not any(('void %s(void){' % f) in src for f in want):
            continue
        starts = [m.start() for m in FUNC.finditer(src)]
        if not starts:
            continue
        out, changed = [src[:starts[0]]], False
        for i, s in enumerate(starts):
            e = starts[i + 1] if i + 1 < len(starts) else len(src)
            body = src[s:e]
            name = FUNC.match(body).group(1)
            if want is None or name in want:
                nb, n = rewrite(body)
                if n:
                    changed = True
                    total += 1
                    print('%s %d direct targets %s' % (name, n, os.path.basename(path)))
                    body = nb
            out.append(body)
        if changed and not report:
            open(path, 'w').write(''.join(out))
    print('functions rewritten', total)


if __name__ == '__main__':
    main()
