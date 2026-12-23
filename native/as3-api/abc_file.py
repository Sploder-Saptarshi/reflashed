"""An ABC (AVM2 byte code) file as a Python object that can be read, changed and written back.

Indices never move: pools, methods and bodies only grow at their ends. Reading and then writing an unchanged file gives
the same bytes. class_bodies.py and flash_api.py use this on AIR's player classes.

  python3 -I abc_file.py <file.abc | module.ll global> [Class[.member] ...]

lists the classes, or the members of the given ones with their code.
"""

import re
import struct
import sys
from dataclasses import dataclass, field

METHOD_NEED_ARGUMENTS = 0x01
METHOD_NEED_REST = 0x04
METHOD_HAS_OPTIONAL = 0x08
METHOD_NATIVE = 0x20
METHOD_HAS_PARAM_NAMES = 0x80

CLASS_SEALED = 0x01
CLASS_FINAL = 0x02
CLASS_INTERFACE = 0x04
CLASS_PROTECTED_NAMESPACE = 0x08

TRAIT_FINAL = 0x10
TRAIT_OVERRIDE = 0x20
TRAIT_METADATA = 0x40

# Namespace kinds
PRIVATE = 0x05
NAMESPACE = 0x08
PACKAGE = 0x16
PACKAGE_INTERNAL = 0x17
PROTECTED = 0x18
EXPLICIT = 0x19
STATIC_PROTECTED = 0x1A

# Multiname kinds
QNAME = 0x07
MULTINAME = 0x09
MULTINAME_LATE = 0x1B
TYPENAME = 0x1D

TRAIT_KINDS = ['slot', 'method', 'getter', 'setter', 'class', 'function', 'const']
FUNCTION_TRAITS = ('method', 'getter', 'setter')
SLOT_TRAITS = ('slot', 'const')

# Opcode, name and operand kinds: m multiname, i int, u uint, d double, s string, n namespace, f method, c class,
# j jump, b byte, v number, L lookupswitch's table, D debug's operands
OPCODE_TABLE = """
01 bkpt               02 nop                03 throw              04 getsuper m         05 setsuper m
06 dxns s             07 dxnslate           08 kill v             09 label              0c ifnlt j
0d ifnle j            0e ifngt j            0f ifnge j            10 jump j             11 iftrue j
12 iffalse j          13 ifeq j             14 ifne j             15 iflt j             16 ifle j
17 ifgt j             18 ifge j             19 ifstricteq j       1a ifstrictne j       1b lookupswitch L
1c pushwith           1d popscope           1e nextname           1f hasnext            20 pushnull
21 pushundefined      23 nextvalue          24 pushbyte b         25 pushshort v        26 pushtrue
27 pushfalse          28 pushnan            29 pop                2a dup                2b swap
2c pushstring s       2d pushint i          2e pushuint u         2f pushdouble d       30 pushscope
31 pushnamespace n    32 hasnext2 vv        40 newfunction f      41 call v             42 construct v
43 callmethod vv      44 callstatic fv      45 callsuper mv       46 callproperty mv    47 returnvoid
48 returnvalue        49 constructsuper v   4a constructprop mv   4c callproplex mv     4e callsupervoid mv
4f callpropvoid mv    53 applytype v        55 newobject v        56 newarray v         57 newactivation
58 newclass c         59 getdescendants m   5a newcatch v         5d findpropstrict m   5e findproperty m
60 getlex m           61 setproperty m      62 getlocal v         63 setlocal v         64 getglobalscope
65 getscopeobject v   66 getproperty m      68 initproperty m     6a deleteproperty m   6c getslot v
6d setslot v          70 convert_s          71 esc_xelem          72 esc_xattr          73 convert_i
74 convert_u          75 convert_d          76 convert_b          77 convert_o          78 checkfilter
80 coerce m           82 coerce_a           85 coerce_s           86 astype m           87 astypelate
90 negate             91 increment          92 inclocal v         93 decrement          94 declocal v
95 typeof             96 not                97 bitnot             a0 add                a1 subtract
a2 multiply           a3 divide             a4 modulo             a5 lshift             a6 rshift
a7 urshift            a8 bitand             a9 bitor              aa bitxor             ab equals
ac strictequals       ad lessthan           ae lessequals         af greaterthan        b0 greaterequals
b1 instanceof         b2 istype m           b3 istypelate         b4 in                 c0 increment_i
c1 decrement_i        c2 inclocal_i v       c3 declocal_i v       c4 negate_i           c5 add_i
c6 subtract_i         c7 multiply_i         d0 getlocal0          d1 getlocal1          d2 getlocal2
d3 getlocal3          d4 setlocal0          d5 setlocal1          d6 setlocal2          d7 setlocal3
ef debug D            f0 debugline v        f1 debugfile s
"""
OPCODES = {}
for entry in re.split(r'\s{2,}|\n', OPCODE_TABLE.strip()):
    code, name, *kinds = entry.split()
    OPCODES[int(code, 16)] = (name, ''.join(kinds))
