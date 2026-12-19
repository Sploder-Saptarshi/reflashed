#!/usr/bin/env python3
"""Session 34: make the lifted CPUID report MMX/SSE/SSE2 (rt_cpuid, runtime/libc_shim.c) so Flash picks its SIMD pixel paths
(the default CPUID() macro in rt.h returns 0 = no features, so every scanline loop ran its scalar fallback).
usage: cpuidpatch.py <gen_dir> (idempotent). Patches every chunk that contains CPUID(); defaults via PATCH_ALL=0 to the feature probes only."""
import sys, glob, os
g = sys.argv[1]
probes = ['chunk_xtra_080e1086.c', 'chunk_xtra_080c5e0c_p16.c', 'chunk_04661.c']
for p in sorted(glob.glob(g + '/chunk_*.c')):
    if os.environ.get('PATCH_ALL', '1') == '0' and os.path.basename(p) not in probes: continue
    s = open(p).read()
    if 'CPUID()' not in s or 'rt_cpuid' in s: continue
    i = s.index('#include "funcs.h"') if '#include "funcs.h"' in s else s.index('#include "rt.h"')
    i = s.index('\n', i) + 1
    s = s[:i] + '#undef CPUID\nvoid rt_cpuid(void);\n#define CPUID() rt_cpuid()\n' + s[i:]
    open(p, 'w').write(s); print('patched', p)
