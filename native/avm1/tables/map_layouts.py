"""Maps arm64 offsets in AIR's structures to armv7 ones, from AIR's own two builds.

  python3 -I map_layouts.py <folder with arm64/ and armv7/> <result>

The layouts are LayoutDump's (retarget/passes/), a file for each module. Both builds have the same source, so a structure has
the same scalars in the same order in both. The result: {structure: {"leaves": [[arm64 offset, armv7 offset], ...]}}, of
the first module that has a structure of that name.
"""

import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from air import read_layouts
from names import is_struct, struct_name, without_number


def scalars(layouts, ir_type, offset, size):
    """The offsets of all scalars in a type. Bytes in an array count as one, as do structures that are not known."""
    layout = layouts.get(struct_name(ir_type)) if is_struct(ir_type) else None
    if layout:
        _, fields = layout
        return [
            o for field in fields for o in scalars(layouts, field.type, offset + field.offset, field.size)
        ]
    array = re.match(r'\[(\d+) x (.*)\]$', ir_type)
    if not array or array[2] == 'i8' and array[1] != '0':
        return [offset]
    count = int(array[1])
    return [
        o
        for i in range(count)
        for o in scalars(layouts, array[2], offset + i * (size // count), size // count)
    ]


def main():
    folder, result = sys.argv[1:]
    maps = {}
    for file in sorted(os.listdir(os.path.join(folder, 'arm64'))):
        arm64, armv7 = (
            read_layouts(os.path.join(folder, architecture, file)) for architecture in ('arm64', 'armv7')
        )
        for name in arm64.keys() & armv7.keys():
            leaves = [scalars(layouts, '%' + name, 0, 0) for layouts in (arm64, armv7)]
            if len(arm64[name][1]) == len(armv7[name][1]) and len(leaves[0]) == len(leaves[1]):
                maps.setdefault(without_number(name), {'leaves': list(zip(*leaves))})
    with open(result, 'w') as output:
        json.dump(maps, output)
    print('%d structures' % len(maps))


main()
