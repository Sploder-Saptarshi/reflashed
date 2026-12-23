"""Finds the place in AIR's structures of a field that Flash Player's code uses.

A row says: Flash Player's <type>+<offset> is this field (a path of indices) of AIR's armv7 structure, with a value of this
kind. Its witness is a function on each side that uses the field, by which fp35lift checks the row.
"""

import collections
import re

from air import pointee_name, scalar_in, type_at
from names import (
    WRAPPER,
    cxx_name,
    is_struct,
    is_wrapper,
    mangled_scope,
    struct_name,
    without_number,
)

Row = collections.namedtuple('Row', 'armv7 value witness note')

# A use of the field at `offset` of `type` in a function of Flash Player's. `width`: of the value read or written, None if
# unknown. `is_address`: the code only makes the field's address, and passes it as a `passed_as` (or None)
Use = collections.namedtuple('Use', 'function type offset width is_float is_address passed_as')

LOADS = [
    (r'(LD|ST)U?R(BB|SBW|SBX)', 1),
    (r'(LD|ST)U?R(HH|SHW|SHX)', 2),
    (r'(LD|ST)U?R[SW]|LDU?RSW|(LD|ST)P[SW]', 4),
    (r'(LD|ST)U?R[XD]|(LD|ST)P[XD]', 8),
    (r'(LD|ST)U?RQ|(LD|ST)PQ', 16),
]


def width_of(opcode):
    """The bytes that one register of LLVM's opcode (LDRBBui, STPXi) holds, or None"""
    for pattern, width in LOADS:
        if re.fullmatch('(' + pattern + ')(ui|i|roX|roW|pre|post)', opcode):
            return width
    return None


def is_float(opcode):
    return re.match(r'(LD|ST)U?R[SD](ui|i|ro|pre|post)', opcode) is not None


def field_key(class_name, offset):
    return '%s+0x%04x' % (class_name, offset)


