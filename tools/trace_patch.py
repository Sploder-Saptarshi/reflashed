#!/usr/bin/env python3 -I
"""In-place patch of a generated PPAPI dir: route trace() text to the host (Session 15).
usage: python3 -I tools/trace_patch.py <gen_dir>   (idempotent; re-run after every fresh gen.py lift)
f_083d640c is the player's log sink Log(settings, ctx, fmt, ...) (pp.elf 0x83d640c); AS trace() calls it as ("%s", text) via 0x84b9cf0 once mm.cfg
ErrorReportingEnable=1 (served by web/pp.js). We call rt_trace_hook(fmt, text) (runtime/ppb_shim.c -> host_vfs op 5 -> PepperPlayer.onTrace)."""
import sys, glob
K = 'esi=(u32)(LD32((u32)(ebp+8u)));'
for fn in sorted(glob.glob(sys.argv[1] + '/chunk_*.c')):
    t = open(fn).read()
    i = t.find('void f_083d640c(void){')
    if i < 0: continue
    if 'rt_trace_hook' in t[i:i + 3000]: print('already patched', fn); break
    j = t.index(K, i) + len(K)
    t = t[:j] + '\n{extern void rt_trace_hook(u32,u32); rt_trace_hook(LD32((u32)(ebp+16u)),LD32((u32)(ebp+20u)));}' + t[j:]
    open(fn, 'w').write(t); print('patched', fn); break
