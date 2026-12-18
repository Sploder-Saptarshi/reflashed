#!/usr/bin/env python3
"""Export .rel.dyn GLOB_DAT fixups as JSON: defined symbols get their address, undefined ones are named."""
import json, sys
from elftools.elf.elffile import ELFFile
f = ELFFile(open(sys.argv[1], 'rb'))
ds = f.get_section_by_name('.dynsym'); rel = f.get_section_by_name('.rel.dyn')
out = []
for r in rel.iter_relocations():
    s = ds.get_symbol(r['r_info_sym'])
    t = r['r_info_type']
    if t == 0: continue
    if s['st_shndx'] == 'SHN_UNDEF':
        out.append({'off': r['r_offset'], 'name': s.name, 'kind': 'func' if s['st_info']['type'] == 'STT_FUNC' else 'obj', 'size': s['st_size'], 'type': t})
    else:
        out.append({'off': r['r_offset'], 'addr': s['st_value'], 'type': t})
json.dump(out, open(sys.argv[2], 'w'))
print(len(out), 'got fixups')
