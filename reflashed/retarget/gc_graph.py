# gc_graph.py <out.txt> <ll-or-dir>... [--safe-ext file]: whole-program "may this call collect garbage?" for GcSpill.
# A function may collect if it calls MMgc's allocator/collector/ZCT reaper, makes an indirect call, or calls
# a function that may. Writes the functions that provably cannot (defined in the IR, or external libc-level
# helpers that are not in the IR at all) so GcSpill can skip spilling around calls to them.
import os
import re
import subprocess
import sys

ROOT = re.compile(r'^_ZN4MMgc(2GC|7GCAlloc|12GCLargeAlloc|3ZCT|6GCHeap|11FixedMalloc)')
defs = {}
ind = set()
args = sys.argv[2:]
safeext = None
if '--safe-ext' in args:
    i = args.index('--safe-ext')
    safeext = set(open(args[i + 1]).read().split())
    del args[i : i + 2]
files = []
for a in args:
    files += (
        [os.path.join(a, f) for f in sorted(os.listdir(a)) if f.endswith('.ll') or f.endswith('.bc')]
        if os.path.isdir(a)
        else [a]
    )
cur = None
callre = re.compile(r'\b(?:call|invoke)\b[^@%]*?(@"[^"]+"|@[^ (]+|%[-\w.]+)\(')
for f in files:
    src = (
        subprocess.run(
            ['llvm-dis-18', f, '-o', '-'], capture_output=True, text=True, errors='replace'
        ).stdout.splitlines()
        if f.endswith('.bc')
        else open(f, errors='replace')
    )
    for l in src:
        if l.startswith('define '):
            m = re.search(r'@("[^"]+"|[^ (]+)\(', l)
            cur = m.group(1).strip('"')
            defs.setdefault(cur, set())
            continue
        if cur is None:
            continue
        if l.startswith('}'):
            cur = None
            continue
        for m in callre.finditer(l):
            t = m.group(1)
            if t.startswith('%'):
                ind.add(cur)
            else:
                n = t[1:].strip('"')
                if not n.startswith('llvm.'):
                    defs[cur].add(n)
may = set(n for n in defs if ROOT.match(n)) | ind
callers = {}
for f, cs in defs.items():
    for c in cs:
        callers.setdefault(c, set()).add(f)
work = list(may)
while work:
    n = work.pop()
    for c in callers.get(n, ()):
        if c not in may:
            may.add(c)
            work.append(c)
safe = sorted(n for n in defs if n not in may)
ext = set(c for cs in defs.values() for c in cs if c not in defs and not ROOT.match(c))
if safeext is not None:  # only externals known not to call back into the engine (our libc/runtime layer)
    unsafe = ext - safeext
    ext &= safeext
    may |= set(f for f, cs in defs.items() if cs & unsafe)
    work = list(may)
    while work:
        n = work.pop()
        for c in callers.get(n, ()):
            if c not in may:
                may.add(c)
                work.append(c)
    safe = sorted(n for n in defs if n not in may)
ext = sorted(ext)
open(sys.argv[1], 'w').write('\n'.join(safe + ext) + '\n')
print(
    '%d functions, %d may collect, %d cannot; %d external callees treated as non-collecting'
    % (len(defs), len(may), len(safe), len(ext)),
    file=sys.stderr,
)
