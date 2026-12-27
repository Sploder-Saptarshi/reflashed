# force_layout.py <ir-ll-dir> <compile-avmplus.sh> <out.cpp>: write a TU that takes sizeof() of every
# avmplus/MMgc/vmbase class named in the IR that the host headers know; prints the dump command result to stdout via
# hcc.
import os
import re
import subprocess
import sys

names = set()
for f in os.listdir(sys.argv[1]):
    for m in re.finditer(
        r'^%"(?:class|struct)\.((?:avmplus|MMgc|vmbase)::[A-Za-z0-9_:]+)" = type',
        open(os.path.join(sys.argv[1], f)).read(),
        re.M,
    ):
        names.add(m.group(1))
ok = sorted(names)
out = sys.argv[3]
for _it in range(8):
    open(out, 'w').write(
        '#include "avmplus.h"\n' + ''.join('int s%d=sizeof(%s);\n' % (i, n) for i, n in enumerate(ok))
    )
    r = subprocess.run(
        [sys.argv[2], out, '-fsyntax-only', '-ferror-limit=0', '-Xclang', '-fno-access-control'],
        capture_output=True,
        text=True,
    )
    bad = set(int(x) for x in re.findall(re.escape(os.path.basename(out)) + r':(\d+):\d+: error', r.stderr))
    if not bad:
        break
    ok = [n for i, n in enumerate(ok) if i + 2 not in bad]
print(len(names), 'IR classes,', len(ok), 'known to host headers', file=sys.stderr)
