"""Writes a file's bytes as a C array.

python3 -I embed.py <name> <file> <out.c>     -> const unsigned char <name>[], const int <name>_len
"""

import sys

name, source, target = sys.argv[1:]
with open(source, 'rb') as file:
    data = file.read()
with open(target, 'w') as file:
    file.write(f'const unsigned char {name}[] = {{{",".join(map(str, data))}}};\n')
    file.write(f'const int {name}_len = {len(data)};\n')
