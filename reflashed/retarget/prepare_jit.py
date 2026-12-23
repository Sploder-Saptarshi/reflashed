# prepare_jit.py <in.bc> <airdefs.txt> <out.bc>: prepare a JIT-mode avmplus module (reflashed/jit) to link beside
# AIR's own bitcode.
#  1. The JIT keeps its own Verifier/FrameState/CodeWriter (the JIT build tracks extra per-value state), so
#     those classes are renamed to same-length names: AIR's copies stay untouched.
#  2. Every external definition that AIR's modules already define is turned into a declaration, so AIR's
#     code is used wherever it exists.
#  3. What is left and is not new (inline/linkonce copies) becomes internal.
import os
import re
import subprocess
import sys
import tempfile

src, defs, out = sys.argv[1:4]
REN = [
    ('8Verifier', '8JitVerif'),
    ('10FrameState', '10JitFrameSt'),
    ('10FrameValue', '10JitFrameVa'),
    ('10CodeWriter', '10JitCodeWr'),
    ('10NullWriter', '10JitNullWr'),
    ('13CodegenDriver', '13JitCodegenDr'),
    ('15RestArgAnalyzer', '15JitRestArgAna'),
]
air = set(l.split()[1] for l in open(defs) if l.split()[0] in 'TDWBRV')
# definitions the JIT build replaces on purpose (weak, so a build whose AIR module still has its own keeps that one)
KEEP = {
    '_ZN7avmplus7AvmCore11throwErrorVEPNS_12ClassClosureEiPNS_6StringES4_S4_',
    '_ZN7avmplus7AvmCore23handleInterruptToplevelEPNS_8ToplevelEb',
    '_ZN7avmplus7AvmCore13setStackLimitEm',
}
td = tempfile.mkdtemp()
ll = subprocess.run(['llvm-dis-18', src, '-o', '-'], capture_output=True, text=True, check=True).stdout
for a, b in REN:
    ll = re.sub(r'(?<![0-9])' + a, b, ll)
open(td + '/r.ll', 'w').write(ll)
subprocess.run(['llvm-as-18', td + '/r.ll', '-o', td + '/r.bc'], check=True)
nm = subprocess.run(
    ['llvm-nm-18', '--defined-only', td + '/r.bc'], capture_output=True, text=True, check=True
).stdout
strong = set()
weak = set()
for l in nm.splitlines():
    p = l.split()
    if len(p) < 3:
        continue
    t, n = p[1], p[2]
    if n.startswith('_'):
        n = n[1:]  # Mach-O symbol prefix (armv7-apple-ios bitcode)
    if t in 'TDBRS':
        strong.add(n)
    elif t in 'WV':
        weak.add(n)
drop = sorted(n for n in strong | weak if n in air and n not in KEEP)
cur = td + '/r.bc'
if drop:
    r = subprocess.run(['llvm-dis-18', cur, '-o', '-'], capture_output=True, text=True, check=True).stdout
    gl = set(re.findall(r'^@("?[^ =]+"?) = ', r, re.M))
    gl = {g.strip('"') for g in gl}
    args = ['llvm-extract-18', '--delete', cur, '-o', td + '/d.bc'] + [
        ('--glob=' if n in gl else '--func=') + n for n in drop
    ]
    subprocess.run(args, check=True)
    cur = td + '/d.bc'
keep = sorted((strong | (weak & KEEP)) - set(drop))
open(td + '/api', 'w').write('\n'.join(keep) + '\n')
subprocess.run(
    [
        'opt-18',
        '-passes=internalize,globaldce',
        '-internalize-public-api-file=' + td + '/api',
        cur,
        '-o',
        out,
    ],
    check=True,
)
print(
    '%s: %d kept, %d left to AIR, %d inline copies made internal'
    % (os.path.basename(src), len(keep), len(drop), len(weak - set(drop))),
    file=sys.stderr,
)
