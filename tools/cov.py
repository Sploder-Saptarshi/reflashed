#!/usr/bin/env python3
"""cov.py <gendir> on|off : add/remove function-entry coverage hooks `rt_cov(addr)` in every lifted function.
First-hit order is kept in rt_covl[] (see host/run.js COV=1)."""
import re, sys, glob
d, mode = sys.argv[1], sys.argv[2]
pat = re.compile(r'(void f_([0-9a-f]{8})\(void\)\{ CCVARS; u32 pc_=0x[0-9a-f]+u;)(/\*C\*/rt_cov\(0x[0-9a-f]+u\);)?')
for p in sorted(glob.glob(d + '/chunk_*.c')):
    s = open(p).read()
    n = pat.sub(lambda m: m.group(1) + ('/*C*/rt_cov(0x%su);' % m.group(2).lstrip('0') if mode == 'on' else ''), s)
    if n != s: open(p, 'w').write(n)
h = d + '/rt.h'; t = open(h).read()
if mode == 'on' and 'rt_cov' not in t: open(h, 'a').write('\nvoid rt_cov(u32 f);\n')
