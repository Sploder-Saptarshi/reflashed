"""Compares the sizes and the offsets of the scalar fields of every class that both have: AIR's armv7 modules and a
compile of our headers.

  python3 check_layouts.py <folder with *.ll or *.bc> <output of clang -fdump-record-layouts> [class regex]
"""

import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ir_layout import IRTypes

RECORD_START = re.compile(r'\s+0 \| (?:class|struct|union) (\S.*?)( \(empty\))?$')
RECORD_SIZE = re.compile(r'\[sizeof=(\d+)')
MEMBER = re.compile(r'\s+(\d+)(?::[\d-]+)? \|( +)(.*)$')
# types of one byte, which ir_layout skips too
BYTE_TYPE = re.compile(
    r'^(const )?(char|_Bool|bool|unsigned char|signed char|uint8_t|int8_t|BitField\w*|bool_t)( |\[|:|$)'
)


def load_types(folder):
    types = IRTypes()
    for name in sorted(os.listdir(folder)):
        path = os.path.join(folder, name)
        if name.endswith('.ll'):
            with open(path) as module:
                types.load(module.read())
        elif name.endswith('.bc'):
            types.load(
                subprocess.run(['llvm-dis-18', path, '-o', '-'], capture_output=True, text=True).stdout
            )
    return types


def is_counted(body):
    """Whether a line of the dump is a scalar field: not a member structure or a base, whose fields follow."""
    is_record = re.match(r'(class|struct|union) ', body) and '*' not in body
    if is_record or body.endswith('(base)') or '(base) (empty)' in body or 'virtual base' in body:
        return False
    if 'vtable pointer' in body:
        return True
    type_name = body.rsplit(' ', 1)[0] if ' ' in body else body
    return not BYTE_TYPE.match(type_name) or '*' in type_name


def read_dump(path):
    """class -> (size, offsets of its scalar fields)"""
    layouts = {}
    current = None
    offsets = None
    with open(path) as dump:
        for line in dump:
            line = line.rstrip('\n')
            if current is None:
                start = RECORD_START.match(line)
                if start:
                    current = start.group(1)
                    offsets = set()
                continue
            size = RECORD_SIZE.search(line)
            if size:
                layouts.setdefault(current, (int(size.group(1)), offsets))
                current = None
                continue
            member = MEMBER.match(line)
            if member and is_counted(member.group(3)):
                offsets.add(int(member.group(1)))
    return layouts


def definition_of(types, class_name):
    candidates = (
        form % class_name for form in ('%%"class.%s"', '%%"struct.%s"', '%%class.%s', '%%struct.%s')
    )
    return next((name for name in candidates if name in types.definitions), None)


def main():
    types = load_types(sys.argv[1])
    wanted = re.compile(sys.argv[3]) if len(sys.argv) > 3 else None
    same = different = 0
    for name, (host_size, host_offsets) in sorted(read_dump(sys.argv[2]).items()):
        definition = definition_of(types, name)
        if (wanted and not wanted.search(name)) or not definition:
            continue
        size, offsets = types.layout(definition)
        if size == host_size and set(offsets) == host_offsets:
            same += 1
            continue
        different += 1
        print(
            'DIFF %-50s ir %4d host %4d  ir-only %s  host-only %s'
            % (
                name,
                size,
                host_size,
                sorted(set(offsets) - host_offsets)[:8],
                sorted(host_offsets - set(offsets))[:8],
            )
        )
    print('same', same, 'different', different)


main()
