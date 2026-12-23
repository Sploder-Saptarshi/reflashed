"""Matches the offsets of fields in Flash Player 35 (arm64) to AIR's (armv7), class by class.

  W=<work folder> python3 -I match_fields.py <Flash Player's disassembly> <result>

Both players have most functions in common. Fields keep their order when a class changes or grows, so if a function uses as
many fields of a class in one build as in the other, they pair up in ascending order. All such pairs vote, and a class gets
the heaviest chain of pairs that ascends in both. The result: {structure: {Flash Player's offset: AIR's offset}}
"""

import collections
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from air import Air
from field_uses import air_uses, flash_player_uses
from flash_player import callee_of, read_disassembly
from names import demangle_all

INLINED_DEPTH = 3


def with_inlined(flash, air, function):
    """Its uses, and those of the functions it calls that AIR does not have: there, they were inlined"""
    uses = collections.defaultdict(set)
    seen = {function}

    def add(name, depth):
        for struct, offsets in flash[name].fields.items():
            uses[struct].update(offsets)
        for callee in flash[name].calls if depth < INLINED_DEPTH else []:
            if callee in flash and callee not in air and callee not in seen:
                seen.add(callee)
                add(callee, depth + 1)

    add(function, 0)
    return uses


def heaviest_chain(votes):
    """Of {(a, b): votes}, the pairs that ascend in both and have the most votes together"""
    pairs = sorted(votes)
    chains = []  # the best that ends with each pair: (votes, pairs)
    for pair in pairs:
        before = [chain for chain, last in zip(chains, pairs) if last[0] < pair[0] and last[1] < pair[1]]
        weight, chain = max(before, key=lambda chain: chain[0], default=(0, []))
        chains.append((weight + votes[pair], chain + [pair]))
    return max(chains, key=lambda chain: chain[0])[1]


def match(flash, air):
    """`flash`, `air`: the uses of both"""
    votes = collections.defaultdict(collections.Counter)
    for function in flash.keys() & air.keys():
        for struct, offsets in with_inlined(flash, air, function).items():
            air_offsets = air[function].get(struct, ())
            if len(offsets) == len(air_offsets):
                votes[struct].update(zip(sorted(offsets), sorted(air_offsets)))
    return {struct: dict(heaviest_chain(pairs)) for struct, pairs in sorted(votes.items())}


def main():
    disassembly, result = sys.argv[1:]
    air = Air(os.path.join(os.environ['W'], 'facts'))
    uses = air_uses(os.path.join(air.facts, 'field-uses'))
    functions = read_disassembly(disassembly)
    callees = {callee_of(instruction) for code in functions.values() for instruction in code}
    demangle_all(functions.keys() | callees - {None})  # all at once, which is faster

    matches = match(flash_player_uses(functions, air, {}), uses)
    # with those, it can follow the objects that fields point to
    matches = match(flash_player_uses(functions, air, matches), uses)
    with open(result, 'w') as output:
        json.dump(matches, output, indent=0)
    print(
        '%d functions, %d classes, %d fields'
        % (len(functions), len(matches), sum(map(len, matches.values())))
    )


main()