class FieldRows:
    def __init__(self, air, flash_player, field_map, fixes):
        """`field_map`: match_fields.py's {structure: {Flash Player's offset: AIR's armv7 offset}}. `fixes`: {(type,
        offset): (path, value, evidence)}, from layout_fixes.tsv"""
        self.air = air
        self.flash_player = flash_player
        self.field_map = field_map
        self.fixes = fixes
        self.offsets_found = collections.defaultdict(dict)  # like field_map, from the rows made so far

    def find(self, use):
        """The row, or None"""
        struct = self.air.struct_named(use.type) or self.air.struct_named(re.sub(r'<.*>$', '', use.type))
        if (use.type, use.offset) in self.fixes:
            return self._fixed(struct, use)
        if not struct:
            return None
        wrapper = WRAPPER.match(use.type)
        if wrapper and use.offset == 0:
            return self._pointer_in_wrapper(struct, wrapper[2], use)
        offset = self._mapped_offset(struct, use.offset)
        if offset is None:
            offset = self._offset_between_neighbours(struct, use)
        if offset is None:
            return None
        self.offsets_found[struct].setdefault(use.offset, offset)
        return self._used_in_air(struct, offset, use) or self._not_used_in_air(struct, offset, use)

    def _fixed(self, struct, use):
        path, value, evidence = self.fixes[use.type, use.offset]
        if path == 'absent':
            return Row('-', 'absent', use.function + ' -', evidence)
        for air_use in self.air.uses_of(struct):
            if air_use.path == path:
                return Row(_place(struct, path), value, _witness(use, air_use), 'layout_fixes: ' + evidence)
        return None

    def _pointer_in_wrapper(self, struct, pointee, use):
        starts = [u for u in self.air.uses_of(struct) if u.offset == 0 and set(u.path) <= {'0', '.'}]
        if not starts:
            return None
        shortest = min(starts, key=lambda u: len(u.path))
        return Row(_place(struct, shortest.path), 'ptr:' + pointee, _witness(use, shortest), 'one pointer')

    # AIR's offset of a field

    def _mapped_offset(self, struct, offset, depth=0):
        field_map = self.field_map.get(struct, {})
        if offset in field_map:
            return field_map[offset]

        # a member of the base class, which both builds have first, and before any mapped field that lies behind it
        _, fields = self.air.armv7.get(struct, (0, []))
        if depth < 4 and fields and fields[0].offset == 0 and is_struct(fields[0].type):
            base = without_number(struct_name(fields[0].type))
            behind = [flash for flash, air in field_map.items() if air >= fields[0].size]
            if base in self.air.armv7 and offset < min(behind, default=offset + 1):
                found = self._mapped_offset(base, offset, depth + 1)
                if found is not None:
                    return found

        # Flash Player has the structure as AIR's own arm64 build has it
        leaves = {leaf[0]: leaf[1] for leaf in self.air.layout_map.get(struct, {'leaves': []})['leaves']}
        if all(leaves.get(flash) == air for flash, air in field_map.items()):
            return leaves.get(offset)
        return None

    def _offset_between_neighbours(self, struct, use):
        """Of the fields between the places of the mapped fields before and after it, the only one of its kind"""
        if struct not in self.air.armv7 or not (use.is_address or use.width):
            return None
        _, fields = self.air.armv7[struct]
        anchors = {**self.offsets_found[struct], **self.field_map.get(struct, {})}
        before = max((offset for offset in anchors if offset < use.offset), default=None)
        after = min((offset for offset in anchors if offset > use.offset), default=None)
        if before is None or after is None:
            return None

        # a run of like members, at a fixed step in each build
        run = [field for field in fields if anchors[before] <= field.offset <= anchors[after]]
        if len(run) > 2 and len({(field.size, field.type) for field in run}) == 1:
            step, rest = divmod(after - before, len(run) - 1)
            if rest == 0 and (use.offset - before) % step == 0:
                return run[(use.offset - before) // step].offset

        candidates = [field.offset for field in run if _is_alike(field, use)]
        candidates = [offset for offset in candidates if anchors[before] < offset < anchors[after]]
        if len(candidates) == 1 or candidates and use.offset - before <= 8:
            return candidates[0]
        return None

    # The path to it, and its kind

    def _used_in_air(self, struct, offset, use):
        """The shortest path by which AIR's code uses the field"""
        rows = []
        for air_use in self.air.uses_of(struct):
            types = self.air.types[air_use.module]
            path = [int(index) for index in air_use.path.split('.')]
            ir_type = type_at(types, air_use.struct, path) if air_use.offset == offset else None
            value = _value(types, ir_type, use) if ir_type else None
            if not value:
                continue
            witness = _witness(use, air_use)
            while (
                use.is_address and len(path) > 1 and path[-1] == 0
            ):  # the member itself, not what it starts with
                member = cxx_name(struct_name(type_at(types, air_use.struct, path[:-1])))
                wrapper = WRAPPER.match(value.removeprefix('obj:'))
                if not is_wrapper(member):
                    value = 'obj:' + member
                elif wrapper:
                    value = 'obj:%s<%s>' % (member, wrapper[2])
                path.pop()
                witness = witness.rstrip('~') + '~'
            rows.append((len(path), Row(_place(struct, path), value, witness, 'fieldmatch')))
        return min(rows, key=lambda row: row[0])[1] if rows else None

    def _not_used_in_air(self, struct, offset, use):
        """The field by the layout. The witness is an AIR function that uses another field of the structure."""
        index = next((i for i, field in enumerate(self.air.armv7[struct][1]) if field.offset == offset), None)
        if index is None:
            return None
        for air_use in self.air.uses_of(struct):
            types = self.air.types[air_use.module]
            ir_type = type_at(types, air_use.struct, [index])
            if not ir_type:
                continue
            value = _value(types, ir_type, use)
            witness = _witness(use, air_use) + '~'
            return Row(_place(struct, [index]), value, witness, 'between mapped members') if value else None
        return None

    # Base classes

    def base_classes(self, class_name, base, function):
        """[(class, row of its base class)] from a class down to one of its bases, as which `function` passes it on"""
        struct = self.air.struct_named(class_name) or self.air.struct_named(re.sub(r'<.*>$', '', class_name))
        types = next((types for types in self.air.types.values() if struct in types), None)
        if not types:
            return []
        template = base.split('<')[0]
        chain = [struct]
        while cxx_name(chain[-1]) not in (base, template):
            first = type_at(types, chain[-1], [0]) or ''
            if not is_struct(first):
                return []
            chain.append(struct_name(first))

        argument = WRAPPER.match(class_name)

        def full_name(name):
            return '%s<%s>' % (name, argument[2]) if argument and is_wrapper(name) else name

        rows = []
        for i, (derived, inner) in enumerate(zip(chain, chain[1:])):
            derived, inner = without_number(derived), cxx_name(inner)
            name = class_name if i == 0 else full_name(cxx_name(derived))
            base_name = base if inner == template else full_name(inner)
            witness = function if i == 0 else self._function_using_base(cxx_name(derived), inner, argument)
            if not witness:
                # nothing in Flash Player shows the inner classes: the outer one starts with the base itself
                return [(class_name, self._start_of(chain, base, function))]
            uses = self.air.uses_of(derived)
            if uses:
                air_use = next((u for u in uses if u.path == '0'), uses[0])
                inexact = '' if air_use.path == '0' else '~'
                place = _place(derived, [0])
                row = Row(
                    place, 'obj:' + base_name, _witness(witness, air_use) + inexact, 'base class ' + inner
                )
            else:  # a base class at the same address
                row = Row('-', 'base:' + base_name, witness + ' -', 'base class no AIR code names')
            rows.append((name, row))
        return rows

    def _start_of(self, chain, base, function):
        path = '.'.join('0' * (len(chain) - 1))
        struct = without_number(chain[0])
        uses = self.air.uses_of(struct)
        air_use = next((u for u in uses if u.path == path), uses[0])
        inexact = '' if air_use.path == path else '~'
        return Row(
            _place(struct, path), 'obj:' + base, _witness(function, air_use) + inexact, 'base class ' + base
        )

    def _function_using_base(self, derived, base, argument):
        """A function that passes its `this` to the base class: the constructor. Of a wrapper, another method that calls
        one of the inner wrapper's"""
        functions = self.flash_player.functions
        if not (argument and is_wrapper(derived)):
            return next((f for f in functions if f.startswith(mangled_scope(derived) + 'C2E')), None)
        if not is_wrapper(base):
            return None
        scope, base_scope = (mangled_scope('%s<%s>' % (name, argument[2])) for name in (derived, base))
        for function in sorted(functions):
            if function.startswith(scope) and not re.match(r'[CD][0-2]E', function[len(scope) :]):
                if any(
                    c.startswith(base_scope) and c in functions for c in self.flash_player.callees(function)
                ):
                    return function
        return None


def _place(struct, path):
    return '%s:%s' % (struct, path if isinstance(path, str) else '.'.join(map(str, path)))


def _witness(use, air_use):
    function = use if isinstance(use, str) else use.function
    return '%s %s:%s' % (function, air_use.module, air_use.function)


def _is_alike(field, use):
    if use.is_address:
        if not is_struct(field.type):
            return False
        name = cxx_name(struct_name(field.type))
        wanted = use.passed_as
        return (
            wanted is None or name == wanted.split('<')[0] or bool(WRAPPER.match(wanted)) and is_wrapper(name)
        )
    if (field.type in ('float', 'double')) != use.is_float:
        return False
    is_word = field.size == 4 and field.type in ('ptr', 'i32')
    return field.size == use.width or use.width == 8 and not use.is_float and is_word


def _value(types, ir_type, use):
    """How fp35lift names the kind of a field, or None if it is not what the use needs"""
    scalar = scalar_in(types, ir_type)
    if not use.is_address:
        if is_struct(scalar) or scalar.startswith('['):
            return None
        if scalar.endswith('*'):
            return 'ptr:' + pointee_name(scalar)
        return 'word' if scalar == 'i32' and use.width == 8 else '-'
    if not is_struct(ir_type):
        return None
    name = cxx_name(struct_name(ir_type))
    if use.passed_as and use.passed_as.split('<')[0] == name:
        return 'obj:' + use.passed_as
    if not is_wrapper(name):
        return 'obj:' + name
    # it may be passed as another wrapper of the same pointee
    wrapper = WRAPPER.match(use.passed_as or '')
    pointee = wrapper[2] if wrapper else pointee_name(scalar) if scalar.endswith('*') else 'void'
    return None if pointee in ('void', 'void*', 'char') else 'obj:%s<%s>' % (name, pointee)
