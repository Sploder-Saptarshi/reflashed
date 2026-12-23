"""Compares the built-in ActionScript 3 API, the classes, functions and constants a player defines, of AIR and of Flash
Player 35, and prints what web content would see differently.

  python3 -I diff_api.py <AvmCore's .ll with builtin> <PlayerAvmCore.ll> <fp35 binary> [--swf N | --api N]
  python3 -I diff_api.py --plan <AvmCore's .ll with builtin> <PlayerAvmCore.ll> <fp35 binary>     flash_api.tsv's lines

avmplus marks a name with the API versions that see it by private-use characters at the end of its namespace's URI
(flash_api.py); --swf picks the SWF version of the web movie. Without either, all names count.
"""

import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from abc_file import (
    CLASS_FINAL,
    CLASS_INTERFACE,
    CLASS_SEALED,
    EXPLICIT,
    FUNCTION_TRAITS,
    METHOD_HAS_OPTIONAL,
    METHOD_NEED_REST,
    NAMESPACE,
    PACKAGE,
    PACKAGE_INTERNAL,
    PRIVATE,
    PROTECTED,
    SLOT_TRAITS,
    STATIC_PROTECTED,
    TRAIT_FINAL,
    TRAIT_OVERRIDE,
    TYPENAME,
    Abc,
    abc_global,
    global_bytes,
)
from macho import MachO

FIRST_MARKER = 660  # ApiVersion 0, VM_ALLVERSIONS
AIR_1_0 = 661
NEWEST_MARKER = 735  # the newest version AIR 32's VM knows
LIBRARIES = ('builtin', 'avmglue')
ACCESS = {
    NAMESPACE: 'ns',
    PACKAGE: 'pub',
    PACKAGE_INTERNAL: 'pkgint',
    PROTECTED: 'prot',
    EXPLICIT: 'expl',
    STATIC_PROTECTED: 'sprot',
    PRIVATE: 'priv',
}
# ContextMenu, which patch_avmglue.py rewires, and its bases: renaming their members would break its overrides
CONTEXT_MENU_FAMILY = {
    ('flash.ui', 'ContextMenu'),
    ('flash.ui', 'ContextMenuItem'),
    ('flash.ui', 'ContextMenuBuiltInItems'),
    ('flash.display', 'NativeMenu'),
    ('flash.display', 'NativeMenuItem'),
}


def in_flash_player_series(version):
    """avmplus's kApiVersionSeriesMembership: 0 is in both series. AIR-only versions become VM_INTERNAL in Flash
    Player's: never seen."""
    return version in (0, 2, 5, 7, 10) or (version >= 12 and version % 2 == 0)


class Name:
    """A member's or class's name with its namespace"""

    def __init__(self, abc, multiname):
        namespace = abc.namespace_of(multiname)
        self.name = abc.local(multiname)
        self.uri = abc.uri(namespace)
        self.access = ACCESS.get(abc.namespaces[namespace][0])
        markers = abc.marked_uri(namespace)[len(self.uri) :]
        self.markers = sorted(ord(marker) - 0xE000 for marker in markers)

    def seen_by(self, api):
        """Whether a web movie at this API version of Flash Player's series sees the name"""
        versions = [marker - FIRST_MARKER for marker in self.markers]
        return (
            api is None
            or not versions
            or any(in_flash_player_series(version) and version <= api for version in versions)
        )

    def seen_by_flash(self):
        return self.seen_by(NEWEST_MARKER)

    def full(self):
        return (self.uri + '.' if self.uri else '') + self.name


def type_name(abc, multiname):
    if not multiname:
        return '*'
    value = abc.multinames[multiname]
    if value[0] == TYPENAME:
        return type_name(abc, value[1]) + '.<' + ','.join(type_name(abc, x) for x in value[2]) + '>'
    uri = abc.uri(abc.namespace_of(multiname)) if value[0] in (0x07, 0x0D) else ''
    return (uri + '::' if uri else '') + abc.local(multiname)


def constant(abc, kind, index):
    if kind == 0x03:
        return abc.ints[index] - (1 << 32) if abc.ints[index] & 0x80000000 else abc.ints[index]
    if kind == 0x04:
        return abc.uints[index]
    if kind == 0x06:
        return struct.unpack('<d', abc.doubles[index])[0]
    if kind == 0x01:
        return repr(abc.strings[index])
    return {0x00: 'undefined', 0x0A: 'false', 0x0B: 'true', 0x0C: 'undefined'}.get(
        kind, 'ns' if kind in ACCESS else kind
    )


def signature(abc, method):
    info = abc.methods[method]
    params = [type_name(abc, param) for param in info.params]
    if info.flags & METHOD_HAS_OPTIONAL:
        first = len(params) - len(info.optional)
        for i, (value, kind) in enumerate(info.optional):
            params[first + i] += f'={constant(abc, kind, value)}'
    if info.flags & METHOD_NEED_REST:
        params.append('...rest')
    return f'({",".join(params)}):{type_name(abc, info.returns)}'


def trait_signature(abc, trait):
    if trait.kind in SLOT_TRAITS:
        value = f'={constant(abc, trait.value_kind, trait.value)}' if trait.value else ''
        return type_name(abc, trait.ref) + value
    return signature(abc, trait.ref) if trait.kind in (*FUNCTION_TRAITS, 'function') else ''


def describe_member(abc, trait):
    kind = '' if trait.kind in ('getter', 'setter') else trait.kind
    flags = ('final ' if trait.flags & TRAIT_FINAL else '') + (
        'override ' if trait.flags & TRAIT_OVERRIDE else ''
    )
    return f'{flags}{kind} {trait_signature(abc, trait)}'


