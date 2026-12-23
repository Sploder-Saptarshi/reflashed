"""Flash Player 35's code as text, and what can be told from it.

The Debugger is an unoptimized build: a function stores its arguments in the frame when it starts, loads them again for
every use, and calls even the shortest getters. Its symbols say what the arguments are, but not what a function returns.
"""

import collections
import functools
import re

from names import WRAPPER, demangle, demangle_all, parse_signature

Instruction = collections.namedtuple('Instruction', 'address op operands')

# What a function that returns something of its callee's returns
Result = collections.namedtuple('Result', 'callee')

JUMPS = ('b', 'ret', 'cbz', 'cbnz', 'tbz', 'tbnz')


def is_jump(op):
    return op in JUMPS or op.startswith('b.')


def callee_of(instruction):
    """The symbol that a bl calls, or None"""
    if instruction.op != 'bl' or not instruction.operands:
        return None
    return instruction.operands.split()[0].removeprefix('_')


@functools.lru_cache(100_000)
def split_operands(operands):
    return tuple(operand.strip() for operand in operands.split(','))


def argument_number(register):
    """0 to 7 for w0 to x7, else None"""
    match = re.fullmatch(r'[wx]([0-7])', register)
    return int(match[1]) if match else None


def read_disassembly(file):
    """{function: [Instruction]}, from the text that build/all.sh makes with llvm-objdump"""
    functions = {}
    code = None
    with open(file) as lines:
        for line in lines:
            if line.endswith(':\n') and not line[0].isdigit():
                code = functions[line[:-2].removeprefix('_')] = []
            elif code is not None and '\t' in line:
                address, op, operands = (line.rstrip('\n').split('\t') + [''])[:3]
                code.append(Instruction(int(address[:-1], 16), op.strip(), operands.split(' ;')[0].strip()))
    return functions


