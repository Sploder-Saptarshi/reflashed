#!/usr/bin/env python3
"""Rebase a 32-bit x86 shared object to a fixed load address and pre-apply its relocations,
so the rest of the toolchain can treat it like a non-PIE executable.
usage: rebase.py in.so out.elf imports.json [BASE]
Undefined-symbol references (text relocs) are bound to fake addresses FAKE+16*i; imports.json maps name->addr."""
import sys, struct, json
from elftools.elf.elffile import ELFFile
src, dst, jout = sys.argv[1:4]
BASE = int(sys.argv[4], 0) if len(sys.argv) > 4 else 0x8000000
FAKE = 0xf000000
raw = bytearray(open(src, 'rb').read())
e = ELFFile(open(src, 'rb'))
loads = [(s['p_vaddr'], s['p_offset'], s['p_filesz']) for s in e.iter_segments() if s['p_type'] == 'PT_LOAD']
def foff(va):
    for v, o, fs in loads:
        if v <= va < v + fs: return o + va - v
    return None
def rd(va): o = foff(va); return struct.unpack_from('<I', raw, o)[0]
def wr(va, x):
    o = foff(va)
    if o is None: return   # bss etc.
    struct.pack_into('<I', raw, o, x & 0xffffffff)
ds = e.get_section_by_name('.dynsym')
syms = list(ds.iter_symbols())
imports = {}
def fake(name):
    if name not in imports: imports[name] = FAKE + 16 * len(imports)
    return imports[name]
def sval(i):
    s = syms[i]
    if s['st_shndx'] == 'SHN_UNDEF':
        if s['st_info']['bind'] == 'STB_WEAK' and s['st_info']['type'] == 'STT_NOTYPE': return 0
        return fake(s.name)
    return s['st_value'] + BASE
stats = {}
for secname in ('.rel.dyn', '.rel.plt'):
    sec = e.get_section_by_name(secname)
    for k, r in enumerate(sec.iter_relocations()):
        t = r['r_info_type']; off = r['r_offset']; si = r['r_info_sym']
        ent = sec['sh_offset'] + k * 8
        stats[t] = stats.get(t, 0) + 1
        keep = False
        if t == 8:                       # RELATIVE
            wr(off, rd(off) + BASE) if foff(off) is not None else None
        elif t == 1:                     # R_386_32
            wr(off, rd(off) + sval(si))
        elif t == 2:                     # PC32
            wr(off, rd(off) + sval(si) - (off + BASE))
        elif t in (6, 7):                # GLOB_DAT / JUMP_SLOT: left for got.py / plt
            keep = True
        else:
            print('unhandled reloc', t); keep = True
        if keep: struct.pack_into('<I', raw, ent, off + BASE)
        else: struct.pack_into('<II', raw, ent, 0, 0)    # R_386_NONE at 0
print('relocs', stats, 'imports', len(imports))
# dynsym: rebase defined symbols
for i, s in enumerate(syms):
    if s['st_shndx'] not in ('SHN_UNDEF', 'SHN_ABS') and s['st_info']['type'] != 'STT_TLS':
        o = ds['sh_offset'] + i * 16 + 4
        struct.pack_into('<I', raw, o, s['st_value'] + BASE)
# program headers
phoff, phes, phn = e['e_phoff'], e['e_phentsize'], e['e_phnum']
for i in range(phn):
    o = phoff + i * phes
    va, pa = struct.unpack_from('<II', raw, o + 8)
    struct.pack_into('<II', raw, o + 8, va + BASE, pa + BASE)
# section headers
shoff, shes, shn = e['e_shoff'], e['e_shentsize'], e['e_shnum']
for i in range(shn):
    o = shoff + i * shes
    a = struct.unpack_from('<I', raw, o + 12)[0]
    if a: struct.pack_into('<I', raw, o + 12, a + BASE)
struct.pack_into('<I', raw, 24, e['e_entry'] + BASE)
open(dst, 'wb').write(raw)
json.dump({'base': BASE, 'imports': imports, 'init': e.get_section_by_name('.init')['sh_addr'] + BASE,
           'init_array': ([rd(a) for a in range(e.get_section_by_name('.init_array')['sh_addr'], e.get_section_by_name('.init_array')['sh_addr'] + e.get_section_by_name('.init_array')['sh_size'], 4)] if e.get_section_by_name('.init_array') else []),   # .ctors-style libs run ctors from .init
           'exports': {s.name: s['st_value'] + BASE for s in syms if s['st_shndx'] not in ('SHN_UNDEF',) and s.name}}, open(jout, 'w'))
