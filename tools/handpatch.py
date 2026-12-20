#!/usr/bin/env python3
"""Session 57: hand-written routines (runtime/hand_raster.c) take over lifted functions. For each address in the list, the lifted
definition `void f_X(void){` is renamed `void f_X_lifted(void){` (its chunk only), so direct calls and the call_ind table reach the
hand-written f_X, which can still fall back to f_X_lifted (rt_hand_set(0), page query &hand=0). Run after memofs.py.
Usage: handpatch.py <gendir> [--undo]   (list: tools/hand_list.txt). Idempotent. Writes <gendir>/hand.on, which makes build.sh compile and
link runtime/hand_raster.c (without the rename the two definitions would clash); --undo removes it. Off by default (Session 57: no speed gain)."""
import glob, os, sys
g = sys.argv[1]; undo = '--undo' in sys.argv
names = [l.split()[0] for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'hand_list.txt')) if l.strip() and not l.startswith('#')]
for n in names:
    a, b = 'void %s(void){' % n, 'void %s_lifted(void){' % n
    if undo: a, b = b, a
    for f in glob.glob(os.path.join(g, 'chunk_*.c')):
        s = open(f).read()
        if a in s:
            open(f, 'w').write(s.replace(a, b, 1)); print(f, n, 'undone' if undo else 'renamed'); break
m = os.path.join(g, 'hand.on')
if undo:
    os.path.exists(m) and os.remove(m)
else:
    open(m, 'w').write('runtime/hand_raster.c replaces: ' + ' '.join(names) + '\n')
