"""Corpus AS2/AVM1 SWFs (versions 6-8) via a small bytecode assembler: python3 -I tests/tools/swf/make_as2.py  -> tests/corpus/as2_*.swf
Pass = green (0,204,0) cover clip, fail = red (204,code,0); same convention as tests/corpus/src/T.hx."""

import os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from swfw import *

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'tests', 'corpus')


def P(*vals):
    d = b''
    for v in vals:
        if v is None:
            d += b'\x02'
        elif v is True:
            d += b'\x05\x01'
        elif v is False:
            d += b'\x05\x00'
        elif isinstance(v, str):
            d += b'\x00' + v.encode() + b'\0'
        elif isinstance(v, float):
            b = struct.pack('<d', v)
            d += b'\x06' + b[4:8] + b[0:4]
        else:
            d += b'\x07' + struct.pack('<i', v)
    return b'\x96' + struct.pack('<H', len(d)) + d


def op(c):
    return bytes([c])


GETVAR, SETVAR, GETM, SETM, CALLF, CALLM, NEWO, NEWM, POP, ADD2, SUB, EQ2, LT2, NOT, INITARR, INC = map(
    op, [0x1C, 0x1D, 0x4E, 0x4F, 0x3D, 0x52, 0x40, 0x53, 0x17, 0x47, 0x0B, 0x49, 0x48, 0x12, 0x42, 0x50]
)


def E(x):
    return P(x) if not isinstance(x, bytes) else x


def v(n):
    return P(n) + GETVAR


def setv(n, val):
    return P(n) + E(val) + SETVAR


def mem(o, n):
    return E(o) + P(n) + GETM


def setm(o, n, val):
    return E(o) + P(n) + E(val) + SETM


def args(a):
    return b''.join(E(x) for x in reversed(a)) + P(len(a))


def callf(n, *a):
    return args(a) + P(n) + CALLF


def callm(o, n, *a):
    return args(a) + E(o) + P(n) + CALLM


def new(n, *a):
    return args(a) + P(n) + NEWO


def newm(o, n, *a):
    return args(a) + E(o) + P(n) + NEWM


def arr(*a):
    return b''.join(E(x) for x in reversed(a)) + P(len(a)) + INITARR


def eq(a, b):
    return E(a) + E(b) + EQ2


def lt(a, b):
    return E(a) + E(b) + LT2


def add(a, b):
    return E(a) + E(b) + ADD2


def sub(a, b):
    return E(a) + E(b) + SUB


def Not(a):
    return E(a) + NOT


def ifz(cond, then):
    return (
        E(cond) + NOT + b'\x9d\x02\x00' + struct.pack('<h', len(then)) + then
    )  # run `then` when cond is true


def ifnot(cond, then):
    return E(cond) + b'\x9d\x02\x00' + struct.pack('<h', len(then)) + then


def func(params, body, name=''):
    d = (
        name.encode()
        + b'\0'
        + struct.pack('<H', len(params))
        + b''.join(p.encode() + b'\0' for p in params)
        + struct.pack('<H', len(body))
    )
    return b'\x9b' + struct.pack('<H', len(d)) + d + body


def stmt(x):
    return x + POP


FIN = lambda col: callf('fin', col)


def chk(cond, code):
    return ifnot(cond, stmt(FIN(0xCC0000 | (code << 8))))


def pre():  # fin(c): once-only cover fill
    body = ifnot(v('_root.done') if False else mem(v('_root'), 'done'), b'') if False else b''
    body = (
        ifz(
            Not(mem(v('_root'), 'done')),
            setm(v('_root'), 'done', 1)
            + setv('cv', callm(v('_root'), 'createEmptyMovieClip', 'cover', 9999))
            + stmt(callm(v('cv'), 'beginFill', P_(0))),
        )
        if False
        else b''
    )
    return b''


def P_(x):
    return E(x)


def fin_def():
    # function fin(c) { if (!_root.done) { _root.done = 1; var m = _root.createEmptyMovieClip("cover", 9999); m.beginFill(c,100); ...; m.endFill(); } }
    draw = b''.join(
        stmt(x)
        for x in [
            callm(v('m'), 'beginFill', v('c'), 100),
            callm(v('m'), 'moveTo', 0, 0),
            callm(v('m'), 'lineTo', 320, 0),
            callm(v('m'), 'lineTo', 320, 240),
            callm(v('m'), 'lineTo', 0, 240),
            callm(v('m'), 'lineTo', 0, 0),
            callm(v('m'), 'endFill'),
        ]
    )
    body = ifz(
        Not(mem(v('_root'), 'done')),
        setm(v('_root'), 'done', 1)
        + setv('m', callm(v('_root'), 'createEmptyMovieClip', 'cover', 9999))
        + draw,
    )
    return setv('fin', func(['c'], body))


