#!/usr/bin/env python3
"""Make lifted indirect/direct x86 `jmp`s real wasm tail calls (needs clang -mtail-call).
The lifter emitted `{ tail_ind(t); return; }`, a nested wasm call per x86 tail jump, so an AVM2 interpreter
loop that jumps through tables grew the wasm stack until "Maximum call stack size exceeded".
Now: `{ tail_tgt=(t); __attribute__((musttail)) return tail_go(); }` and dispatch.c's tail_go() musttails into
the target from the ci_fn table, so the stack stays flat. Idempotent; touches only files that change.
Usage: tools/tailcall.py <gendir>   (gen.py calls run())."""
import glob, re, sys

DECL = 'extern u32 tail_tgt; void tail_go(void);'
TI = re.compile(r'\{ tail_ind\((.+?)\); return; \}')
DJ = re.compile(r'\{ (f_[0-9a-f]{8})\(\); return; \}')


def chunk(path):
    s = open(path).read()
    t = TI.sub(r'{ tail_tgt=(\1); __attribute__((musttail)) return tail_go(); }', s)
    t = DJ.sub(r'{ __attribute__((musttail)) return \1(); }', t)
    if t == s: return False
    if DECL not in t: t = t.replace('#include "funcs.h"\n', '#include "funcs.h"\n' + DECL + '\n', 1)
    open(path, 'w').write(t); return True


def dispatch(path):
    s = open(path).read()
    old = 'void tail_ind(u32 t){ call_ind(t); }'
    if old not in s: return False
    n = re.search(r'void call_ind\(u32 t\)\{\n  u32 lo = 0, hi = (\d+);', s).group(1)
    new = ('u32 tail_tgt;\n'
           'void tail_go(void){\n  u32 t = tail_tgt, lo = 0, hi = %s;\n'
           '  while (lo < hi) { u32 m = (lo + hi) >> 1; if (ci_addr[m] < t) lo = m + 1; else hi = m; }\n'
           '  if (lo < %su && ci_addr[lo] == t) { __attribute__((musttail)) return ci_fn[lo](); }\n'
           '  call_ind_miss_r(t);\n}\n'
           'void tail_ind(u32 t){ tail_tgt = t; tail_go(); }' % (n, n))
    open(path, 'w').write(s.replace(old, new)); return True


def run(d):
    n = sum(chunk(p) for p in glob.glob(f'{d}/chunk_*.c'))
    return n, dispatch(f'{d}/dispatch.c')


if __name__ == '__main__':
    print('chunks changed %d, dispatch changed %s' % run(sys.argv[1].rstrip('/')))