class FlashPlayer:
    def __init__(self, disassembly, air):
        self.functions = read_disassembly(disassembly)
        self.air = air
        demangle_all(self.functions)

    def code(self, function):
        return self.functions.get(function, [])

    def callees(self, function):
        return [callee for callee in map(callee_of, self.code(function)) if callee]

    # What an instruction is about

    def _code_from(self, function, address):
        code = self.code(function)
        for i, instruction in enumerate(code):
            if instruction.address == address:
                return code[i:]
        return []

    def reads_vtable(self, function, address):
        """Whether it is the first of `ldr xA, [xB]; ldr xC, [xA, #slot]`"""
        first, *following = self._code_from(function, address)[:4]
        load = re.match(r'^(x\d+), \[x\d+\]$', first.operands)
        return (
            first.op == 'ldr'
            and load is not None
            and any(
                op == 'ldr' and re.search(r'\[%s(, #0x[0-9a-f]+)?\]$' % load[1], operands)
                for _, op, operands in following
            )
        )

    def class_passed(self, function, address):
        """The type of the member whose address an `add xD, xB, #offset` makes: what the function it is passed to
        takes there. None if it is not passed on at once."""
        first, *following = self._code_from(function, address)[:11]
        if first.op != 'add':
            return None
        registers = {split_operands(first.operands)[0]}
        for instruction in following:
            target, *sources = split_operands(instruction.operands)
            if instruction.op == 'mov' and sources[0] in registers:
                registers.add(target)
                continue
            callee = callee_of(instruction)
            if callee:
                return self._class_of_parameter(callee, registers)
            registers.discard(target)
            if is_jump(instruction.op):
                return None
        return None

    def _class_of_parameter(self, function, registers):
        name = demangle(function)
        scope, arguments = parse_signature(name)
        if scope and '::operator' in name:
            scope = name.split('::operator')[0]  # what follows has a :: too: Foo::operator Space::Bar*()
        is_method = scope and self.stored_arguments(function) != len(arguments)
        for number in filter(lambda n: n is not None, map(argument_number, sorted(registers))):
            if is_method and number == 0:
                return scope
            index = number - 1 if is_method else number
            if index < len(arguments):
                argument = re.sub(r'\bconst\b', '', arguments[index]).strip()
                if argument.endswith(('&', '*')):
                    return argument[:-1].strip()
        return None

    def last_call_before(self, function, address):
        code = [instruction for instruction in self.code(function) if instruction.address <= address]
        return next(filter(None, map(callee_of, reversed(code[-9:]))), None)

    # Signatures

    def stored_arguments(self, function):
        """How many of the registers for integers and pointers it takes arguments from"""
        stored = set()
        for _, op, operands in self.code(function):
            if op in ('bl', 'blr') or is_jump(op):
                break
            if op.startswith('st') and '[' in operands:
                stored.update(map(argument_number, split_operands(operands.split('[')[0])))
            elif op == 'and':  # a bool, before it is stored
                stored.add(argument_number(split_operands(operands)[1]))
        return len(stored - {None})

    def returns_object(self, function):
        """Whether it returns an object by value: it stores x8, the address for it, before anything else uses x8."""
        for _, op, operands in self.code(function)[:12]:
            if op in ('bl', 'blr') or is_jump(op):
                return False
            if (
                op in ('str', 'stur')
                and operands.startswith('x8,')
                and ('[sp' in operands or '[x29' in operands)
            ):
                return True
            if split_operands(operands)[0] == 'x8':
                return False
        return False

    def type_of(self, function):
        """Its type for fp35lift, as arm64 and as armv7 code has it ('-' if that is the same), or None"""
        scope, arguments = parse_signature(demangle(function))
        if '...' in arguments:
            return None
        parameters = [parameter_type(argument) for argument in arguments]
        in_registers = sum(argument not in ('float', 'double') for argument in arguments)
        if scope and self.stored_arguments(function) != in_registers:  # else it is static
            parameters.insert(0, ('ptr', 'ptr'))
        if self.returns_object(function):
            parameters.insert(0, ('ptr sret', 'ptr sret'))
            result = 'void'
        else:
            result = self._result_type(function)
        arm64, armv7 = ('%s (%s)' % (result, ', '.join(pair[i] for pair in parameters)) for i in (0, 1))
        return arm64, armv7 if armv7 != arm64 else '-'

    def _result_type(self, function):
        """'void' too if it cannot be told"""
        results = self._results(function)
        known = results - {'unknown'}
        if not known or 'void' in known:
            return 'void'
        # a bool or char is all of w0, as nothing says how it is extended
        return known.pop() if len(known) == 1 else 'i32'

    def _results(self, function, depth=0):
        results = set()
        for result in self._own_results(function):
            if isinstance(result, Result):
                results |= self._results_of_callee(result.callee, depth)
            else:
                results.add(result)
        return results

    def _results_of_callee(self, function, depth):
        ir_type = self.air.return_types.get(function)
        if ir_type is not None:
            if ir_type in ('void', 'float', 'double'):
                return {ir_type}
            return {'ptr' if ir_type.endswith('*') else 'i32'}
        if function in self.functions and depth < 6:
            return self._results(function, depth + 1) or {'void'}
        return {'unknown'}

    def _own_results(self, function):
        """What it leaves in a register for results before each ret"""
        code = self.code(function)
        return {
            self._result_before(code[max(0, i - 10) : i]) for i, (_, op, _) in enumerate(code) if op == 'ret'
        }

    @staticmethod
    def _result_before(code):
        registers = {'x0': 'ptr', 'w0': 'i32', 's0': 'float', 'd0': 'double'}
        for instruction in reversed(code):
            _, op, operands = instruction
            target = split_operands(operands)[0]
            restores_frame = (
                op in ('add', 'mov') and target in ('x29', 'sp') or op == 'ldp' and 'x29' in operands
            )
            if op.startswith('st') or op in ('cmp', 'cmn', 'tst') or restores_frame:
                continue
            if target in registers:
                return registers[target]
            if op in ('bl', 'blr'):
                return Result(callee_of(instruction)) if op == 'bl' else 'unknown'
        return 'void'

    def returned_class(self, function, depth=0):
        """The class of the object that a function returns by value: what a conversion operator is named after, or
        whose constructor it calls, or what the function returns that it passes the address on to"""
        operator = re.search(r'::operator ([\w:<>]+)\(\)', demangle(function))
        if operator and not operator[1].endswith('*'):
            return operator[1]
        for callee in self.callees(function):
            constructor = re.match(r'^([\w:]+)::(\w+)\((\1 const&)?\)', demangle(callee))
            if constructor and constructor[1].split('::')[-1] == constructor[2]:
                return constructor[1]
        if depth < 3:
            for callee in self.callees(function):
                found = self.returned_class(callee, depth + 1) if self.returns_object(callee) else None
                if found:
                    return found
        return None

    def returned_reference(self, function):
        """The GCRef<T> that a function returns in x0"""
        callees = [demangle(callee) for callee in self.callees(function)]
        # the last that it constructs
        for callee in reversed(callees):
            match = re.match(r'^(MMgc::GCAPI::GCRef<.+>)::GCRef\(', callee) or re.match(
                r'^(MMgc::GCAPI::GCRef<.+>) MMgc::\w+::GetThisRef<', callee
            )
            if match:
                return match[1]
        # the only one whose methods it calls
        matches = [re.match(r'^(MMgc::GCAPI::GCRef<.+?>)::(operator|GCRef)', callee) for callee in callees]
        references = {match[1] for match in matches if match}
        if len(references) == 1:
            return references.pop()
        # a getter's name says it: GetSecurityContext
        getter = re.search(r'::(?:GetRepaired|GetCurrent|Get|New|Create)([A-Z]\w{6,})\(', demangle(function))
        return 'MMgc::GCAPI::GCRef<%s>' % getter[1] if getter and self.air.struct_named(getter[1]) else None


def parameter_type(argument):
    """A C++ type as (arm64 type, armv7 type)"""
    if argument.endswith(('*', '&')) or argument.startswith('MMgc::GCMember<'):
        return 'ptr', 'ptr'
    if argument == 'ScriptAtom':  # it has a copy constructor: passed by reference
        return 'ptr', 'ptr'
    if WRAPPER.match(argument):  # one pointer by value, as armv7 passes it
        return '[1 x i32]', '[1 x i32]'
    if argument in ('long', 'unsigned long'):
        return 'i64', 'i32'
    sizes = {
        'bool': 'i1',
        'char': 'i8',
        'signed char': 'i8',
        'unsigned char': 'i8',
        'short': 'i16',
        'unsigned short': 'i16',
        'wchar_t': 'i16',
        'char16_t': 'i16',
        'long long': 'i64',
        'unsigned long long': 'i64',
        'float': 'float',
        'double': 'double',
    }
    # else an int, an enumeration, or a class of one word by value, which fp35lift checks
    ir_type = sizes.get(argument, 'i32')
    return ir_type, ir_type
