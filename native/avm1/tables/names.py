"""C++ names and signatures, and the types of LLVM's IR."""

import functools
import re
import subprocess

# Templates of the garbage collector that hold one pointer, to a T
WRAPPER = re.compile(
    r'^(MMgc::GCAPI::GCRef|MMgc::GCMember|MMgc::GCMemberBase|MMgc::GCTraceableBase::GCMember'
    r'|MMgc::GCRoot::GCMember|MMgc::GCWeakRefMember)<(.+)>$'
)

_demangled = {}


def demangle_all(names):
    names = list(names)
    missing = [name for name in names if name not in _demangled]
    if missing:
        run = subprocess.run(
            ['c++filt'], input='\n'.join(missing), capture_output=True, text=True, check=True
        )
        _demangled.update(zip(missing, run.stdout.split('\n')))
    return [_demangled[name] for name in names]


def demangle(name):
    return demangle_all([name])[0]


def split_at_commas(text):
    """The parts between the commas that are in no brackets."""
    parts = ['']
    depth = 0
    for c in text:
        depth += (c in '{[<(') - (c in '}]>)')
        if c == ',' and depth == 0:
            parts.append('')
        else:
            parts[-1] += c
    parts = [part.strip() for part in parts]
    return parts if parts[-1] else parts[:-1]


def parse_signature(demangled):
    """'Space::Class::method(int, char*) const' -> ('Space::Class' or None, ['int', 'char*'])"""
    end = demangled.rfind(')')
    depth = 0
    for start in range(end, -1, -1):
        depth += (demangled[start] == ')') - (demangled[start] == '(')
        if depth == 0:
            break
    else:
        return None, []
    if end < 0:
        return None, []
    scope, _, _ = demangled[:start].rpartition('::')
    arguments = demangled[start + 1 : end]
    return scope or None, [] if arguments in ('', 'void') else split_at_commas(arguments)


def _components(qualified):
    return ''.join('%d%s' % (len(part), part) for part in qualified.split('::'))


def _mangled_type(qualified):
    return 'N%sE' % _components(qualified) if '::' in qualified else _components(qualified)


def mangled_scope(class_name):
    """How the mangled names of the class's methods start. It may be a template's instance with one class."""
    instance = re.match(r'^([^<]+)<(.+)>$', class_name)
    if instance:
        return '_ZN%sI%sE' % (_components(instance[1]), _mangled_type(instance[2]))
    return '_ZN' + _components(class_name)


def mangled_vtable(qualified):
    return '_ZTV' + _mangled_type(qualified)


@functools.cache
def without_number(name):
    """LLVM adds '.12' to a type's name if the module has another of that name."""
    return re.sub(r'(\.\d+)+$', '', name)


# Types of the IR: '%class.Foo.12*', '%"class.Bar::Baz"', 'i32', '[4 x i8]'


def is_struct(ir_type):
    return ir_type.startswith('%') and not ir_type.endswith('*')


def struct_name(ir_type):
    """'%"class.Foo.12"' -> 'class.Foo.12'"""
    return ir_type.lstrip('%').strip('"')


def cxx_name(struct):
    """'class.Foo.12' -> 'Foo'"""
    return re.sub(r'^(class|struct|union)\.', '', without_number(struct))


def is_wrapper(class_name):
    """Whether this is one of WRAPPER's templates. AIR's names of template instances lack the arguments."""
    return WRAPPER.match(class_name + '<x>') is not None
