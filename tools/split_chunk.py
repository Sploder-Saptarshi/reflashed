#!/usr/bin/env python3
"""Split an oversized lifted chunk (e.g. chunk_xtra_*.c, 140 MB) into ~TARGET-byte parts so clang fits in memory
(the whole file needed >7 GB and was OOM-killed under parallel builds). Chunks hold only non-static `void f_X(void){...}`
definitions after a header, so parts are independent. Removes the original .c/.o. Usage: split_chunk.py <chunk.c> [MB=8]"""
import os, re, sys
src = sys.argv[1]; target = int(sys.argv[2] if len(sys.argv) > 2 else 8) << 20
lines = open(src).read().split('\n')
i = next(k for k, l in enumerate(lines) if l.startswith('void f_'))
head, body = lines[:i], lines[i:]
parts, cur, size = [], [], 0
for l in body:
    if l.startswith('void f_') and size > target: parts.append(cur); cur, size = [], 0
    cur.append(l); size += len(l) + 1
parts.append(cur)
base = src[:-2]
for n, p in enumerate(parts):
    open(f'{base}_p{n:02d}.c', 'w').write('\n'.join(head + p) + '\n')
os.remove(src)
if os.path.exists(base + '.o'): os.remove(base + '.o')
print(len(parts), 'parts')