OPCODE_OF = {name: (code, operands) for code, (name, operands) in OPCODES.items()}


def u30(value):
    out = bytearray()
    while True:
        low = value & 0x7F
        value >>= 7
        out.append(low | (0x80 if value else 0))
        if not value:
            return bytes(out)


def s24(value):
    return struct.pack('<i', value)[:3]


def u30_list(values):
    return u30(len(values)) + b''.join(map(u30, values))


class Reader:
    def __init__(self, data):
        self.data = data
        self.pos = 0

    def at_end(self):
        return self.pos >= len(self.data)

    def u8(self):
        self.pos += 1
        return self.data[self.pos - 1]

    def u30(self):
        value = shift = 0
        while True:
            byte = self.u8()
            value |= (byte & 0x7F) << shift
            shift += 7
            if not byte & 0x80 or shift >= 35:
                return value

    def s24(self):
        return int.from_bytes(self.raw(3), 'little', signed=True)

    def raw(self, length):
        self.pos += length
        return bytes(self.data[self.pos - length : self.pos])

    def list(self, item):
        return [item() for _ in range(self.u30())]

    def u30_list(self):
        return self.list(self.u30)


@dataclass
class Trait:
    """A member of a class, script or activation. slot_id is the slot or dispatch id; ref the slot's type (a
    multiname), the method or the class."""

    name: int
    kind: str
    slot_id: int
    ref: int
    value: int = 0
    value_kind: int = 0
    flags: int = 0
    metadata: list = field(default_factory=list)

    def bytes(self):
        out = (
            u30(self.name)
            + bytes([TRAIT_KINDS.index(self.kind) | self.flags])
            + u30(self.slot_id)
            + u30(self.ref)
        )
        if self.kind in SLOT_TRAITS:
            out += u30(self.value) + (bytes([self.value_kind]) if self.value else b'')
        if self.flags & TRAIT_METADATA:
            out += u30_list(self.metadata)
        return out


@dataclass
class Method:
    returns: int = 0
    params: list = field(default_factory=list)
    name: int = 0
    flags: int = 0
    optional: list = field(default_factory=list)  # (value, kind) of each
    param_names: list = field(default_factory=list)

    def bytes(self):
        out = (
            u30(len(self.params))
            + b''.join(map(u30, [self.returns, *self.params, self.name]))
            + bytes([self.flags])
        )
        if self.flags & METHOD_HAS_OPTIONAL:
            out += u30(len(self.optional)) + b''.join(
                u30(value) + bytes([kind]) for value, kind in self.optional
            )
        if self.flags & METHOD_HAS_PARAM_NAMES:
            out += b''.join(map(u30, self.param_names))
        return out


@dataclass
class Body:
    method: int
    max_stack: int
    local_count: int
    init_scope: int
    max_scope: int
    code: bytes
    exceptions: list = field(default_factory=list)  # (from, to, target, type, variable) of each
    traits: list = field(default_factory=list)

    def bytes(self):
        header = [
            self.method,
            self.max_stack,
            self.local_count,
            self.init_scope,
            self.max_scope,
            len(self.code),
        ]
        exceptions = [number for exception in self.exceptions for number in exception]
        return (
            b''.join(map(u30, header))
            + self.code
            + u30(len(self.exceptions))
            + b''.join(map(u30, exceptions))
            + traits_bytes(self.traits)
        )