def describe_class(abc, cls, api):
    members = {}
    for static in (False, True):
        for trait in cls.members(static):
            name = Name(abc, trait.name)
            if not name.seen_by(api) or name.access == 'priv':
                continue
            access = {'pub': '', 'ns': f'ns({name.uri}) '}.get(name.access, f'{name.access} ')
            accessor = f' {trait.kind}' if trait.kind in ('getter', 'setter') else ''
            members[('static ' if static else '') + access + name.name + accessor] = describe_member(
                abc, trait
            )
    return {
        'kind': 'interface' if cls.flags & CLASS_INTERFACE else 'class',
        'super': type_name(abc, cls.base),
        'interfaces': sorted(type_name(abc, interface) for interface in cls.interfaces),
        'final': bool(cls.flags & CLASS_FINAL),
        'sealed': bool(cls.flags & CLASS_SEALED),
        'constructor': signature(abc, cls.constructor),
        'members': members,
    }


def top_level(abc):
    for _, traits in abc.scripts:
        for trait in traits:
            yield Name(abc, trait.name), trait


def describe_api(abc, api):
    """{name: description} of everything a web movie at this API version sees"""
    found = {}
    for name, trait in top_level(abc):
        if name.seen_by(api) and name.access in ('pub', 'ns'):
            if trait.kind == 'class':
                found[name.full()] = describe_class(abc, abc.classes[trait.ref], api)
            else:
                found[name.full()] = {'kind': trait.kind, 'signature': trait_signature(abc, trait)}
    return found


# ---- flash_api.tsv


def public_markers(abc):
    """{(package, class): markers}, {(package, class): {(side, member, kind): (markers, overrides)}}"""
    names = {}
    members = {}
    for name, trait in top_level(abc):
        if name.access != 'pub':
            continue
        names[name.uri, name.name] = name
        if trait.kind == 'class':
            cls = abc.classes[trait.ref]
            of_class = members[name.uri, name.name] = {}
            for side in ('instance', 'static'):
                for member in cls.members(side == 'static'):
                    member_name = Name(abc, member.name)
                    if member_name.access == 'pub' and not member_name.uri:
                        overrides = bool(member.flags & TRAIT_OVERRIDE)
                        of_class[side, member_name.name, member.kind] = (member_name, overrides)
    return names, members


def marker_to_give(air, flash):
    """The marker a name of AIR's should have so that a web movie sees what Flash Player 35 shows it, or None"""
    if flash is None:
        return AIR_1_0 if air.seen_by_flash() else None
    unmarked = [FIRST_MARKER]
    ours, theirs = air.markers or unmarked, flash.markers or unmarked
    if theirs[0] > NEWEST_MARKER or ours == theirs or not (air.seen_by_flash() or flash.seen_by_flash()):
        return None
    return theirs[0]


def print_plan(air, fp35):
    flash_names, flash_members = {}, {}
    for library in LIBRARIES:
        names, members = public_markers(fp35[library])
        flash_names.update(names)
        flash_members.update(members)
    names, members = public_markers(air['avmglue'])
    lines = []
    for key, name in names.items():
        marker = None if key in CONTEXT_MENU_FAMILY else marker_to_give(name, flash_names.get(key))
        if marker:
            lines.append((*key, marker))
    for key, of_class in members.items():
        if key in CONTEXT_MENU_FAMILY or key not in flash_members:
            continue
        for member, (name, overrides) in of_class.items():
            flash, _ = flash_members[key].get(member, (None, None))
            if overrides and not flash:  # hidden only with its base
                continue
            marker = marker_to_give(name, flash)
            if marker:
                lines.append((*key, *member, marker))
    for line in sorted(lines, key=lambda line: (len(line), line)):
        print(*line, sep='\t')


# ---- the comparison


def print_differences(air, fp35):
    for title, sign, ours, theirs in (('AIR', '+', air, fp35), ('Flash Player 35', '-', fp35, air)):
        only = sorted(set(ours) - set(theirs))
        print(f'== {len(only)} names only in {title}')
        for name in only:
            print(' ', sign, name, ours[name]['kind'])
    print('== differences in shared names')
    for name in sorted(set(air) & set(fp35)):
        a, b = air[name], fp35[name]
        if a == b:
            continue
        print(' ', name)
        for key in sorted((set(a) | set(b)) - {'members'}):
            if a.get(key) != b.get(key):
                print(f'     {key}: AIR {a.get(key)} | FP {b.get(key)}')
        a, b = a.get('members', {}), b.get('members', {})
        for key in sorted(set(a) | set(b)):
            if a.get(key) != b.get(key):
                print(f'     {key:40} AIR {a.get(key)} | FP {b.get(key)}')


def api_of_swf(version):
    return {10: 7, 11: 10}.get(version, 0 if version <= 9 else 2 * version - 12)


def main():
    parser = argparse.ArgumentParser(usage=__doc__)
    parser.add_argument('builtin')
    parser.add_argument('avmglue')
    parser.add_argument('fp35')
    parser.add_argument('--plan', action='store_true')
    parser.add_argument('--api', type=int)
    parser.add_argument('--swf', type=int)
    options = parser.parse_args()
    api = options.api if options.swf is None else api_of_swf(options.swf)

    binary = MachO(options.fp35)
    fp35 = {library: Abc(binary.abc(library)) for library in LIBRARIES}
    air = {
        library: Abc(global_bytes(getattr(options, library), abc_global(library))) for library in LIBRARIES
    }
    if options.plan:
        print_plan(air, fp35)
        return

    def whole_api(libraries):
        return {
            name: text
            for library in LIBRARIES
            for name, text in describe_api(libraries[library], api).items()
        }

    print_differences(whole_api(air), whole_api(fp35))


if __name__ == '__main__':
    main()
