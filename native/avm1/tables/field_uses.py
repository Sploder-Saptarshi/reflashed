"""Which fields of which classes the functions of both players use.

In Flash Player's code it follows the objects that a function has as arguments through its registers and its frame, to the
loads and stores relative to them. If AIR's place of a field is known, it follows the objects that the field points to or
holds, too.
"""

import collections
import functools
import os
import re

from air import scalar_in
from flash_player import callee_of, is_jump, split_operands
from names import demangle, is_struct, parse_signature, struct_name, without_number

Uses = collections.namedtuple('Uses', 'fields calls')  # {structure: {offset}}, [function]

FRAME = ('sp', 'x29')
MEMORY = re.compile(r'(ld|st)(u?r(b|h|sb|sh|sw)?|p)')
ADDRESS = re.compile(r'\[(\w+)(?:,\s*#(-?(?:0x)?[0-9a-fA-F]+))?\]')


def number(operand):
    """'#0x10' -> 16, or None"""
    match = re.fullmatch(r'#(-?(?:0x)?[0-9a-fA-F]+)', operand)
    return int(match[1], 0) if match else None


def whole(register):
    """'w3' -> 'x3'"""
    return re.sub(r'^w(?=\d+$)', 'x', register)


class Types:
    """The structures of objects, by AIR's names"""

    def __init__(self, air, matches):
        self.air = air
        self.matches = matches
        self.fields = self._fields() if matches else {}
        self.of_result = functools.cache(self._of_result)

    def _fields(self):
        """{structure: {AIR's offset: ('pointer' or 'object', structure)}}"""
        definitions = {}
        for types in self.air.types.values():
            for name, fields in types.items():
                definitions.setdefault(without_number(name), fields)
        return {
            struct: {
                field.offset: self._object_in(definitions, ir_type)
                for field, ir_type in zip(layout, definitions.get(struct, []))
            }
            for struct, (_, layout) in self.air.armv7.items()
        }

    @staticmethod
    def _object_in(definitions, ir_type):
        scalar = scalar_in(definitions, ir_type)  # GCMember<T> is a pointer to a T
        if re.fullmatch(r'%[^*]+\*', scalar):
            return 'pointer', without_number(struct_name(scalar[:-1]))
        return ('object', without_number(struct_name(ir_type))) if is_struct(ir_type) else None

    def of_argument(self, cxx_type):
        """The structure that a pointer or reference points to, or None"""
        reference = re.match(r'^MMgc::GCAPI::GCRef<(.+)>$', cxx_type)
        pointer = reference[1] + '*' if reference else cxx_type
        if not pointer.endswith(('*', '&')):
            return None
        return self.air.struct_named(re.sub(r'\bconst\b', '', pointer.rstrip('*&')).strip())

    def _of_result(self, function):
        """The structure that the result of a function points to, or None. As of_result, it is cached"""
        ir_type = self.air.return_types.get(function, '')
        if re.fullmatch(r'%[^*]+\*', ir_type):
            return without_number(struct_name(ir_type[:-1]))
        name = demangle(function)
        match = re.search(r'::operator ([\w:<>, ]+?)\s*\*\(\) const$', name) or re.search(
            r'GC(?:Ref|Member)<([\w:]+)>::operator->\(\) const$', name
        )
        return self.of_argument(match[1] + '*') if match else None

    def of_field(self, struct, offset):
        """('pointer' or 'object', structure), or None"""
        air_offset = self.matches.get(struct, {}).get(offset)
        return self.fields.get(struct, {}).get(air_offset)


class Tracer:
    """Follows the objects through one function."""

    def __init__(self, types, function):
        self.types = types
        self.registers = self._arguments(function)  # {'x0': structure that it points to}
        self.frame = {}  # the same for the words of the frame, by their offset from sp
        self.frame_pointer = 0  # x29 - sp
        self.fields = collections.defaultdict(set)
        self.calls = []

    def _arguments(self, function):
        scope, arguments = parse_signature(demangle(function))
        structs = [self.types.of_argument(a) for a in arguments if a not in ('float', 'double')]
        if scope:  # a static method has no `this`, but the votes of match_fields.py drop what is wrong
            structs.insert(0, self.types.of_argument(scope + '*'))
        return {'x%d' % i: struct for i, struct in enumerate(structs[:8]) if struct}

    def run(self, code):
        for instruction in code:
            op, operands = instruction.op, split_operands(instruction.operands)
            if op == 'bl':
                self._call(callee_of(instruction))
            elif op == 'mov':
                self._set(operands[0], self.registers.get(operands[1]))
            elif op == 'add':
                self._add(*operands)
            elif MEMORY.fullmatch(op):
                self._access(op, instruction.operands)
            elif op != 'cmp' and not is_jump(op):
                self._set(operands[0], None)

    def _set(self, register, struct):
        if struct and register.startswith('x'):
            self.registers[register] = struct
        else:
            self.registers.pop(whole(register), None)

    def _call(self, callee):
        self.calls.append(callee)
        for i in range(19):
            self.registers.pop('x%d' % i, None)
        self._set('x0', self.types.of_result(callee))

    def _add(self, target, source, addend, shift=''):
        offset = number(addend)
        if target == 'x29' and source == 'sp':
            self.frame_pointer = offset
            return
        struct = self.registers.get(source)
        kind = member = None
        if struct and offset is not None:
            offset <<= 12 if shift == 'lsl #12' else 0
            self.fields[struct].add(offset)
            kind, member = self.types.of_field(struct, offset) or (None, None)
        self._set(target, member if kind == 'object' else None)

    def _access(self, op, operands):
        address = ADDRESS.search(operands)
        if not address:
            return
        base, offset = address[1], int(address[2] or '0', 0)
        registers = split_operands(operands[: address.start()].rstrip(', '))
        if base in FRAME:
            self._access_frame(op, registers, offset + (self.frame_pointer if base == 'x29' else 0))
            return
        struct = self.registers.get(base)
        if struct:
            self.fields[struct].add(offset)
        if op.startswith('ld'):
            for register in registers:
                self._set(register, None)
            kind, pointee = struct and self.types.of_field(struct, offset) or (None, None)
            if kind == 'pointer' and len(registers) == 1:
                self._set(registers[0], pointee)

    def _access_frame(self, op, registers, place):
        for i, register in enumerate(registers):
            word = place + 8 * i
            if op.startswith('ld'):
                self._set(register, self.frame.get(word))
            else:
                self.frame[word] = self.registers.get(register)


def flash_player_uses(functions, air, matches):
    """{function: Uses}. `matches`: {structure: {Flash Player's offset: AIR's offset}}"""
    types = Types(air, matches)
    uses = {}
    for function, code in functions.items():
        tracer = Tracer(types, function)
        tracer.run(code)
        if tracer.fields or tracer.calls:
            uses[function] = Uses(tracer.fields, tracer.calls)
    return uses


def air_uses(folder):
    """{function: {structure: {offset}}}, from FieldUse's output (retarget/passes/)"""
    uses = {}
    for file in sorted(os.listdir(folder)):
        with open(os.path.join(folder, file)) as lines:
            for line in lines:
                if line.startswith('D '):
                    function = uses.setdefault(line[2:].strip(), collections.defaultdict(set))
                elif line.startswith('A '):
                    struct, offset, _ = line[2:].rsplit(' ', 2)
                    function[without_number(struct)].add(int(offset))
    return uses
