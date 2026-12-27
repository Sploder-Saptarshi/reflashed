# check_vtables.py <ir-ll-dir> <compile-avmplus.sh> <class>...: compare AIR's vtable slots (IR @_ZTV) with the host
# headers' slots
import os
import re
import subprocess
import sys

d, hcc = sys.argv[1], sys.argv[2]
classes = sys.argv[3:]
ir = {}
for f in os.listdir(d):
    for m in re.finditer(
        r'^@(_ZTV\S+) = .*?\{ \[(\d+) x ptr\] \[(.*?)\] \}', open(os.path.join(d, f)).read(), re.M
    ):
        ir.setdefault(m.group(1), m.group(3))


def mangle_tv(c):
    parts = c.split('::')
    return (
        '_ZTVN' + ''.join('%d%s' % (len(p), p) for p in parts) + 'E'
        if len(parts) > 1
        else '_ZTV%d%s' % (len(c), c)
    )


tu = '#include "avmplus.h"\n' + ''.join(
    'struct D%d : %s { virtual ~D%d(); }; D%d::~D%d(){}\n' % (i, c, i, i, i) for i, c in enumerate(classes)
)
open('/tmp/vt.cpp', 'w').write(tu)
r = subprocess.run(
    [
        hcc,
        '/tmp/vt.cpp',
        '-emit-llvm',
        '-S',
        '-o',
        '/dev/null',
        '-Xclang',
        '-fno-access-control',
        '-Xclang',
        '-fdump-vtable-layouts',
    ],
    capture_output=True,
    text=True,
)
errs = [l for l in r.stderr.split('\n') if 'error' in l]
if errs:
    print('\n'.join(errs[:10]))
host = {}
cur = None
for l in r.stdout.split('\n'):
    m = re.match(r"Vtable for 'D(\d+)' \(", l)
    if m:
        cur = int(m.group(1))
        host[cur] = []
        continue
    if cur is not None:
        if not l.strip():
            cur = None
            continue
        m = re.match(r'\s+\d+ \| (.*)$', l)
        if (
            m
            and 'offset_to_top' not in m.group(1)
            and 'RTTI' not in m.group(1)
            and 'vcall_offset' not in m.group(1)
            and 'vbase_offset' not in m.group(1)
        ):
            host[cur].append(m.group(1))
for i, c in enumerate(classes):
    k = mangle_tv(c)
    if k not in ir:
        print(c, 'not in IR')
        continue
    ents = re.findall(r'ptr (@[\w$.]+|@"[^"]+"|null|inttoptr \(i32 (-?\d+) to ptr\))', ir[k])
    names = []
    for e in ents:
        n = e[0]
        if n.startswith('inttoptr') or n == 'null':
            names.append(None)
            continue
        names.append(n[1:].strip('"'))
    dem = subprocess.run(
        ['llvm-cxxfilt-18'], input='\n'.join(x or 'NULL' for x in names), capture_output=True, text=True
    ).stdout.split('\n')
    irn = [x for x, n in zip(dem, names) if n is not None and not x.startswith('typeinfo')]
    hs = host.get(i, [])

    def short(s):
        return re.sub(r'\(.*', '', s.split(' ')[-1] if '(' not in s.split(' ')[0] else s).split('::')[-1]

    def short2(s):
        m = re.search(r'([~\w]+)\(', s)
        return m.group(1) if m else s

    a = [short2(x) for x in irn]
    b = [short2(x).replace('D%d' % i, '~' + c.split('::')[-1]) if 'D%d' % i in x else short2(x) for x in hs]
    b = [x.replace('~~', '~') for x in b]
    ok = a == b
    print('%-40s %s ir %d host %d' % (c, 'OK' if ok else 'DIFF', len(a), len(b)))
    if not ok:
        for j in range(max(len(a), len(b))):
            x = a[j] if j < len(a) else '-'
            y = b[j] if j < len(b) else '-'
            print('   %s %3d %-40s %s' % (' ' if x == y else '*', j, x, y))
