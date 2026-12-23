"""Makes AIR's player classes show a web movie the API that Flash Player 35 shows it.

AIR's VM runs in Flash Player's API series here (reflashed/retarget/ir-patches.txt, PlayerAvmCore), so a name whose
namespace carries an AIR-only version marker is hidden from movies. flash_api.tsv lists the names to mark:
 - names Flash Player lacks (flash.desktop.NativeApplication, MouseEvent.clickCount, Socket.remoteAddress, ...) get the
   marker of AIR 1.0, so a movie neither sees them nor clashes with them (a subclass can define its own clickCount
   instead of failing with VerifyError #1053);
 - names Flash Player versions differently (System.disposeXML: Flash Player 10.1) get Flash Player's marker.
AIR's own code runs at VM_INTERNAL and still sees everything.

A marker is a private-use character at the end of a namespace's URI: U+E000 + 660 + ApiVersion (avmplus's
api-versions.h); 661 is AIR_1_0. diff_api.py --plan writes flash_api.tsv.
"""

import os

from abc_file import MULTINAME, PACKAGE, Body, Method, Trait

TABLE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'flash_api.tsv')
BUILT_IN_ITEMS = ['save', 'zoom', 'quality', 'play', 'loop', 'rewind', 'forwardAndBack', 'print']


def read_table():
    """{(package, class): marker} and {(package, class, 'instance' or 'static', name, kind): marker}"""
    classes = {}
    members = {}
    with open(TABLE) as table:
        for line in table:
            if line.startswith('#') or not line.strip():
                continue
            *name, marker = line.split()
            (classes if len(name) == 2 else members)[tuple(name)] = int(marker)
    return classes, members


def public_name(abc, multiname):
    """(package, name) of a public name, else None. A name with several namespaces counts by its first."""
    value = abc.multinames[multiname]
    if value[0] not in (0x07, 0x0D, MULTINAME, 0x0E) or (
        value[0] == MULTINAME and not abc.namespace_sets[value[2]]
    ):
        return None
    namespace = abc.namespace_of(multiname)
    if abc.namespaces[namespace][0] != PACKAGE:
        return None
    return abc.uri(namespace), abc.local(multiname)


def with_marker(abc, multiname, marker):
    """The same name in the namespace that carries the marker"""
    namespace = abc.namespace_of(multiname)
    uri = abc.string(abc.uri(namespace) + chr(0xE000 + marker))
    marked = abc.add(abc.namespaces, (abc.namespaces[namespace][0], uri))
    return abc.qname(marked, abc.local(multiname))


def mark_names(abc):
    classes, members = read_table()
    class_of = {public_name(abc, cls.name): cls for cls in abc.classes}

    found = set()
    for _, traits in abc.scripts:  # what a movie looks up
        for trait in traits:
            name = public_name(abc, trait.name)
            if name in classes:
                trait.name = with_marker(abc, trait.name, classes[name])
                found.add(name)
    for cls in abc.classes:
        name = public_name(abc, cls.name)
        if name in classes:
            cls.name = with_marker(abc, cls.name, classes[name])
    assert found == set(classes), f'flash_api: classes not found: {sorted(set(classes) - found)}'

    for (package, class_name, side, member, kind), marker in members.items():
        cls = class_of[package, class_name]
        traits = [
            trait
            for trait in cls.members(side == 'static')
            if trait.kind == kind and public_name(abc, trait.name) == ('', member)
        ]
        assert traits, f'flash_api: {package}.{class_name}.{member} not found'
        for trait in traits:
            trait.name = with_marker(abc, trait.name, marker)


def add_built_in_items_clone(abc):
    """ContextMenuBuiltInItems.clone(), which AIR lacks: a new object with this one's eight flags"""
    cls = abc.cls('flash.ui.ContextMenuBuiltInItems')
    names = {abc.local(trait.name): trait.name for trait in cls.traits if trait.kind == 'getter'}
    assert all(abc.local(trait.name) != 'clone' for trait in cls.traits), 'flash_api: clone exists'
    source = 'getlocal0; pushscope; findpropstrict @Items; constructprop @Items 0; setlocal1; '
    for item in BUILT_IN_ITEMS:
        source += f'getlocal1; getlocal0; getproperty @{item}; setproperty @{item}; '
    source += 'getlocal1; returnvalue'

    method = len(abc.methods)
    abc.methods.append(Method(returns=cls.name))
    constructor = abc.body_of[cls.constructor]
    code = abc.assemble(source, {**names, 'Items': cls.name})
    body = Body(method, 3, 2, constructor.init_scope, constructor.max_scope, code)
    abc.bodies.append(body)
    abc.body_of[method] = body
    cls.traits.append(Trait(abc.qname(abc.namespace_of(names['save']), 'clone'), 'method', 0, method))


def patch(abc):
    mark_names(abc)
    add_built_in_items_clone(abc)
