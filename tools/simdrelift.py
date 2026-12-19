#!/usr/bin/env python3
"""Session 37: rewrite already-lifted SIMD lines in an existing gen dir to the current tools/simd.py forms (wide MMX, wasm simd128 intrinsics)
without re-lifting. Builds a table {old line -> new line} by lifting every reg/reg, imm and [ebx+disp] form of the changed mnemonics with the frozen
tools/simd_v1.py and the current tools/simd.py, then replaces matching lines in the chunk files (or only in functions given). Idempotent; lines
that don't match keep the old (still correct) form.   usage: simdrelift.py <elf> <gen_dir> [f_xxxxxxxx,f_...|@list|all]"""
import sys, re, os, glob, importlib.util
T = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, T)
import lifter
spec = importlib.util.spec_from_file_location('simd_v1', os.path.join(T, 'simd_v1.py')); v1 = importlib.util.module_from_spec(spec); spec.loader.exec_module(v1)
elf, g = sys.argv[1], sys.argv[2]; sel = sys.argv[3] if len(sys.argv) > 3 else 'all'
img = lifter.Image(elf)
class OldL(v1.SimdMixin, lifter.Lifter): pass
Lo, Ln = OldL(img), lifter.Lifter(img)
hx = bytes.fromhex
OP = dict(paddb='fc', paddw='fd', paddd='fe', psubb='f8', psubw='f9', psubd='fa', paddsb='ec', paddsw='ed', paddusb='dc', paddusw='dd', psubsb='e8', psubsw='e9',
  psubusb='d8', psubusw='d9', pmullw='d5', pmulhw='e5', pmulhuw='e4', pmaddwd='f5', pand='db', por='eb', pxor='ef', pandn='df', pcmpeqb='74', pcmpeqw='75', pcmpeqd='76',
  pcmpgtb='64', pcmpgtw='65', pcmpgtd='66', pminub='da', pmaxub='de', pminsw='ea', pmaxsw='ee', pavgb='e0', pavgw='e3', psadbw='f6', packsswb='63', packuswb='67',
  packssdw='6b', punpcklbw='60', punpcklwd='61', punpckldq='62', punpckhbw='68', punpckhwd='69', punpckhdq='6a', pmuludq='f4', psllw='f1', pslld='f2', psllq='f3',
  psrlw='d1', psrld='d2', psrlq='d3', psraw='e1', psrad='e2')
def lift(L, b):
    ins = next(lifter.md.disasm(b, 0x1000, 1), None)
    if ins is None: return None
    try: return L.lift(ins, None)
    except Exception: return None
exact = {}; rx = []   # exact: old line -> new line ; rx: (compiled regex, template)
ADDR = r'(\(u32\)\((?:[^()]|\([^()]*\))*\))'
def add(b):
    o, n = lift(Lo, b), lift(Ln, b)
    if o and n and len(o) == len(n) and o != n:
        for x, y in zip(o, n): exact[x] = y
def addmem(b):
    o, n = lift(Lo, b), lift(Ln, b)
    if not (o and n and len(o) == 1 and len(n) == 1 and o != n): return
    m = re.search(r'\(u32\)\(ebx\+124076833u\)', o[0]); m2 = re.search(r'\(u32\)\(ebx\+124076833u\)', n[0])
    if not (m and m2): return
    pat = re.escape(o[0].replace(m.group(0), '@@')).replace('@@', ADDR); rx.append((re.compile('^' + pat + '$'), n[0].replace(m2.group(0), '\\1').replace('\\', '\\\\').replace('\\\\1', '\\1')))
for mn, op in OP.items():
    for pre in ('', '66'):
        for d in range(8):
            for s in range(8): add(hx(pre + '0f' + op + '%02x' % (0xc0 | d << 3 | s)))
            addmem(hx(pre + '0f' + op + '%02x' % (0x80 | d << 3 | 3) + '21436507'))
for pre in ('', '66'):
    for mod, ext in ((0x71, 6), (0x71, 2), (0x71, 4), (0x72, 6), (0x72, 2), (0x72, 4), (0x73, 6), (0x73, 2)):
        for r in range(8):
            for im in range(256): add(hx(pre + '0f%02x%02x%02x' % (mod, 0xc0 | ext << 3 | r, im)))
for d in range(8):
    for s in range(8):
        for im in range(256): add(hx('0f70%02x%02x' % (0xc0 | d << 3 | s, im)))
print('table', len(exact), 'exact', len(rx), 'regex', file=sys.stderr)
keyre = re.compile(r'^\{ ')
fn_re = re.compile(r'^void (f_[0-9a-f]{8})\(void\)\{', re.M)
names = None if sel == 'all' else set(open(sel[1:]).read().split() if sel.startswith('@') else sel.split(','))
tot = 0
for p in sorted(glob.glob(g + '/chunk_*.c')):
    s = open(p).read()
    if 'mm[' not in s: continue
    if names is not None:
        spots = [(m.start(), m.group(1)) for m in fn_re.finditer(s)] + [(len(s), None)]
        parts = []; last = 0
        for k in range(len(spots) - 1):
            parts.append((spots[k][0], spots[k + 1][0], spots[k][1] in names))
        segs = [(a, b) for a, b, ok in parts if ok]
        if not segs: continue
    else: segs = [(0, len(s))]
    ch = 0; out = []; last = 0
    for a, b in segs:
        out.append(s[last:a]); lines = s[a:b].split('\n'); res = []
        for ln in lines:
            if '{ ' in ln[:3] and 'mm[' in ln:
                n = exact.get(ln)
                if n is None and ('VLD(' in ln or 'LD64(' in ln):
                    for r, t in rx:
                        m = r.match(ln)
                        if m: n = m.expand(t); break
                if n is not None: ln = n; ch += 1
            res.append(ln)
        out.append('\n'.join(res)); last = b
    out.append(s[last:])
    if ch: open(p, 'w').write(''.join(out)); print('patched', p, ch); tot += ch
print('replaced', tot)
