#!/usr/bin/env python3 -I
"""usage: jt_scan2.py <elf> [got] -- capstone sweep that skips inline PIC switch tables (so code after a table is decoded
correctly) and prints all case targets: mov R,ebx; sub R,[ebx+i*4-D]; jmp R  /  mov R,[ebx+i*4-D]; add R,ebx; jmp R.
Iterates until no new tables appear. Output: comma-separated hex targets (feed to gen.py --add)."""
import sys, struct
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone.x86 import X86_OP_MEM, X86_OP_REG, X86_OP_IMM
elf = open(sys.argv[1], 'rb').read(); GOT = int(sys.argv[2], 16) if len(sys.argv) > 2 else 0x8f12ff4
ph_off, = struct.unpack_from('<I', elf, 28); phentsize, phnum = struct.unpack_from('<HH', elf, 42); segs = []
for i in range(phnum):
    t, off, va, pa, fsz, msz, fl, al = struct.unpack_from('<8I', elf, ph_off + i * phentsize)
    if t == 1: segs.append((va, fsz, off))
def rd(a):
    for va, fsz, off in segs:
        if va <= a < va + fsz: return struct.unpack_from('<i', elf, off + a - va)[0]
LO, HI = 0x8000000, 0x8f00000
def rdb(lo, hi):
    for va, fsz, off in segs:
        if va <= lo < va + fsz: return elf[off + lo - va: off + min(hi, va + fsz) - va]
md = Cs(CS_ARCH_X86, CS_MODE_32); md.detail = True
text = rdb(LO, HI)
tables = {}  # tab addr -> (sign, N or None)
def sweep():
    found = {}
    holes = sorted((t, t + 4 * (n if n else 0)) for t, (s, n) in tables.items())
    addr = LO; hi = 0
    while addr < HI:
        # skip data holes
        for a, b in holes:
            if a <= addr < b: addr = b
        nxt = min([a for a, b in holes if a > addr] + [HI])
        hist = []
        for ins in md.disasm(text[addr - LO: nxt - LO], addr):
            hist.append(ins); addr = ins.address + ins.size
            if len(hist) > 60: hist.pop(0)
            if ins.mnemonic != 'jmp' or len(ins.operands) != 1 or ins.operands[0].type != X86_OP_REG: continue
            r = ins.operands[0].reg
            for k in range(len(hist) - 2, max(-1, len(hist) - 5), -1):
                h = hist[k]
                if h.mnemonic in ('sub', 'mov') and len(h.operands) == 2 and h.operands[1].type == X86_OP_MEM and h.operands[0].type == X86_OP_REG and h.operands[0].reg == r:
                    m = h.operands[1].mem
                    if m.scale == 4 and m.disp < 0 and m.base != 0 and h.reg_name(m.base) == 'ebx' and m.index:
                        tab = GOT + m.disp; sign = -1 if h.mnemonic == 'sub' else 1; N = None
                        for j in range(len(hist) - 2, -1, -1):
                            c = hist[j]
                            if c.mnemonic == 'cmp' and c.operands[1].type == X86_OP_IMM and j + 1 < len(hist):
                                nm = hist[j + 1].mnemonic
                                if nm in ('ja', 'jbe'): N = c.operands[1].imm + 1; break
                                if nm in ('jae', 'jb'): N = c.operands[1].imm; break
                        found[tab] = (sign, N); break
        if addr < nxt: addr += 1  # undecodable byte: resync
    return found
for it in range(8):
    f = sweep(); new = {t: v for t, v in f.items() if t not in tables}
    sys.stderr.write('pass %d: %d tables (%d new)\n' % (it, len(f), len(new)))
    # unbounded tables: determine extent by scanning
    for t, (s, n) in list(f.items()):
        if n is None:
            i = 0
            while i < 400:
                v = rd(t + 4 * i); tg = None if v is None else GOT + s * v
                if tg is None or not (LO <= tg < HI): break
                i += 1
            f[t] = (s, i)
    tables.update(f)
    if not new: break
out = set()
for t, (s, n) in tables.items():
    for j in range(n):
        v = rd(t + 4 * j)
        if v is None: break
        tg = GOT + s * v
        if LO <= tg < HI: out.add(tg)
sys.stderr.write('%d tables, %d targets\n' % (len(tables), len(out)))
print(','.join('%x' % a for a in sorted(out)))
