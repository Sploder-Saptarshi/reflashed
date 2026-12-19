#!/usr/bin/env python3
"""Session 34: re-lift selected UNIMPL SIMD instructions in an existing gen dir without regenerating chunks.
Finds `UNIMPL("m", 0xADDR); /* m ops */` for the mnemonics in MN, decodes the instruction from the ELF and replaces the line with
the current tools/simd.py output. Idempotent. usage: simdpatch.py <elf> <gen_dir> (only chunks containing a match are rewritten/recompiled)."""
import sys, re, glob, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lifter
MN = {'rcpss', 'rsqrtss', 'cvttps2pi', 'cvtps2pi', 'cvtpi2ps', 'movq2dq', 'shufpd'}
elf, g = sys.argv[1], sys.argv[2]
img = lifter.Image(elf); L = lifter.Lifter(img); cache = {}
pat = re.compile(r'UNIMPL\("(\w+)", 0x([0-9a-f]+)\); /\* [^*]* \*/')
tot = 0
for p in sorted(glob.glob(g + '/chunk_*.c')):
    s = open(p).read()
    if 'UNIMPL("' not in s: continue
    def rep(m):
        global tot
        if m.group(1) not in MN: return m.group(0)
        ins = lifter.disasm_at(img, int(m.group(2), 16), cache)
        out = L.lift(ins, None)
        if not out or out[0].startswith('UNIMPL'): print('still unimpl', m.group(0)); return m.group(0)
        tot += 1; return ' '.join(out)
    n = pat.sub(rep, s)
    if n != s: open(p, 'w').write(n); print('patched', p)
print('replaced', tot)
