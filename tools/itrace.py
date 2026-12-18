#!/usr/bin/env python3
"""Instruction-level tracing for chosen functions in a trace build dir (kept at -O0).
usage: itrace.py <gendir> on|off <hexaddr,...>   then: OPT=O0 JOBS=2 ELF=... ./build.sh <gendir>
Adds `/*I*/rt_trace(addr);` after each `case 0xADDRu:;` inside the listed functions (only those chunks recompile)."""
import re, sys, glob
g, mode, addrs = sys.argv[1], sys.argv[2], [int(a, 16) for a in sys.argv[3].split(',')]
pat = {a: re.compile(r'(void f_%08x\(void\)\{.*?)(?=\nvoid f_|\Z)' % a, re.S) for a in addrs}
done = set()
for f in glob.glob(g + '/chunk_*.c'):
    s = open(f).read(); o = s
    for a in addrs:
        m = pat[a].search(s)
        if not m: continue
        body = m.group(1)
        body = re.sub(r'/\*I\*/rt_trace\(0x[0-9a-f]+u\);', '', body)
        if mode == 'on': body = re.sub(r'(case 0x([0-9a-f]{8})u:;)', lambda k: k.group(1) + '/*I*/rt_trace(0x%su);' % k.group(2).lstrip('0'), body)
        s = s[:m.start(1)] + body + s[m.end(1):]; done.add(a)
    if s != o: open(f, 'w').write(s)
print('traced', ' '.join('%x' % a for a in sorted(done)), '| missing', ' '.join('%x' % a for a in addrs if a not in done))
