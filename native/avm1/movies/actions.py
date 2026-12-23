"""Writes ActionScript 1 bytecode. An expression is the bytes that leave its value on the stack, or a Python value."""

import struct

UNDEFINED = object()

_AND = b'\x10'
_NOT = b'\x12'
_POP = b'\x17'
_GET_VARIABLE = b'\x1c'
_SET_VARIABLE = b'\x1d'
_CALL_FUNCTION = b'\x3d'
_RETURN = b'\x3e'
_ADD = b'\x47'
_LESS = b'\x48'
_EQUALS = b'\x49'
_GET_MEMBER = b'\x4e'
_SET_MEMBER = b'\x4f'
_CALL_METHOD = b'\x52'
_PUSH = b'\x96'
_GET_URL = b'\x9a'
_DEFINE_FUNCTION = b'\x9b'
_IF = b'\x9d'


def _with_data(action, data):
    return action + struct.pack('<H', len(data)) + data


def _constant(value):
    if value is UNDEFINED:
        return b'\x03'
    if isinstance(value, bool):
        return b'\x05' + bytes([value])
    if isinstance(value, str):
        return b'\x00' + value.encode() + b'\0'
    return b'\x07' + struct.pack('<i', value)


def push(*values):
    """Values as they are, or as expressions"""
    return b''.join(v if isinstance(v, bytes) else _with_data(_PUSH, _constant(v)) for v in values)


# Expressions


def variable(name):
    return push(name) + _GET_VARIABLE


def member(of, *names):
    """of.name.name"""
    return push(of) + b''.join(push(name) + _GET_MEMBER for name in names)


def call(function, *arguments):
    return push(*reversed(arguments), len(arguments), function) + _CALL_FUNCTION


def call_method(of, method, *arguments):
    return push(*reversed(arguments), len(arguments), of, method) + _CALL_METHOD


def add(first, *others):
    return push(first) + b''.join(push(other) + _ADD for other in others)


def equals(a, b):
    return push(a, b) + _EQUALS


def less(a, b):
    return push(a, b) + _LESS


def negate(value):
    return push(value) + _NOT


def both(a, b):
    return push(a, b) + _AND


def function(parameters, *body):
    body = b''.join(body)
    header = b'\0' + struct.pack('<H', len(parameters)) + b''.join(p.encode() + b'\0' for p in parameters)
    return _with_data(_DEFINE_FUNCTION, header + struct.pack('<H', len(body))) + body


# Statements


def set_variable(name, value):
    return push(name, value) + _SET_VARIABLE


def set_member(of, name, value):
    return push(of, name, value) + _SET_MEMBER


def do(expression):
    """Evaluates it for what it does"""
    return expression + _POP


def give(value):
    return push(value) + _RETURN


def unless(condition, *statements):
    statements = b''.join(statements)
    return push(condition) + _with_data(_IF, struct.pack('<h', len(statements))) + statements


def get_url(url, target):
    return push(url, target) + _with_data(_GET_URL, b'\0')
