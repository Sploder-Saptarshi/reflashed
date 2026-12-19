#!/usr/bin/env python3
"""Post-gen patch (Session 27): the Isolate/AvmCore enter spinlock in f_08a5d10e (x86 xchg [edi],eax; test; jnz) never yields.
With JSPI coroutine threads the lock holder is suspended, so the waiter spins forever (corpus 'worker' hang).
Insert rt_spin_yield() (runtime/libc_shim.c) in the retry loop. usage: spinpatch.py <gen_dir> (idempotent)."""
import sys, re
g = sys.argv[1]
p = f'{g}/chunk_0452e.c'; s = open(p).read()
old = 'L_08a5d16d:;\neax=(u32)(edx);\n'
if 'rt_spin_yield' in s: print('already patched'); sys.exit(0)
assert s.count(old) == 1
s = s.replace(old, 'L_08a5d16d:;\nrt_spin_yield();\neax=(u32)(edx);\n')
s = s.replace('void f_08a5d10e(void){', 'void rt_spin_yield(void);\nvoid f_08a5d10e(void){', 1)
open(p, 'w').write(s); print('patched', p)
