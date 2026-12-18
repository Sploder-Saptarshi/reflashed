"""Find code in .text not covered by discovered functions (e.g. native thunk tables with no prologue/data xrefs).
usage: python3 tools/gaps.py <elf> [out.txt]   -- writes candidate entry addresses (hex per line); append to tools/extra_entries.txt"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen
from gen import *
img = Image(sys.argv[1]); cache = {}
seeds = {img.entry} | set(img.exports.values())
if img.initfn: seeds.add(img.initfn)
seeds |= gen.load_extra() | seeds_from_data(img)
funcs, bodies = discover(img, seeds, cache)
cov = bytearray(img.text[1] - img.text[0])
for b in bodies.values():
    for a, i in b.items():
        o = a - img.text[0]
        if 0 <= o < len(cov): cov[o:o + i.size] = b'\x01' * i.size
import capstone
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
TERM = ('ret', 'jmp', 'ud2', 'hlt')
cands = []
i = 0; L = len(cov); base = img.text[0]
while i < L:
    if cov[i]: i += 1; continue
    j = i
    while j < L and not cov[j]: j += 1
    # gap [i,j): skip padding then split at terminals
    a = base + i; end = base + j
    sec = img.elf.get_section_by_name('.text'); d = sec.data(); data = d[a - sec['sh_addr']: end - sec['sh_addr']]
    p = 0
    while p < len(data) and data[p] in (0x90, 0xcc, 0x00): p += 1
    # linear sweep with split
    q = p; start = None
    while q < len(data):
        if start is None:
            while q < len(data) and data[q] in (0x90, 0xcc, 0x00): q += 1
            if q >= len(data): break
            start = a + q
        got = list(md.disasm(data[q:q + 15], a + q, 1))
        if not got: start = None; q += 1; continue
        ins = got[0]; q += ins.size
        if ins.mnemonic in TERM:
            if start is not None: cands.append(start)
            start = None
    i = j
out = sys.argv[2] if len(sys.argv) > 2 else '/tmp/gap_cands.txt'
open(out, 'w').write(''.join(f'{c:08x}\n' for c in cands))
print(len(cands), 'candidates; uncovered bytes', sum(1 for x in cov if not x), 'of', len(cov))
