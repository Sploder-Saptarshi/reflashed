#!/usr/bin/env python3 -I
"""usage: jt_scan.py <objdump -d -M intel text> <elf> [got] -- list PIC switch-table case targets (mov R,ebx; sub R,[ebx+i*4-D]; jmp R  /  mov R,[ebx+i*4-D]; add R,ebx; jmp R)."""
import re, sys, struct
dis = open(sys.argv[1]).read().split('\n'); elf = open(sys.argv[2], 'rb').read(); GOT = int(sys.argv[3], 16) if len(sys.argv) > 3 else 0x8f12ff4
ph_off, = struct.unpack_from('<I', elf, 28); phentsize, phnum = struct.unpack_from('<HH', elf, 42); segs = []
for i in range(phnum):
    t, off, va, pa, fsz, msz, fl, al = struct.unpack_from('<8I', elf, ph_off + i * phentsize)
    if t == 1: segs.append((va, fsz, off))
def rd(a):
    for va, fsz, off in segs:
        if va <= a < va + fsz: return struct.unpack_from('<i', elf, off + a - va)[0]
    return None
txt_lo, txt_hi = 0x8000000, 0x8f00000
out = set(); sites = 0
pat_sub = re.compile(r'sub +e\w\w,DWORD PTR \[ebx\+e\w\w\*4-0x([0-9a-f]+)\]'); pat_mov = re.compile(r'mov +e\w\w,DWORD PTR \[ebx\+e\w\w\*4-0x([0-9a-f]+)\]')
for n, l in enumerate(dis):
    if not re.search(r'\sjmp +e[a-ds][xi]$', l): continue
    sign = None
    for k in range(n - 1, max(0, n - 4), -1):
        m = pat_sub.search(dis[k])
        if m: sign, D = -1, int(m.group(1), 16); break
        m = pat_mov.search(dis[k])
        if m: sign, D = 1, int(m.group(1), 16); break
    if sign is None: continue
    sites += 1; N = None
    for k in range(n - 1, max(0, n - 14), -1):
        m = re.search(r'cmp +\w+,0x([0-9a-f]+)$', dis[k])
        if m and re.search(r'\bja\b', dis[k + 1]): N = int(m.group(1), 16) + 1; break
    tab = GOT - D; i = 0
    while N is None and i < 400:
        v = rd(tab + 4 * i); t = None if v is None else GOT + sign * v
        if t is None or not (txt_lo <= t < txt_hi): break
        i += 1
    cnt = N if N is not None else i
    for j in range(cnt):
        v = rd(tab + 4 * j)
        if v is None: break
        t = GOT + sign * v
        if txt_lo <= t < txt_hi: out.add(t)
sys.stderr.write('%d sites, %d targets\n' % (sites, len(out)))
print(','.join('%x' % a for a in sorted(out)))
