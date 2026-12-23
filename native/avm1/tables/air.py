"""What $W/facts says of AIR's code: structures, uses of their fields, functions. build/all.sh's air_facts makes it."""

import collections
import json
import os
import re
from functools import cached_property

from names import cxx_name, is_struct, split_at_commas, struct_name, without_number

# A getelementptr in a function: the field at `path` ('0.3.1') of a structure. `struct` is its name in that module
FieldUse = collections.namedtuple('FieldUse', 'path offset module function struct')
Field = collections.namedtuple('Field', 'offset size type')


def _lines(folder):
    """(module, line) of each file in the folder"""
    for file in sorted(os.listdir(folder)):
        with open(os.path.join(folder, file), encoding='latin-1') as lines:
            for line in lines:
                yield file.removesuffix('.txt'), line.rstrip('\n')


def read_layouts(file):
    """The structures of one module: {name: (size, [Field])}"""
    layouts = {}
    with open(file) as lines:
        for line in lines:
            if line.startswith('S '):
                name, size, *_ = line[2:].rsplit(' ', 4)
                fields = []
                layouts[name] = (int(size), fields)
            elif line.startswith('F '):
                _, _, offset, size, ir_type = line.rstrip('\n').split(' ', 4)
                fields.append(Field(int(offset), int(size), ir_type.strip()))
    return layouts


class Air:
    def __init__(self, facts):
        self.facts = facts

    def _lines(self, folder):
        return _lines(os.path.join(self.facts, folder))

    def layouts(self, architecture):
        """The structures of all modules, the first of each name: {name: (size, [Field])}"""
        folder = os.path.join(self.facts, 'layouts', architecture)
        layouts = {}
        for file in sorted(os.listdir(folder)):
            for name, layout in read_layouts(os.path.join(folder, file)).items():
                layouts.setdefault(without_number(name), layout)
        return layouts

    @cached_property
    def armv7(self):
        return self.layouts('armv7')

    @cached_property
    def layout_map(self):
        """map_layouts.py's result"""
        with open(os.path.join(self.facts, 'layouts/map.json')) as file:
            return json.load(file)

    @cached_property
    def _uses_and_allocations(self):
        uses = collections.defaultdict(list)
        allocations = {}
        function = None
        for module, line in self._lines('field-uses'):
            kind, _, rest = line.partition(' ')
            if kind == 'D':
                function = rest.strip()
            elif kind == 'G':
                struct, path, offset = rest.rsplit(' ', 2)
                uses[without_number(struct)].append(FieldUse(path, int(offset), module, function, struct))
            elif kind in ('L', 'X'):
                allocations.setdefault(without_number(rest.strip()), '%s:%s' % (module, function))
        return uses, allocations

    def uses_of(self, struct):
        return self._uses_and_allocations[0].get(struct, [])

    def allocation_of(self, struct):
        """'<module>:<function>' of a function with such a structure in its frame, or None"""
        return self._uses_and_allocations[1].get(struct)

    @cached_property
    def types(self):
        """The types of the fields as older LLVMs wrote them, with typed pointers: {module: {struct: [type]}}"""
        types = collections.defaultdict(dict)
        for module, line in self._lines('types'):
            name, is_type, body = line.partition(' = type ')
            if not is_type or not body.startswith(('{', '<{')):
                continue
            fields = split_at_commas(body.strip().removeprefix('<').removesuffix('>')[1:-1])
            types[module].setdefault(struct_name(name.strip()), fields)
        return types

    @cached_property
    def return_types(self):
        returns = {}
        for _, line in self._lines('types'):
            match = re.match(r'^(?:define|declare)\b(.*?) @"?([^"(]+)"?\(', line)
            if match:
                returns.setdefault(match[2], match[1].split()[-1] if match[1].split() else '')
        return returns

    @cached_property
    def structs(self):
        """The names of all structures"""
        return set(self.armv7) | {without_number(name) for types in self.types.values() for name in types}

    def struct_named(self, class_name):
        for prefix in ('class.', 'struct.'):
            if prefix + class_name in self.structs:
                return prefix + class_name
        return None

    @cached_property
    def functions(self):
        """The functions that AIR has the code of"""
        functions = set()
        with open(os.path.join(self.facts, 'symbols.tsv')) as lines:
            for line in lines:
                _, kind, symbol = line.rstrip('\n').split('\t')
                if kind == 'D':
                    functions.add(symbol)
        return functions

    @cached_property
    def vtables(self):
        """{symbol: module}"""
        vtables = {}
        for module, line in self._lines('vtables'):
            match = re.match(r'^@(_ZTV\S+) = ', line)
            if match:
                vtables.setdefault(match[1], module)
        return vtables


def type_at(types, struct, path):
    """The type of the field at the path (a list of indices) of a structure, among a module's types"""
    ir_type = '%' + struct
    for index in path:
        array = re.match(r'^\[\d+ x (.*)\]$', ir_type)
        if array:
            ir_type = array[1]
            continue
        fields = types.get(struct_name(ir_type), []) if is_struct(ir_type) else []
        if index >= len(fields):
            return None
        ir_type = fields[index]
    return ir_type


def scalar_in(types, ir_type):
    """A structure with one field, such as GCMember, is that field."""
    while True:
        array = re.match(r'^\[1 x (.*)\]$', ir_type)
        fields = types.get(struct_name(ir_type), []) if is_struct(ir_type) else []
        if array:
            ir_type = array[1]
        elif len(fields) == 1:
            ir_type = fields[0]
        else:
            return ir_type


def pointee_name(ir_type):
    """The C++ name of what a pointer points to"""
    pointee = ir_type[:-1].strip()
    if pointee.startswith('%') and not pointee.endswith('*'):
        return cxx_name(struct_name(pointee))
    names = {
        'i8': 'char',
        'i16': 'short',
        'i32': 'int',
        'i64': 'long long',
        'float': 'float',
        'double': 'double',
    }
    return 'void*' if pointee.endswith('*') else names.get(pointee, 'void')
