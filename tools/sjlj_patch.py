"""In-place sjlj patch of an existing generated dir (equivalent to a fresh gen.py lift, which applies sjlj_wrap itself).
usage: python3 tools/sjlj_patch.py <gen_dir>   -- rewrites only chunk files containing imp__setjmp calls"""
import sys, re, glob, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen import sjlj_wrap
n = 0
for fn in sorted(glob.glob(sys.argv[1] + '/chunk_*.c')):
    t = open(fn).read()
    if 'imp__setjmp();' not in t or 'sj_run' in t: continue
    parts = re.split(r'(?m)^(?=void f_[0-9a-f]{8}\(void\)\{ CCVARS;)', t)
    out = [parts[0]]
    for p in parts[1:]:
        f = int(p[7:15], 16)
        out.append(sjlj_wrap(p.rstrip('\n'), f) + '\n' if 'imp__setjmp();' in p else p)
    open(fn, 'w').write(''.join(out)); n += 1
print('patched', n, 'chunk files')
