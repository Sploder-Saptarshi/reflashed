"""Minimal SWF writer used to build the regression test movies (python3 tests/tools/swf/make_movies.py)."""

import struct, zlib


class Bits:
    def __init__(s):
        s.b = []

    def u(s, v, n):
        for i in range(n - 1, -1, -1):
            s.b.append((v >> i) & 1)

    def sb(s, v, n):
        s.u(v & ((1 << n) - 1), n)

    def bytes(s):
        b = s.b + [0] * (-len(s.b) % 8)
        return bytes(int(''.join(map(str, b[i : i + 8])), 2) for i in range(0, len(b), 8))


def nbits_s(*vs):
    n = 1
    for v in vs:
        while not (-(1 << (n - 1)) <= v < (1 << (n - 1))):
            n += 1
    return n


def rect(x0, x1, y0, y1):
    n = nbits_s(x0, x1, y0, y1)
    b = Bits()
    b.u(n, 5)
    for v in (x0, x1, y0, y1):
        b.sb(v, n)
    return b.bytes()


def matrix(sx=None, sy=None, tx=0, ty=0):
    b = Bits()
    if sx is not None:
        fx, fy = int(sx * 65536), int(sy * 65536)
        n = nbits_s(fx, fy)
        b.u(1, 1)
        b.u(n, 5)
        b.sb(fx, n)
        b.sb(fy, n)
    else:
        b.u(0, 1)
    b.u(0, 1)
    n = nbits_s(tx, ty) if (tx or ty) else 0
    b.u(n, 5)
    if n:
        b.sb(tx, n)
        b.sb(ty, n)
    return b.bytes()


def tag(code, data):
    if len(data) < 63:
        return struct.pack('<H', (code << 6) | len(data)) + data
    return struct.pack('<HI', (code << 6) | 63, len(data)) + data


def rgb(c):
    return bytes(c[:3])


def rgba(c):
    return bytes(c[:3]) + bytes([c[3] if len(c) > 3 else 255])


class Shape:
    """Records: fill/line indices; path in twips."""

    def __init__(s, fills, lines):
        s.fills, s.lines, s.rec = fills, lines, []

    def style(s, fill0=None, fill1=None, line=None, move=None):
        s.rec.append(('style', fill0, fill1, line, move))

    def line(s, dx, dy):
        s.rec.append(('line', dx, dy))

    def encode(s, fillbytes, linebytes):
        b = Bits()
        nf = 1 if s.fills else 0
        nfb, nlb = max(1, (len(s.fills)).bit_length()), max(1, (len(s.lines)).bit_length())
        b.u(nfb, 4)
        b.u(nlb, 4)
        for r in s.rec:
            if r[0] == 'style':
                _, f0, f1, ln, mv = r
                b.u(0, 1)
                b.u(0, 1)
                b.u(ln is not None, 1)
                b.u(f1 is not None, 1)
                b.u(f0 is not None, 1)
                b.u(mv is not None, 1)
                if mv:
                    n = nbits_s(*mv)
                    b.u(n, 5)
                    b.sb(mv[0], n)
                    b.sb(mv[1], n)
                if f0 is not None:
                    b.u(f0, nfb)
                if f1 is not None:
                    b.u(f1, nfb)
                if ln is not None:
                    b.u(ln, nlb)
            else:
                _, dx, dy = r
                n = max(2, nbits_s(dx, dy))
                b.u(1, 1)
                b.u(1, 1)
                b.u(n - 2, 4)
                b.u(1, 1)
                b.sb(dx, n)
                b.sb(dy, n)
        b.u(0, 6)
        return fillbytes + linebytes + b.bytes()


def define_shape3(sid, bounds, fills, lines, shape):
    """fills: list of ('solid',(r,g,b,a)) or ('bitmap',type,bitmapid,matrixbytes); lines: [(width,(r,g,b,a))]"""
    fb = bytes([len(fills)])
    for f in fills:
        if f[0] == 'solid':
            fb += b'\x00' + rgba(f[1])
        else:
            fb += bytes([f[1]]) + struct.pack('<H', f[2]) + f[3]
    lb = bytes([len(lines)])
    for w, c in lines:
        lb += struct.pack('<H', w) + rgba(c)
    return tag(32, struct.pack('<H', sid) + rect(*bounds) + shape.encode(fb, lb))


def rect_shape(sid, w, h, fill, line=None):
    sh = Shape([('solid', fill)], [line] if line else [])
    sh.style(fill1=1, line=1 if line else None, move=(0, 0))
    sh.line(w, 0)
    sh.line(0, h)
    sh.line(-w, 0)
    sh.line(0, -h)
    return define_shape3(sid, (0, w, 0, h), [('solid', fill)], [line] if line else [], sh)


def tri_shape(sid, w, h, fill, line=None):
    sh = Shape([('solid', fill)], [line] if line else [])
    sh.style(fill1=1, line=1 if line else None, move=(w // 2, 0))
    sh.line(w // 2, h)
    sh.line(-w, 0)
    sh.line(w // 2, -h)
    return define_shape3(sid, (0, w, 0, h), [('solid', fill)], [line] if line else [], sh)


def place(depth, cid=None, x=0, y=0, move=False, sx=None):
    flags = 0x04 | (0x02 if cid is not None else 0) | (1 if move else 0)
    d = struct.pack('<BH', flags, depth)
    if cid is not None:
        d += struct.pack('<H', cid)
    d += matrix(sx, sx, x, y)
    return tag(26, d)


def remove(depth):
    return tag(28, struct.pack('<H', depth))


SHOW = tag(1, b'')


def bgcolor(c):
    return tag(9, rgb(c))


def end():
    return tag(0, b'')


def do_action(code):
    return tag(12, code + b'\x00')


def do_abc(abc, name='x'):
    return tag(82, struct.pack('<I', 1) + name.encode() + b'\0' + abc)


def symbol_class(pairs):
    d = struct.pack('<H', len(pairs))
    for i, n in pairs:
        d += struct.pack('<H', i) + n.encode() + b'\0'
    return tag(76, d)


def bitmap_lossless2(cid, w, h, argb_rows):
    raw = b''
    for row in argb_rows:
        for r, g, b, a in row:  # premultiplied
            raw += bytes([a, r * a // 255, g * a // 255, b * a // 255])
    return tag(36, struct.pack('<HBHH', cid, 5, w, h) + zlib.compress(raw))


def movie(tags, w=320, h=240, fps=12, frames=1, version=9):
    body = rect(0, w * 20, 0, h * 20) + struct.pack('<HH', fps * 256, frames) + b''.join(tags)
    return b'FWS' + bytes([version]) + struct.pack('<I', 8 + len(body)) + body


# --- AS2 bytecode helpers
def a_push(*vals):
    d = b''
    for v in vals:
        if isinstance(v, str):
            d += b'\x00' + v.encode() + b'\0'
        else:
            d += b'\x07' + struct.pack('<i', v)
    return b'\x96' + struct.pack('<H', len(d)) + d


A_CALLFN = b'\x3d'
A_POP = b'\x17'
A_TRACE = b'\x26'
A_STOP = b'\x07'


def a_call(name, *args):
    return a_push(*reversed(args), len(args), name) + A_CALLFN + A_POP
