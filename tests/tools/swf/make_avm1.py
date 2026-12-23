"""AVM1 smoke tests for the AIR player's lifted ActionScript 2 loop: python3 -I tests/tools/swf/make_avm1.py -> tests/avm1/t_*.swf
Each SWF (version 6, no AS2 natives) runs gotoAndStop(red frame) and then, when its condition holds, gotoAndStop(green frame):
the stage centre is green (0,204,0) when the condition holds, red when it does not (t_false must be red)."""

import os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from swfw import *

src = (
    open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'make_as2.py'))
    .read()
    .split('\n# ---- as2_v6')[0]
)
g = {'__file__': os.path.abspath(os.path.join(os.path.dirname(__file__), 'make_as2.py'))}
exec(compile(src, 'as2gen', 'exec'), g)
P, eq, add, setv, v, ifz, lt, Not = g['P'], g['eq'], g['add'], g['setv'], g['v'], g['ifz'], g['lt'], g['Not']
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'tests', 'avm1')


def goto(n):
    return b'\x81\x02\x00' + struct.pack('<H', n)


STOP = b'\x07'
TESTS = {
    't_true': (b'', True),
    't_false': (b'', Not(True)),
    't_eq': (b'', eq(5, 5)),
    't_add': (b'', eq(add(2, 3), 5)),
    't_var': (setv('x', 5), eq(v('x'), 5)),
    't_lt': (b'', lt(2, 3)),
    't_str': (b'', eq(add('a', 'b'), 'ab')),
}
os.makedirs(OUT, exist_ok=True)
for n, (pre, cond) in TESTS.items():
    code = pre + goto(1) + ifz(cond, goto(2)) + STOP
    tags = [
        bgcolor((51, 102, 153)),
        do_action(code),
        tag(1, b''),
        rect_shape(1, 6400, 4800, (204, 0, 0)),
        place(1, 1),
        tag(1, b''),
        rect_shape(2, 6400, 4800, (0, 204, 0)),
        place(1, 2, move=True),
        tag(1, b''),
        end(),
    ]
    open(os.path.join(OUT, n + '.swf'), 'wb').write(movie(tags, frames=3, version=6))
print('avm1smoke: %d SWFs in %s' % (len(TESTS), OUT))