@dataclass
class Class:
    name: int
    base: int
    flags: int
    protected_namespace: int
    interfaces: list
    constructor: int
    traits: list
    static_init: int = 0
    static_traits: list = field(default_factory=list)

    def members(self, static=False):
        return self.static_traits if static else self.traits


def traits_bytes(traits):
    return u30(len(traits)) + b''.join(trait.bytes() for trait in traits)


def operands(reader, kinds):
    """Reads an instruction's operands: (kind, position, value) of each; a jump's value is its offset."""
    for kind in kinds:
        position = reader.pos
        if kind == 'j':
            yield kind, position, reader.s24()
        elif kind == 'b':
            yield kind, position, reader.u8()
        elif kind == 'L':
            yield 'l', position, reader.s24()
            for _ in range(reader.u30() + 1):
                position = reader.pos
                yield 'l', position, reader.s24()
        elif kind == 'D':
            reader.u8(), reader.u30(), reader.u8(), reader.u30()
        else:
            yield kind, position, reader.u30()


class Abc:
    def __init__(self, data):
        reader = Reader(data)

        def pool(item):
            return [None] + [item() for _ in range(max(reader.u30() - 1, 0))]

        def multiname():
            kind = reader.u8()
            if kind in (QNAME, 0x0D, MULTINAME, 0x0E):
                return kind, reader.u30(), reader.u30()
            if kind in (0x0F, 0x10, MULTINAME_LATE, 0x1C):
                return kind, reader.u30()
            if kind in (0x11, 0x12):
                return (kind,)
            if kind == TYPENAME:
                return kind, reader.u30(), tuple(reader.u30_list())
            raise SystemExit(f'abc_file: multiname kind {kind}')

        def method():
            count = reader.u30()
            result = Method(reader.u30(), [reader.u30() for _ in range(count)], reader.u30(), reader.u8())
            if result.flags & METHOD_HAS_OPTIONAL:
                result.optional = reader.list(lambda: (reader.u30(), reader.u8()))
            if result.flags & METHOD_HAS_PARAM_NAMES:
                result.param_names = [reader.u30() for _ in range(count)]
            return result

        def trait():
            name = reader.u30()
            kind = reader.u8()
            result = Trait(name, TRAIT_KINDS[kind & 15], reader.u30(), reader.u30(), flags=kind & 0xF0)
            if result.kind in SLOT_TRAITS:
                result.value = reader.u30()
                result.value_kind = reader.u8() if result.value else 0
            if result.flags & TRAIT_METADATA:
                result.metadata = reader.u30_list()
            return result

        def instance():
            name, base, flags = reader.u30(), reader.u30(), reader.u8()
            protected = reader.u30() if flags & CLASS_PROTECTED_NAMESPACE else 0
            return Class(name, base, flags, protected, reader.u30_list(), reader.u30(), reader.list(trait))

        def body():
            header = [reader.u30() for _ in range(5)]
            code = reader.raw(reader.u30())
            exceptions = reader.list(lambda: tuple(reader.u30() for _ in range(5)))
            return Body(*header, code, exceptions, reader.list(trait))

        self.version = reader.raw(4)
        self.ints = pool(reader.u30)
        self.uints = pool(reader.u30)
        self.doubles = pool(lambda: reader.raw(8))
        self.strings = pool(lambda: reader.raw(reader.u30()).decode('utf-8', 'surrogatepass'))
        self.namespaces = pool(lambda: (reader.u8(), reader.u30()))
        self.namespace_sets = pool(reader.u30_list)
        self.multinames = pool(multiname)
        self.methods = reader.list(method)
        start = reader.pos
        for _ in range(reader.u30()):
            reader.u30()
            reader.list(lambda: (reader.u30(), reader.u30()))
        self.metadata = bytes(data[start : reader.pos])
        self.classes = reader.list(instance)
        for cls in self.classes:
            cls.static_init = reader.u30()
            cls.static_traits = reader.list(trait)
        self.scripts = reader.list(lambda: (reader.u30(), reader.list(trait)))
        self.bodies = reader.list(body)
        self.length = reader.pos
        self.body_of = {body.method: body for body in self.bodies}

    def bytes(self):
        def pool(values, item):
            return u30(len(values) if len(values) > 1 else 0) + b''.join(item(value) for value in values[1:])

        def string(value):
            encoded = value.encode('utf-8', 'surrogatepass')
            return u30(len(encoded)) + encoded

        def multiname(value):
            if value[0] == TYPENAME:
                return bytes([value[0]]) + u30(value[1]) + u30_list(value[2])
            return bytes([value[0]]) + b''.join(map(u30, value[1:]))

        def instance(cls):
            protected = u30(cls.protected_namespace) if cls.flags & CLASS_PROTECTED_NAMESPACE else b''
            return (
                u30(cls.name)
                + u30(cls.base)
                + bytes([cls.flags])
                + protected
                + u30_list(cls.interfaces)
                + u30(cls.constructor)
                + traits_bytes(cls.traits)
            )

        parts = [
            self.version,
            pool(self.ints, u30),
            pool(self.uints, u30),
            pool(self.doubles, bytes),
            pool(self.strings, string),
            pool(self.namespaces, lambda namespace: bytes([namespace[0]]) + u30(namespace[1])),
            pool(self.namespace_sets, u30_list),
            pool(self.multinames, multiname),
            u30(len(self.methods)),
            *(method.bytes() for method in self.methods),
            self.metadata,
            u30(len(self.classes)),
            *(instance(cls) for cls in self.classes),
            *(u30(cls.static_init) + traits_bytes(cls.static_traits) for cls in self.classes),
            u30(len(self.scripts)),
            *(u30(method) + traits_bytes(traits) for method, traits in self.scripts),
            u30(len(self.bodies)),
            *(body.bytes() for body in self.bodies),
        ]
        return b''.join(parts)

    # ---- names

    def uri(self, namespace):
        """The namespace's URI, without the API version markers at its end (see flash_api.py)"""
        return re.sub('[\ue000-\uf8ff]+$', '', self.marked_uri(namespace))

    def marked_uri(self, namespace):
        string = self.namespaces[namespace][1]
        return self.strings[string] if string else ''

    def namespace_of(self, multiname):
        """The namespace of a name; the first one of a name with several"""
        value = self.multinames[multiname]
        return value[1] if value[0] in (QNAME, 0x0D) else self.namespace_sets[value[2]][0]

    def local(self, multiname):
        """The name without its namespace"""
        value = self.multinames[multiname]
        if multiname == 0:
            return '*'
        if value[0] in (QNAME, 0x0D):
            return self.strings[value[2]] if value[2] else '*'
        if value[0] in (MULTINAME, 0x0E, 0x0F, 0x10):
            return self.strings[value[1]] if value[1] else '*'
        if value[0] == TYPENAME:
            return self.local(value[1]) + '.<' + ','.join(map(self.local, value[2])) + '>'
        return '[]'

    def show(self, multiname):
        name = self.local(multiname)
        value = self.multinames[multiname]
        if multiname and value[0] in (QNAME, 0x0D):
            access = {
                PRIVATE: 'private ',
                PACKAGE_INTERNAL: 'internal ',
                PROTECTED: 'protected ',
                STATIC_PROTECTED: 'static_protected ',
            }.get(self.namespaces[value[1]][0], '')
            uri = self.uri(value[1])
            return access + (uri + '::' if uri else '') + name
        if multiname and value[0] == MULTINAME:
            return '{%s}' % name
        return name

    def signature(self, method):
        info = self.methods[method]
        optional = f' opt {len(info.optional)}' if info.optional else ''
        return '(' + ', '.join(map(self.show, info.params)) + optional + '):' + self.show(info.returns)

    def package(self, cls):
        return self.uri(self.namespace_of(cls.name))

    def full_name(self, cls):
        package = self.package(cls)
        return (package + '.' if package else '') + self.local(cls.name)

    def cls(self, full_name):
        found = [cls for cls in self.classes if self.full_name(cls) == full_name]
        assert len(found) == 1, (full_name, len(found))
        return found[0]

    def trait(self, cls, name, kind, static=False):
        found = [
            trait for trait in cls.members(static) if trait.kind == kind and self.local(trait.name) == name
        ]
        assert len(found) == 1, (self.full_name(cls), name, kind, len(found))
        return found[0]

    def method(self, cls, name, kind='method', static=False):
        """The method index of a member"""
        return self.trait(cls, name, kind, static).ref

    def add(self, pool, value):
        if value in pool:
            return pool.index(value)
        pool.append(value)
        return len(pool) - 1

    def string(self, value):
        return self.add(self.strings, value)

    def qname(self, namespace, name):
        return self.add(self.multinames, (QNAME, namespace, self.string(name)))

    def private_name(self, cls, name):
        """A new private name of the class, which no code of Adobe's uses"""
        return self.qname(
            self.add(self.namespaces, (PRIVATE, self.string('air$' + self.local(cls.name)))), name
        )

    # ---- code

    def instructions(self, method):
        """(offset, name, operands as text) of each instruction"""
        code = self.body_of[method].code
        reader = Reader(code)
        result = []
        while not reader.at_end():
            start = reader.pos
            opcode = reader.u8()
            name, kinds = OPCODES.get(opcode, (f'op{opcode:02x}', ''))
            values = list(operands(reader, kinds))
            result.append(
                (
                    start,
                    name,
                    ', '.join(self.operand_text(kind, value, start, reader.pos) for kind, _, value in values),
                )
            )
        return result

    def operand_text(self, kind, value, start, end):
        if kind == 'j':
            return f'-> {end + value}'
        if kind == 'l':  # lookupswitch counts from its own start
            return str(start + value)
        if kind == 'b':
            return str(value - 256 if value > 127 else value)
        if kind == 'm':
            return self.show(value)
        if kind == 's':
            return repr(self.strings[value])
        if kind == 'd':
            return str(struct.unpack('<d', self.doubles[value])[0])
        if kind == 'i':
            return str(self.ints[value])
        return str(value)

    def names_used(self, method):
        """The multinames a method's code uses, by local name"""
        reader = Reader(self.body_of[method].code)
        names = {}
        while not reader.at_end():
            for kind, _, value in operands(reader, OPCODES[reader.u8()][1]):
                if kind == 'm':
                    names[self.local(value)] = value
        return names

    def assemble(self, source, names):
        """Byte code from text such as "getlocal0; getproperty @x; iffalse L1; pushstring 'a'; L1: returnvoid".
        @x stands for the multiname names['x']."""
        out = bytearray()
        labels = {}
        jumps = []
        for line in filter(None, map(str.strip, re.split(r'[;\n]', source))):
            while label := re.match(r'(\w+):\s*(.*)$', line):
                labels[label[1]] = len(out)
                line = label[2]
            if not line:
                continue
            name, _, rest = line.partition(' ')
            opcode, kinds = OPCODE_OF[name]
            values = re.findall(r"'[^']*'|\S+", rest)
            assert len(values) == len(kinds), line
            out.append(opcode)
            for kind, value in zip(kinds, values):
                if kind == 'm':
                    out += u30(names[value[1:]])
                elif kind == 's':
                    out += u30(self.string(value[1:-1]))
                elif kind == 'j':
                    jumps.append((len(out), value))
                    out += bytes(3)
                elif kind == 'b':
                    out.append(int(value) & 255)
                else:
                    out += u30(int(value))
        for position, label in jumps:
            out[position : position + 3] = s24(labels[label] - position - 3)
        return bytes(out)

    def set_body(self, method, source, names, stack=4, local=None):
        """Gives the method this code; a native one stops being native. local: how many locals, if not only the
        arguments."""
        code = self.assemble(source, names)
        info = self.methods[method]
        info.flags &= ~METHOD_NATIVE
        local_count = 1 + len(info.params) if local is None else local
        if info.flags & (METHOD_NEED_ARGUMENTS | METHOD_NEED_REST):
            local_count += 1
        body = self.body_of.get(method)
        if not body:
            # The scope depth of the class's constructor: instance and static methods differ by less than the slack
            like = self.body_of[self.class_of(method).constructor]
            body = Body(method, stack, local_count, like.init_scope, like.max_scope + 1, code)
            self.bodies.append(body)
            self.body_of[method] = body
            return
        body.max_stack = max(stack, body.max_stack)
        body.local_count = max(local_count, body.local_count)
        body.max_scope = max(body.max_scope, body.init_scope + 2)
        body.code = code
        body.exceptions = []
        body.traits = []

    def class_of(self, method):
        for cls in self.classes:
            members = cls.traits + cls.static_traits
            if method == cls.constructor or any(
                t.kind in FUNCTION_TRAITS and t.ref == method for t in members
            ):
                return cls
        raise KeyError(method)

    def splice(self, method, start, end, source, names):
        """Replaces the code between two offsets; jumps over it follow."""
        body = self.body_of[method]
        old = body.code
        new = self.assemble(source, names)
        growth = len(new) - (end - start)

        def moved(position):
            assert not start < position < end, 'splice: a jump into the replaced code'
            return position + growth if position >= end else position

        code = bytearray(old[:start] + new + old[end:])
        reader = Reader(old)
        while not reader.at_end():
            instruction = reader.pos
            values = list(operands(reader, OPCODES.get(reader.u8(), ('', ''))[1]))
            if start <= instruction < end:
                continue
            for kind, position, value in values:
                if kind in 'jl':
                    base = reader.pos if kind == 'j' else instruction
                    at = position if position < start else position + growth
                    code[at : at + 3] = s24(moved(base + value) - moved(base))
        body.code = bytes(code)
        body.exceptions = [(*map(moved, exception[:3]), *exception[3:]) for exception in body.exceptions]
        body.max_stack += 1