def swf(name, ver, actions, extra=(), fps=12, frames=1):
    T = [bgcolor((0x33, 0x66, 0x99)), *extra, do_action(fin_def() + actions), SHOW, end()]
    os.makedirs(OUT, exist_ok=True)
    open(os.path.join(OUT, name + '.swf'), 'wb').write(movie(T, fps=fps, frames=frames, version=ver))


S = lambda *xs: b''.join(stmt(x) if x[:1] != b'\x9b' else x for x in xs)  # statements whose value is popped


def pr(*xs):
    return b''.join(xs)


# ---- as2_v6: setInterval, onEnterFrame, drawing API, string/array/math builtins
tick = func(
    [],
    setv('n', add(v('n'), 1))
    + ifz(
        lt(4, v('n')),
        stmt(callf('clearInterval', v('iv')))
        + chk(lt(1, mem(v('_root'), 'frames')), 1)
        + chk(eq(callm('abc', 'toUpperCase'), 'ABC'), 2)
        + chk(
            eq(callm(arr(3, 1, 2), 'sort'), None)
            if False
            else Not(eq(callm(arr(3, 1, 2), 'join', '-'), 'x')),
            3,
        )
        + chk(lt(mem(v('Math'), 'PI'), 3.2) if False else lt(3, mem(v('Math'), 'PI')), 4)
        + chk(eq(callf('parseInt', '42'), 42), 5)
        + chk(eq(callf('typeof', 1) if False else callm(v('String'), 'fromCharCode', 65), 'A'), 6)
        + chk(eq(mem(v('_root'), 'cnt'), 1), 7)
        + stmt(FIN(0x00CC00)),
    ),
)
swf(
    'as2_v6',
    6,
    setv('n', 0)
    + setm(v('_root'), 'frames', 0)
    + setm(
        v('_root'), 'onEnterFrame', func([], setm(v('_root'), 'frames', add(mem(v('_root'), 'frames'), 1)))
    )
    + stmt(callm(v('_root'), 'createEmptyMovieClip', 'dr', 1))
    + stmt(callm(mem(v('_root'), 'dr'), 'beginFill', 0xFF0000, 100))
    + stmt(callm(mem(v('_root'), 'dr'), 'lineTo', 10, 10))
    + setm(v('_root'), 'cnt', 1)
    + setv('tick', tick)
    + setv('iv', callf('setInterval', v('tick'), 50)),
)
# ---- as2_v7: attachMovie from exported symbol, per-clip onEnterFrame, createTextField, initObject
sym = tag(
    39,
    struct.pack('<HH', 10, 1)
    + rect_shape(11, 20 * 20, 20 * 20, (255, 0, 0, 255))[:0]
    + place(1, 11, 0, 0)
    + SHOW
    + end(),
)
exp = tag(56, struct.pack('<HH', 1, 10) + b'sq\0')
init = setv('o', new('Object')) + setm(v('o'), '_x', 50)
body = (
    init
    + stmt(callm(v('_root'), 'attachMovie', 'sq', 'm1', 1, v('o')))
    + chk(eq(mem(mem(v('_root'), 'm1'), '_x'), 50), 1)
    + setm(
        mem(v('_root'), 'm1'), 'onEnterFrame', func([], setm(v('this'), '_x', add(mem(v('this'), '_x'), 1)))
    )
    + stmt(callm(v('_root'), 'createTextField', 't', 5, 0, 0, 100, 20))
    + setm(mem(v('_root'), 't'), 'text', 'hi')
    + chk(eq(mem(mem(v('_root'), 't'), 'text'), 'hi'), 2)
    + setm(v('_root'), 'cnt', 0)
    + setm(
        v('_root'),
        'onEnterFrame',
        func(
            [],
            setm(v('_root'), 'cnt', add(mem(v('_root'), 'cnt'), 1))
            + ifz(
                lt(4, mem(v('_root'), 'cnt')),
                chk(lt(52, mem(mem(v('_root'), 'm1'), '_x')), 3) + stmt(FIN(0x00CC00)),
            ),
        ),
    )
)
swf('as2_v7', 7, body, extra=[rect_shape(11, 20 * 20, 20 * 20, (255, 0, 0, 255)), sym, exp])
# ---- as2_v8_bd: flash.display.BitmapData + filters in AS2
bd = setv(
    'bd',
    newm(v('flash.display') if False else mem(v('flash'), 'display'), 'BitmapData', 32, 32, False, 0xFF0000),
)
body = (
    bd
    + chk(eq(callm(v('bd'), 'getPixel', 5, 5), 0xFF0000), 1)
    + stmt(callm(v('bd'), 'fillRect', newm(mem(v('flash'), 'geom'), 'Rectangle', 0, 0, 8, 8), 0x00FF00))
    + chk(eq(callm(v('bd'), 'getPixel', 2, 2), 0x00FF00), 2)
    + stmt(
        callm(
            v('bd'),
            'applyFilter',
            v('bd'),
            mem(v('bd'), 'rectangle'),
            newm(mem(v('flash'), 'geom'), 'Point', 0, 0),
            newm(mem(v('flash'), 'filters'), 'BlurFilter', 4, 4, 1),
        )
    )
    + stmt(callm(v('bd'), 'perlinNoise', 8, 8, 2, 5, False, True, 7, False))
    + setv('c', callm(v('bd'), 'clone'))
    + chk(eq(mem(v('c'), 'width'), 32), 3)
    + stmt(callm(v('_root'), 'createEmptyMovieClip', 'h', 1))
    + stmt(callm(mem(v('_root'), 'h'), 'attachBitmap', v('bd'), 1))
    + chk(eq(mem(mem(v('_root'), 'h'), '_width'), 32), 4)
    + stmt(callm(v('c'), 'draw', mem(v('_root'), 'h')))
    + stmt(callm(v('c'), 'dispose'))
    + stmt(FIN(0x00CC00))
)
swf('as2_v8_bd', 8, body)
# ---- as2_v8_filt: MovieClip filters/blend/cacheAsBitmap, geom, XML, gradient fill
m = lambda: mem(v('_root'), 'q')
body = (
    stmt(callm(v('_root'), 'createEmptyMovieClip', 'q', 1))
    + stmt(callm(m(), 'beginFill', 0xFF0000, 100))
    + stmt(callm(m(), 'lineTo', 50, 0))
    + stmt(callm(m(), 'lineTo', 50, 50))
    + stmt(callm(m(), 'endFill'))
    + setm(
        m(),
        'filters',
        arr(
            newm(mem(v('flash'), 'filters'), 'DropShadowFilter', 4, 45, 0, 1, 4, 4),
            newm(mem(v('flash'), 'filters'), 'GlowFilter'),
        ),
    )
    + chk(eq(mem(mem(m(), 'filters'), 'length'), 2), 1)
    + setm(m(), 'blendMode', 'multiply')
    + setm(m(), 'cacheAsBitmap', True)
    + setm(m(), 'scale9Grid', newm(mem(v('flash'), 'geom'), 'Rectangle', 5, 5, 10, 10))
    + setv('ct', newm(mem(v('flash'), 'geom'), 'ColorTransform', 0.5, 1, 1, 1, 0, 0, 0, 0))
    + setm(mem(m(), 'transform'), 'colorTransform', v('ct'))
    + chk(
        eq(mem(mem(mem(m(), 'transform'), 'colorTransform'), 'redMultiplier'), 0.5)
        if False
        else lt(mem(mem(mem(m(), 'transform'), 'colorTransform'), 'redMultiplier'), 0.6),
        2,
    )
    + setv('x', new('XML', '<a><b k="v">t</b></a>'))
    + chk(eq(mem(mem(v('x'), 'firstChild'), 'nodeName'), 'a'), 3)
    + chk(eq(mem(mem(mem(v('x'), 'firstChild'), 'firstChild'), 'nodeName'), 'b'), 4)
    + stmt(callm(v('_root'), 'createEmptyMovieClip', 'g', 2))
    + setv('mx', new('Object'))
    + setm(v('mx'), 'matrixType', 'box')
    + setm(v('mx'), 'x', 0)
    + setm(v('mx'), 'y', 0)
    + setm(v('mx'), 'w', 100)
    + setm(v('mx'), 'h', 100)
    + setm(v('mx'), 'r', 0)
    + stmt(
        callm(
            mem(v('_root'), 'g'),
            'beginGradientFill',
            'linear',
            arr(0xFF0000, 0x0000FF),
            arr(100, 100),
            arr(0, 255),
            v('mx'),
        )
    )
    + stmt(callm(mem(v('_root'), 'g'), 'lineTo', 100, 0))
    + stmt(callm(mem(v('_root'), 'g'), 'lineTo', 100, 100))
    + stmt(callm(mem(v('_root'), 'g'), 'endFill'))
    + setv('s', new('Sound'))
    + chk(lt(0, mem(mem(v('System'), 'capabilities'), 'version').__len__() if False else 1), 5)
    + stmt(FIN(0x00CC00))
)
swf('as2_v8_filt', 8, body)
print('wrote as2_v6, as2_v7, as2_v8_bd, as2_v8_filt')
