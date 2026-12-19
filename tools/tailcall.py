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


INSTALL_C = r"""/* Session 25: runtime.c installs NanoJIT-translated functions here so lifted->JIT calls hit the cache (no ci_slow, jd_in, JSPI import) */
void ci_install(u32 t, void (*f)(void)){ u32 h = (t ^ (t >> 14)) & 16383u; ci_ck[h] = t; ci_cf[h] = f; }
u32 ci_lookup(u32 t){ void (*f)(void) = ci_find(t); return (u32)(unsigned long)f; }
void ci_remove(u32 t){ u32 h = (t ^ (t >> 14)) & 16383u; if (ci_ck[h] == t) { ci_ck[h] = 0; ci_cf[h] = 0; } }
"""
CACHE = r"""static u32 ci_ck[16384]; static void (*ci_cf[16384])(void);
__attribute__((noinline)) static void (*ci_slow(u32 t, u32 h))(void){
  u32 lo = 0, hi = %(n)s;
  while (lo < hi) { u32 m = (lo + hi) >> 1; if (ci_addr[m] < t) lo = m + 1; else hi = m; }
  if (lo < %(n)su && ci_addr[lo] == t) { ci_ck[h] = t; ci_cf[h] = ci_fn[lo]; return ci_fn[lo]; }
  return 0;
}
static inline void (*ci_find(u32 t))(void){ u32 h = (t ^ (t >> 14)) & 16383u; return ci_ck[h] == t && ci_cf[h] ? ci_cf[h] : ci_slow(t, h); }
INSTALLvoid call_ind(u32 t){ void (*f)(void) = ci_find(t); if (f) { f(); return; } call_ind_miss_r(t); }
u32 tail_tgt;
void tail_go(void){ u32 t = tail_tgt; void (*f)(void) = ci_find(t); if (f) { __attribute__((musttail)) return f(); } call_ind_miss_r(t); }
"""


def cache(path):
    """direct-mapped lookup cache in front of the 73k-entry binary search: the AVM2 interpreter dispatches each
    opcode through an indirect jmp, and the 17-step search was 44% of CPU on a CrossBridge game."""
    s = open(path).read()
    if 'ci_find' in s: return False
    a = s.index('void call_ind(u32 t){'); b = s.index('void tail_ind(u32 t)')
    n = re.search(r'u32 lo = 0, hi = (\d+);', s[a:]).group(1)
    open(path, 'w').write(s[:a] + (CACHE % {'n': n}).replace('INSTALL', INSTALL_C) + s[b:]); return True


def cache_install(path):
    """add ci_install/ci_remove to a dispatch.c generated before Session 25 (idempotent)"""
    s = open(path).read()
    if 'ci_lookup' in s or 'ci_find' not in s: return False
    k = s.index('\n', s.index('static inline void (*ci_find')) + 1
    open(path, 'w').write(s[:k] + INSTALL_C + s[k:]); return True


def run(d):
    n = sum(chunk(p) for p in glob.glob(f'{d}/chunk_*.c'))
    return n, dispatch(f'{d}/dispatch.c'), cache(f'{d}/dispatch.c') or cache_install(f'{d}/dispatch.c')


if __name__ == '__main__':
    print('chunks changed %d, dispatch changed %s, cache added %s' % run(sys.argv[1].rstrip('/')))
