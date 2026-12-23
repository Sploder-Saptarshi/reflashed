"""The ActionScript that differs between AIR's player classes (after patch_avmglue.py) and Flash Player 35's.

  python3 -I diff_bodies.py <ours> <fp35 binary> <avmglue|builtin> [Class[.member] ...]

ours: an .abc file, patch_avmglue.py's avmglue_abc.c, or a module's .ll. Compares the code of every method both have,
by class and member name. Without names it lists the members that differ, with them it prints both listings.
diff_api.py compares only the names and signatures. Kinds of difference: code, native (AIR has code where Flash Player
has C++), as3 (the other way round). For example:

  python3 -I native/as3-api/diff_bodies.py $W/player/lc/avmglue_abc.c <fp35> avmglue flash.events.FocusEvent.toString
"""

import difflib
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from abc_file import FUNCTION_TRAITS, Abc, abc_global, global_bytes
from macho import MachO

NOT_CODE = ('debug', 'debugline', 'debugfile', 'nop')


def methods(abc):
    """{(class, member, kind): method}"""
    found = {}
    for cls in abc.classes:
        name = abc.full_name(cls)
        found[name, 'constructor', ''] = cls.constructor
        found[name, 'static init', ''] = cls.static_init
        for static, prefix in ((False, ''), (True, 'static ')):
            for trait in cls.members(static):
                if trait.kind in FUNCTION_TRAITS:
                    found[name, abc.local(trait.name), prefix + trait.kind] = trait.ref
    for _, traits in abc.scripts:
        for trait in traits:
            if trait.kind == 'method':
                found['(script)', abc.local(trait.name), 'function'] = trait.ref
    return found


def listing(abc, method):
    """The method's signature and code, without offsets, debug information and namespaces"""
    if method not in abc.body_of:
        return [abc.signature(method), 'native']
    code = [line for line in abc.instructions(method) if line[1] not in NOT_CODE]

    def target(match):
        offset = int(match[1])
        return '-> @%d' % next((i for i, line in enumerate(code) if line[0] >= offset), len(code))

    lines = [re.sub(r'-> (\d+)', target, f'{name} {text}') for _, name, text in code]
    access = r'(private |internal |protected |static_protected |[\w./:-]*::)'
    return [abc.signature(method)] + [re.sub(access, '', line) for line in lines]


def without_targets(lines):
    """Jump targets move when a line is added: not a difference of their own"""
    return [re.sub(r'@\d+', '@', line) for line in lines]


def read_abc(path, library):
    if path.endswith('.ll'):
        return global_bytes(path, abc_global(library))
    if path.endswith('.c'):
        with open(path) as file:
            array = file.read().partition('unsigned char')[2].partition('{')[2]
        return bytes(map(int, re.findall(r'\d+', array)))
    with open(path, 'rb') as file:
        return file.read()


def main():
    path, fp35, library, *wanted = sys.argv[1:]
    ours = Abc(read_abc(path, library))
    theirs = Abc(MachO(fp35).abc(library))
    our_methods, their_methods = methods(ours), methods(theirs)
    count = 0
    for key in sorted(set(our_methods) & set(their_methods)):
        cls, member, kind = key
        if wanted and cls not in wanted and f'{cls}.{member}' not in wanted:
            continue
        a, b = listing(ours, our_methods[key]), listing(theirs, their_methods[key])
        if without_targets(a) == without_targets(b):
            continue
        count += 1
        natives = (a[-1] == 'native', b[-1] == 'native')
        difference = {(False, True): 'native', (True, False): 'as3'}.get(natives, 'code')
        lines = list(difflib.unified_diff(b, a, lineterm='', n=2 if wanted else 0))[2:]
        print(f'{difference:7} {cls}.{member} {kind} ({len(lines)} lines)')
        if wanted:
            print('\n'.join('    ' + line for line in lines))
    print(count, 'members differ')


if __name__ == '__main__':
    main()
