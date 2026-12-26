# forward_frame.py <in.ll> <out.ll>: lets lifted Flash Player code keep what it reads from its stack frame.
#
# fp35lift makes every access to a lifted function's frame volatile, so nothing is kept in a register and
# the interpreter reads each value from memory again and again. Only the loads become ordinary ones here:
# the stores stay volatile, so the frame holds the same bytes at the same times, for the functions that are
# given its address and for MMgc's scan of the stack. LLVM reads memory again wherever a call or another
# store may have changed it. A slot that was never written reads as some value, which `freeze` keeps from
# being undefined behaviour.
import re
import sys

LOAD = re.compile(r'^(\s*)%([-\w.]+) = load volatile (i\d+|ptr|float|double|<[^>]*>), (ptr .*)$')


def forward(line, number):
    found = LOAD.match(line.rstrip('\n'))
    if not found:
        assert 'load volatile' not in line, 'a volatile load of an unexpected form: ' + line
        return line
    indent, name, kind, rest = found.groups()
    read = f'%frame.read{number}'
    return f'{indent}{read} = load {kind}, {rest}\n{indent}%{name} = freeze {kind} {read}\n'


def main(source, target):
    with open(source) as lines:
        text = lines.readlines()
    # a longjmp back into a function would need the loads after setjmp to stay volatile
    assert not any('setjmp' in line for line in text), 'lifted code calls setjmp'
    with open(target, 'w') as out:
        out.writelines(forward(line, number) for number, line in enumerate(text))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
