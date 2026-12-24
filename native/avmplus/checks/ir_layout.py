"""The layout of structures on armv7 (iOS apcs-gnu), from the type definitions in LLVM IR.

types = IRTypes()
types.load(text_of_a_module)
size, offsets = types.layout('%"class.avmplus::AvmCore"')

The offsets are those of the scalar fields; bytes (i8 and i1, padding among them) are skipped.
"""

import re

# size and alignment of the scalar types
SCALARS = {
    'i1': (1, 1),
    'i8': (1, 1),
    'i16': (2, 2),
    'i32': (4, 4),
    'i64': (8, 4),
    'float': (4, 4),
    'double': (8, 4),
    'ptr': (4, 4),
    'half': (2, 2),
}
BYTES = ('i1', 'i8')

DEFINITION = re.compile(r'^(%"[^"]+"|%[\w.:$]+) = type (.*)$', re.M)


def align_up(value, alignment):
    return (value + alignment - 1) // alignment * alignment


def split_fields(body):
    """The types of a structure's body, which are separated by the commas outside any brackets."""
    fields = []
    depth = 0
    field = ''
    for character in body:
        if character in '{[<(':
            depth += 1
        if character in '}]>)':
            depth -= 1
        if character == ',' and depth == 0:
            fields.append(field.strip())
            field = ''
        else:
            field += character
    if field.strip():
        fields.append(field.strip())
    return fields


def parse(text):
    """(kind, ...) of a type that is no scalar."""
    text = text.strip()
    if text == 'opaque':
        return ('opaque',)
    if text.startswith('<{'):
        return ('struct', True, split_fields(text[2:-2]))  # packed
    if text.startswith('{'):
        return ('struct', False, split_fields(text[1:-1]))
    for opening, kind in (('[', 'array'), ('<', 'vector')):
        if text.startswith(opening):
            count, element = re.match(r'.(\d+) x (.*).$', text).groups()
            return (kind, int(count), element)
    return ('named', text)


class IRTypes:
    def __init__(self):
        self.definitions = {}

    def load(self, module_text):
        for name, body in DEFINITION.findall(module_text):
            self.definitions.setdefault(name, body.strip())

    def size_and_alignment(self, text):
        if text in SCALARS:
            return SCALARS[text]
        kind, *rest = parse(text)
        if kind == 'named':
            name = rest[0]
            return self.size_and_alignment(self.definitions[name]) if name in self.definitions else (0, 1)
        if kind == 'array':
            count, element = rest
            size, alignment = self.size_and_alignment(element)
            return (size * count, alignment)
        if kind == 'vector':
            count, element = rest
            size = self.size_and_alignment(element)[0] * count
            return (size, size if size <= 8 else 4)
        if kind == 'struct':
            packed, fields = rest
            end, alignment = self._place_fields(packed, fields)[1:]
            return (end, alignment)
        return (0, 1)

    def _place_fields(self, packed, fields):
        """The fields' offsets, then the structure's size and alignment."""
        offsets = []
        offset = 0
        alignment = 1
        for field in fields:
            size, field_alignment = self.size_and_alignment(field)
            if not packed:
                offset = align_up(offset, field_alignment)
                alignment = max(alignment, field_alignment)
            offsets.append(offset)
            offset += size
        return offsets, offset if packed else align_up(offset, alignment), alignment

    def scalar_offsets(self, text, base=0):
        if text in SCALARS:
            return set() if text in BYTES else {base}
        kind, *rest = parse(text)
        if kind == 'named' and rest[0] in self.definitions:
            return self.scalar_offsets(self.definitions[rest[0]], base)
        if kind == 'array':
            count, element = rest
            # clang dumps an array as one line
            return set() if element in BYTES or count == 0 else {base}
        if kind == 'struct':
            packed, fields = rest
            offsets = self._place_fields(packed, fields)[0]
            found = set()
            for field, offset in zip(fields, offsets):
                found |= self.scalar_offsets(field, base + offset)
            return found
        return set()

    def layout(self, name):
        return self.size_and_alignment(name)[0], sorted(self.scalar_offsets(name))
