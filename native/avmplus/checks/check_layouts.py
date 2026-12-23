# check_layouts.py <ir-dir with *.ll or *.bc> <clang -fdump-record-layouts output> [class regex]
# Compares sizes and scalar-leaf offsets of every class present in both (armv7 IR vs host compile).
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ir_layout import IRTypes

T = IRTypes()
d = sys.argv[1]
for f in sorted(os.listdir(d)):
    p = os.path.join(d, f)
    if f.endswith('.ll'):
        T.load(open(p).read())
    elif f.endswith('.bc'):
        T.load(subprocess.run(['llvm-dis-18', p, '-o', '-'], capture_output=True, text=True).stdout)
pat = re.compile(sys.argv[3]) if len(sys.argv) > 3 else None
lay = {}
cur = None
leaves = None
SKIP = re.compile(
    r'^(const )?(char|_Bool|bool|unsigned char|signed char|uint8_t|int8_t|BitField\w*|bool_t)( |\[|:|$)'
)
for l in open(sys.argv[2]):
    l = l.rstrip('\n')
    m = re.match(r'\s+0 \| (?:class|struct|union) (\S.*?)( \(empty\))?$', l)
    if cur is None and m:
        cur = m.group(1)
        leaves = set()
        continue
    if cur is None:
        continue
    m = re.search(r'\[sizeof=(\d+)', l)
    if m:
        lay.setdefault(cur, (int(m.group(1)), leaves))
        cur = None
        continue
    m = re.match(r'\s+(\d+)(?::[\d-]+)? \|( +)(.*)$', l)
    if not m:
        continue
    off = int(m.group(1))
    body = m.group(3)
    if (
        (re.match(r'(class|struct|union) ', body) and '*' not in body)
        or body.endswith('(base)')
        or '(base) (empty)' in body
        or 'virtual base' in body
    ):
        continue
    t = body.rsplit(' ', 1)[0] if ' ' in body else body
    if 'vtable pointer' in body:
        leaves.add(off)
        continue
    if SKIP.match(t) and '*' not in t:
        continue
    leaves.add(off)
bad = 0
ok = 0
for name, (sz, lv) in sorted(lay.items()):
    if pat and not pat.search(name):
        continue
    key = None
    for k in ('%%"class.%s"' % name, '%%"struct.%s"' % name, '%%class.%s' % name, '%%struct.%s' % name):
        if k in T.defs:
            key = k
            break
    if not key:
        continue
    isz, il = T.layout(key)
    if isz == sz and set(il) == lv:
        ok += 1
        continue
    bad += 1
    print(
        'DIFF %-50s ir %4d host %4d  ir-only %s  host-only %s'
        % (name, isz, sz, sorted(set(il) - lv)[:8], sorted(lv - set(il))[:8])
    )
print('same', ok, 'different', bad)
