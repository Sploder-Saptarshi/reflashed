#!/usr/bin/env python3
"""strip_leaf_frames.py <in.ll> <out.ll>: drop the frame writes nothing can see in the lifted code's leaf functions.

fp35lift makes frame accesses volatile so that callees and MMgc's stack scan see the frame. A leaf function here is one
that calls only other leaf functions, intrinsics and the assert report (a printf): nothing can collect while its frame lives. A slot of its frame that
is only ever written (forward_frame.py has made the reads plain, so opt removed them) is then seen by nobody, yet SParser's
readers make dozens of such writes a call.

Run on the output of opt -O2. The leaves are marked noinline, so that LLVM compiles their callers as before: a bigger
HandleDoActions frame would change how deep a movie can recurse. release.sh's wasm-opt still inlines a few of them.
"""

import re
import sys

DEFINE = re.compile(r'^define .*@("[^"]+"|[-\w.$]+)\(')
CALL = re.compile(r'\b(?:call|invoke) [^@]*?(@"[^"]+"|@[-\w.$]+|%[-\w.]+)\(')
ALLOCA = re.compile(r'^\s*(%[-\w.]+) = alloca ')
LOCAL = re.compile(r'%[-\w.]+')
PRINTS = "@_Z12mpi_debugstrPKc"  # platform/script/avm1.c: a printf


def functions(lines):
    """The (name, first line, line after the last) of each definition."""
    start = name = None
    for number, line in enumerate(lines):
        match = DEFINE.match(line)
        if match:
            start, name = number, "@" + match.group(1)
        elif line.startswith("}") and start is not None:
            yield name, start, number + 1
            start = None


def leaf_names(lines, bodies):
    """The functions that only reach other leaves and intrinsics."""
    calls = {}
    for name, start, end in bodies:
        body = lines[start + 1 : end]
        calls[name] = {m.group(1) for line in body for m in CALL.finditer(line)}
        # A call this cannot name (through a constant expression) could go anywhere
        if any(re.search(r"\b(call|invoke) ", line) and not CALL.search(line) for line in body):
            calls[name].add("unknown")
        if any(" asm " in line for line in body):
            calls[name].add("asm")
    leaves = set(calls)
    while True:
        bad = {n for n in leaves if any(c not in leaves and c != PRINTS and not c.startswith("@llvm.") for c in calls[n])}
        if not bad:
            return leaves
        leaves -= bad


def write_only_stores(body):
    """The indices of stores to allocas that have no other use but lifetime markers."""
    allocas = {m.group(1) for line in body if (m := ALLOCA.match(line))}
    stores = {name: [] for name in allocas}
    seen = set()
    for index, line in enumerate(body):
        if ALLOCA.match(line) or "@llvm.lifetime." in line:
            continue
        used = [n for n in LOCAL.findall(line) if n in allocas]
        if not used:
            continue
        store = re.match(r"^\s*store volatile \S+ (\S+), ptr (%[-\w.]+), align \d+\s*$", line)
        if store and store.group(2) in allocas and store.group(1) not in allocas:
            stores[store.group(2)].append(index)
        else:
            seen.update(used)
    return {index for name, found in stores.items() if name not in seen for index in found}


def main():
    source, target = sys.argv[1:]
    with open(source) as file:
        lines = file.read().split("\n")
    bodies = list(functions(lines))
    leaves = leaf_names(lines, bodies)
    dead = set()
    for name, start, end in bodies:
        if name in leaves and name.startswith("@fp35"):
            dead.update(start + index for index in write_only_stores(lines[start:end]))
            lines[start], count = re.subn(r" \{$", " noinline {", lines[start])
            assert count == 1, lines[start]
    with open(target, "w") as file:
        file.write("\n".join(line for number, line in enumerate(lines) if number not in dead))
    print(f"strip_leaf_frames: functions={sum(n.startswith('@fp35') for n in leaves)} stores={len(dead)}")


if __name__ == "__main__":
    main()