def global_bytes(path, name):
    """The bytes of a global in LLVM IR, such as avmglue_abc_data in PlayerAvmCore.ll"""
    with open(path, encoding='latin-1') as module:
        line = next((line for line in module if line.startswith(f'@{name} ')), None)
    if line is None:
        raise SystemExit(f'{path}: no global {name}')
    text = line.split(' c"', 1)[1].rsplit('"', 1)[0]
    escaped = re.sub(r'\\\\|\\([0-9A-F]{2})', lambda m: chr(int(m[1], 16)) if m[1] else '\\', text)
    return escaped.encode('latin-1')


def abc_global(library):
    """The global that holds the ABC of one of the player's libraries, "builtin" or "avmglue\""""
    return f'_ZN7avmplus8NativeID16{library}_abc_dataE'


def print_class(abc, cls, member):
    print('class', abc.show(cls.name), 'extends', abc.show(cls.base))
    methods = [('constructor', cls.constructor)]
    for static in (False, True):
        for trait in cls.members(static):
            kind = ('static ' if static else '') + trait.kind
            if trait.kind in FUNCTION_TRAITS:
                methods.append((f'{kind} {abc.show(trait.name)}', trait.ref))
            elif not member:
                print(f'  {kind} {abc.show(trait.name)}')
    for name, method in methods:
        if member not in name:
            continue
        body = abc.body_of.get(method)
        print(f'  {name} #{method} {abc.signature(method)}' + ('' if body else ' native'))
        if body:
            print(
                f'    stack {body.max_stack} local {body.local_count} scope {body.init_scope}..{body.max_scope}'
            )
            for offset, opcode, text in abc.instructions(method):
                print(f'      {offset:4} {opcode} {text}')


def main():
    path, *wanted = sys.argv[1:]
    if path.endswith('.ll'):
        data = global_bytes(path, wanted.pop(0))
    else:
        with open(path, 'rb') as file:
            data = file.read()
    abc = Abc(data)
    assert abc.bytes() == data[: abc.length], 'not the same bytes when written back'
    if not wanted:
        for cls in abc.classes:
            print(abc.full_name(cls), 'extends', abc.show(cls.base))
    for name in wanted:
        class_name, _, member = name.partition('.')
        for cls in abc.classes:
            if abc.local(cls.name) == class_name:
                print_class(abc, cls, member)


if __name__ == '__main__':
    main()
