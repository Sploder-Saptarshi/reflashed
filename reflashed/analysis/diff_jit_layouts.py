# diff_jit_layouts.py <dumpA> <dumpB>: compare clang -fdump-record-layouts output of the interpreter-mode and
# JIT-mode headers; prints every record whose size or field offsets differ (both must match AIR's layout).
import re
import sys


def parse(p):
    recs = {}
    cur = None
    lines = []
    for l in open(p, errors='replace'):
        if l.startswith('*** Dumping AST Record Layout'):
            cur = None
            lines = []
            continue
        m = re.match(r'\s*(\d+) \| (class|struct|union) (\S+)', l)
        if cur is None and m and m.group(1) == '0':
            cur = m.group(3)
            lines = []
            continue
        if cur is not None:
            if '[sizeof=' in l:
                recs.setdefault(cur, (l.strip(), lines))
                cur = None
            else:
                lines.append(re.sub(r'\s+', ' ', l.strip()))
    return recs


a, b = parse(sys.argv[1]), parse(sys.argv[2])
n = 0
for k in sorted(set(a) & set(b)):
    if a[k] != b[k]:
        n += 1
        print('DIFF', k, a[k][0], '|', b[k][0])
        sa, sb = set(a[k][1]), set(b[k][1])
        for x in sorted(sb - sa)[:6]:
            print('   +', x)
        for x in sorted(sa - sb)[:6]:
            print('   -', x)
print(
    len(set(a) & set(b)),
    'records compared,',
    n,
    'differ; only in interp:',
    len(set(a) - set(b)),
    'only in jit:',
    len(set(b) - set(a)),
    file=sys.stderr,
)
