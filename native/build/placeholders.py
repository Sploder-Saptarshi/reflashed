"""Stand-ins for the symbols that nothing defines yet.

python3 -I placeholders.py <wasm-ld's list of undefined symbols> <the functions among them> <folder>

  _classes.m   Objective-C classes: empty subclasses of NSObject, so messages to them are reported by name
  _strings.m   Apple's string constants, whose values are their own names for nearly all of them
  _data.c      other data, filled with zeros

Functions stay undefined: the page reports each by name the first time it is called.
"""

import os
import re
import sys

STRING_CONSTANT = re.compile(r'(NS|UI|AV|kCF|kSec|kEAGL|kCV|kUT|kCA|kCG|CAL|AVF|WK|kAudio|kCM)[A-Za-z0-9_]*')
CLASS = re.compile(r'OBJC_(?:META)?CLASS_\$_(.*)')

log, functions_file, folder = sys.argv[1:]
with open(log) as file:
    undefined = set(re.findall(r'undefined symbol: (\S+)', file.read()))
with open(functions_file) as file:
    functions = set(file.read().split())

classes = sorted({match[1] for symbol in undefined if (match := CLASS.match(symbol))})
data = sorted(symbol for symbol in undefined - functions if not CLASS.match(symbol))
strings = [symbol for symbol in data if STRING_CONSTANT.fullmatch(symbol)]
others = [symbol for symbol in data if symbol not in strings]


def write(name, lines):
    with open(os.path.join(folder, name), 'w') as file:
        file.write('\n'.join(['// Written by native/build/placeholders.py', *lines, '']))


write(
    '_classes.m',
    [
        '#include "frameworks.h"',
        *(f'@interface {c} : NSObject @end\n@implementation {c} @end' for c in classes),
    ],
)
write('_strings.m', ['#include "frameworks.h"', *(f'id {s} = @"{s}";' for s in strings)])
write(
    '_data.c',
    [f'__attribute__((aligned(16))) char stub_data_{i}[256] __asm__("{s}");' for i, s in enumerate(others)],
)
print(
    f'placeholders: {len(classes)} classes, {len(strings)} string constants, {len(others)} other data symbols'
)
