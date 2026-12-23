"""A class of an ABC file whose methods get new bodies, and the names and code that such bodies need.

Bodies are written in byte code assembly (Abc.assemble). They only name multinames that the old bodies or the classes'
own members use, plus new private slots; no method is added.
"""

from abc_file import MULTINAME, MULTINAME_LATE, QNAME, Trait

ENTER = 'getlocal0; pushscope; '
AS3_NAMESPACES = ('', 'http://adobe.com/AS3/2006/builtin')


class ClassPatch:
    """A class whose members get new bodies"""

    def __init__(self, abc, name):
        self.abc = abc
        self.cls = abc.cls(name)
        self.name = self.cls.name

    def names(self):
        """The multinames of the instance members, by local name"""
        return {self.abc.local(trait.name): trait.name for trait in self.cls.traits}

    def name_of(self, member, kind='method', static=False):
        return self.abc.trait(self.cls, member, kind, static).name

    def index(self, member, kind='method', static=False):
        return self.abc.method(self.cls, member, kind, static)

    def names_used(self, member, kind='method', static=False):
        return self.abc.names_used(self.index(member, kind, static))

    def constructor(self, source, names):
        self.abc.set_body(self.cls.constructor, ENTER + source, names)

    def method(self, member, source, names=None, static=False, **sizes):
        self.abc.set_body(self.index(member, 'method', static), ENTER + source, names or {}, **sizes)

    def getter(self, member, source, names=None, static=False, **sizes):
        self.abc.set_body(self.index(member, 'getter', static), ENTER + source, names or {}, **sizes)

    def setter(self, member, source, names=None, static=False, **sizes):
        self.abc.set_body(self.index(member, 'setter', static), ENTER + source, names or {}, **sizes)

    def slot(self, name, type_name, static=False):
        """A new private variable"""
        multiname = self.abc.private_name(self.cls, name)
        self.cls.members(static).append(Trait(multiname, 'slot', 0, type_name))
        return multiname

    def keep_value(self, member):
        """Makes a stub property keep what it is given"""
        value_type = self.abc.methods[self.index(member, 'getter')].returns
        slot = {'slot': self.slot('_' + member, value_type)}
        self.getter(member, 'getlocal0; getproperty @slot; returnvalue', slot)
        self.setter(member, 'getlocal0; getlocal1; setproperty @slot; returnvoid', slot)
        return slot['slot']


def qname(abc, name):
    """The first qualified name in the file's pool with this local name"""
    return next(
        i for i, value in enumerate(abc.multinames) if value and value[0] == QNAME and abc.local(i) == name
    )


def as3_name(abc, name):
    """A public or AS3 name, such as length or push"""

    def matches(index, value):
        if not value or abc.local(index) != name:
            return False
        return value[0] == MULTINAME or (value[0] == QNAME and abc.uri(value[1]) in AS3_NAMESPACES)

    return next(
        i
        for i, value in enumerate(abc.multinames)
        if value and value[0] in (QNAME, MULTINAME) and matches(i, value)
    )


def index_name(abc):
    """The name of an access by index, a[i]"""
    return next(i for i, value in enumerate(abc.multinames) if value and value[0] == MULTINAME_LATE)


def throw_error(error_class, code, *arguments):
    """Error.throwError(error_class, code, arguments...)"""
    source = f'findpropstrict @Error; getproperty @Error; findpropstrict @{error_class}; getproperty @{error_class}; '
    source += f'pushshort {code}; ' + ''.join(f"pushstring '{argument}'; " for argument in arguments)
    return source + f'callproperty @throwError {2 + len(arguments)}; pop; '
