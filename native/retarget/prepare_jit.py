"""Prepares a module of the JIT's front end (avmplus) or of native/jit/ to link beside AIR's own modules.

 python3 -I prepare_jit.py <in.bc> <symbols that AIR defines, as "T _name" lines> <out.bc>

1. The JIT keeps its own Verifier, FrameState and CodeWriter, which track more about each value: these classes get
   other names of the same length, and AIR's stay untouched.
2. What AIR's modules define already becomes a declaration, so that AIR's code is used wherever it exists.
3. Of what is left, copies of inline functions become internal.
"""

import os
import re
import subprocess
import sys
import tempfile

# As C++ mangles them: the length, then the name
RENAMED = {
    '8Verifier': '8JitVerif',
    '10FrameState': '10JitFrameSt',
    '10FrameValue': '10JitFrameVa',
    '10CodeWriter': '10JitCodeWr',
    '10NullWriter': '10JitNullWr',
    '13CodegenDriver': '13JitCodegenDr',
    '15RestArgAnalyzer': '15JitRestArgAna',
}

# Replaced on purpose. They are weak: a build whose AIR module still has its own keeps that one
REPLACED = {
    '_ZN7avmplus7AvmCore11throwErrorVEPNS_12ClassClosureEiPNS_6StringES4_S4_',
    '_ZN7avmplus7AvmCore23handleInterruptToplevelEPNS_8ToplevelEb',
    '_ZN7avmplus7AvmCore13setStackLimitEm',
}


def run(*command):
    return subprocess.run(command, stdout=subprocess.PIPE, text=True, check=True).stdout


def read_symbols(path):
    with open(path) as file:
        symbols = (line.split() for line in file)
        return {name for kind, name in symbols if kind in 'TDWBRV'}


def defined_symbols(bitcode):
    """The names of the strong and of the weak definitions"""
    strong, weak = set(), set()
    for line in run('llvm-nm-18', '--defined-only', bitcode).splitlines():
        kind, name = line.split()[-2:]
        name = name.removeprefix('_')  # Mach-O's
        if kind in 'TDBRS':
            strong.add(name)
        elif kind in 'WV':
            weak.add(name)
    return strong, weak


def rename_classes(source, folder):
    ir = run('llvm-dis-18', source, '-o', '-')
    for name, ours in RENAMED.items():
        ir = re.sub(r'(?<![0-9])' + name, ours, ir)
    text, bitcode = os.path.join(folder, 'renamed.ll'), os.path.join(folder, 'renamed.bc')
    with open(text, 'w') as file:
        file.write(ir)
    run('llvm-as-18', text, '-o', bitcode)
    return bitcode


def make_declarations(bitcode, names, folder):
    ir = run('llvm-dis-18', bitcode, '-o', '-')
    variables = {name.strip('"') for name in re.findall(r'^@("?[^ =]+"?) = ', ir, re.M)}
    options = [('--glob=' if name in variables else '--func=') + name for name in names]
    result = os.path.join(folder, 'without.bc')
    run('llvm-extract-18', '--delete', bitcode, '-o', result, *options)
    return result


def main():
    source, air_symbols, output = sys.argv[1:]
    with tempfile.TemporaryDirectory() as folder:
        bitcode = rename_classes(source, folder)
        strong, weak = defined_symbols(bitcode)
        left_to_air = ((strong | weak) & read_symbols(air_symbols)) - REPLACED
        if left_to_air:
            bitcode = make_declarations(bitcode, sorted(left_to_air), folder)

        kept = (strong | (weak & REPLACED)) - left_to_air
        api = os.path.join(folder, 'api.txt')
        with open(api, 'w') as file:
            file.writelines(name + '\n' for name in sorted(kept))
        internalize = ['-passes=internalize,globaldce', '-internalize-public-api-file=' + api]
        run('opt-18', *internalize, bitcode, '-o', output)

    name = os.path.basename(source)
    inline = len(weak - left_to_air)
    print(
        f'{name}: {len(kept)} kept, {len(left_to_air)} left to AIR, {inline} inline copies made internal',
        file=sys.stderr,
    )


main()
