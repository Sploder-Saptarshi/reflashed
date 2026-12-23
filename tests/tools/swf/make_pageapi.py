#!/usr/bin/env python3
"""Writes tests/movies/pageapi.swf (tests/element/flash-api.spec.ts): a SWF 7 movie of 5 frames, 200 x 100, for the plug-in's JavaScript methods."""

import os, struct


def tag(c, b):
    return struct.pack('<HI', c << 6 | 63, len(b)) + b


def bits(v):  # [(value, bits)]
    s = ''.join(format(x & (1 << n) - 1, '0%db' % n) if n else '' for x, n in v)
    s += '0' * (-len(s) % 8)
    return bytes(int(s[i : i + 8], 2) for i in range(0, len(s), 8))


def rect(a, b, c, d, n=14):
    return bits([(n, 5), (a, n), (b, n), (c, n), (d, n)])


def shape(i, w, h, rgb):  # a filled rectangle from 0,0
    n = 13
    edge = lambda v, d: [(1, 1), (1, 1), (n - 2, 4), (0, 1), (v, 1), (d, n)]
    r = [(0, 1), (0b00010, 5), (1, 1)] + edge(0, w) + edge(1, h) + edge(0, -w) + edge(1, -h) + [(0, 6)]
    return tag(
        2, struct.pack('<H', i) + rect(0, w, 0, h) + bytes([1, 0]) + bytes(rgb) + bytes([0, 0x10]) + bits(r)
    )


def place(i, depth, x=0, y=0, name=None):
    return tag(
        26,
        bytes([6 | (32 if name else 0)])
        + struct.pack('<HH', depth, i)
        + bits([(0, 1), (0, 1), (13, 5), (x, 13), (y, 13)])
        + ((name.encode() + b'\0') if name else b''),
    )


def push(*v):
    b = b''.join(b'\0' + s.encode() + b'\0' for s in v)
    return b'\x96' + struct.pack('<H', len(b)) + b


def do(b):
    return tag(12, b + b'\0')


STOP, SET, SHOW, END = b'\x07', b'\x1d', tag(1, b''), tag(0, b'')


def let(k, v):
    return push(k, v) + SET


label = lambda s: tag(43, s.encode() + b'\0')
load = lambda url: push(url, '_level0') + b'\x9a\x01\0' + b'\x80'  # loadVariables
clip = tag(
    39,
    struct.pack('<HH', 3, 3)
    + place(2, 1)
    + do(STOP)
    + SHOW
    + label('mid')
    + do(let('/:midRan', 'yes'))
    + SHOW
    + SHOW
    + END,
)
body = (
    tag(9, bytes([0x33, 0x66, 0x99]))
    + shape(1, 1000, 2000, (255, 0, 0))
    + shape(2, 400, 400, (0, 255, 0))
    + clip
    + place(1, 1)
    + place(3, 2, 2000, 200, 'clip')
    + do(let('score', '5') + let('one', '1') + load('vars.txt') + STOP)
    + SHOW
    + label('second')
    + SHOW
    + do(let('three', 'yes'))
    + SHOW
    + label('fourth')
    + SHOW
    + do(STOP)
    + SHOW
    + END
)
body = rect(0, 4000, 0, 2000) + struct.pack('<HH', 12 << 8, 5) + body
open(os.path.join(os.path.dirname(__file__), '..', 'pageapi.swf'), 'wb').write(
    b'FWS\x07' + struct.pack('<I', len(body) + 8) + body
)
