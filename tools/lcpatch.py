#!/usr/bin/env python3 -I
"""In-place patch of a generated PPAPI dir: LocalConnection cross-instance bridge hooks (Session 50; see runtime/ppb_shim.c "LocalConnection bridge").
usage: python3 -I tools/lcpatch.py <gen_dir>   (idempotent; re-run after every fresh gen.py lift, with the other post-lift patchers)
Inserts calls at the entry (and, Session 51, an early-return lookup override at f_0842e780) of the pep_localconnection.cpp channel methods: f_08cb0fb0 Write -> rt_lc_wr(esp), f_08cb0f64 Poll -> rt_lc_poll(esp), f_08cb0f8a Done -> rt_lc_done(esp)."""
import sys, glob, re
HOOKS = {'08cb0fb0': 'rt_lc_wr', '08cb0f64': 'rt_lc_poll', '08cb0f8a': 'rt_lc_done', '08cb0f30': 'rt_lc_read'}
# Session 51: registry lookup of the shared-memory stream (f_0842e780(this, name, mode) -> scope digit, 0 = unknown): answered from the remote-instance registry table when the name is registered in another player
LOOKUP = {'0842e780': 'rt_lc_lk'}
left = dict(HOOKS); left.update(LOOKUP)
for fn in sorted(glob.glob(sys.argv[1] + '/chunk_*.c')):
    t = open(fn).read(); o = t
    for a, h in list(left.items()):
        m = re.search(r'void f_%s\(void\)\s*\{ CCVARS;' % a, t)
        if not m: continue
        if h + '(esp)' in t[m.end():m.end() + 120]: print('already patched', a); del left[a]; continue
        ins = ' {extern u32 %s(u32); u32 r_=%s(esp); if(r_){eax=r_;RET(0);}}' % (h, h) if a in LOOKUP else ' {extern void %s(u32); %s(esp);}' % (h, h)
        t = t[:m.end()] + ins + t[m.end():]; print('patched', a, fn); del left[a]
    if t != o: open(fn, 'w').write(t)
    if not left: break
if left: print('NOT FOUND', list(left)); sys.exit(1)
