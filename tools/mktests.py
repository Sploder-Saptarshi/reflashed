"""Generate the regression SWFs into tools/tests/*.swf"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from swfw import *
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'tests')
T = {}
RED, GREEN, BLUE, WHITE = (255, 0, 0, 255), (0, 200, 0, 255), (0, 0, 255, 255), (255, 255, 255, 255)

# (a) shapes
T['shapes'] = movie([bgcolor((240, 240, 200)),
    rect_shape(1, 100 * 20, 60 * 20, RED, (60, BLUE)), tri_shape(2, 80 * 20, 80 * 20, GREEN, (40, (0, 0, 0, 255))),
    rect_shape(3, 50 * 20, 50 * 20, (0, 0, 255, 128)),
    place(1, 1, 20 * 20, 20 * 20), place(2, 2, 150 * 20, 100 * 20), place(3, 3, 80 * 20, 60 * 20, sx=1.0), SHOW, end()])

# (b) animation, 4 frames, ends with stop
T['anim'] = movie([bgcolor((255, 255, 255)),
    rect_shape(1, 40 * 20, 40 * 20, RED), rect_shape(2, 60 * 20, 30 * 20, BLUE),
    place(1, 1, 10 * 20, 10 * 20), SHOW,
    place(1, None, 80 * 20, 40 * 20, move=True), SHOW,
    place(2, 2, 150 * 20, 120 * 20), remove(1), SHOW,
    place(2, None, 200 * 20, 180 * 20, move=True), do_action(A_STOP), SHOW, end()], frames=4)

# (c) AS2: trace + draw
as2 = (a_push('hello from as2') + A_TRACE +
       a_call('beginFill', 0x00aa33, 100) + a_call('moveTo', 20, 20) + a_call('lineTo', 200, 30) +
       a_call('lineTo', 120, 200) + a_call('lineTo', 20, 20) + a_call('endFill') + A_STOP)
T['as2'] = movie([bgcolor((230, 230, 255)), do_action(as2), SHOW, end()])

# (e) bitmap
rows = [[((x * 8) & 255, (y * 8) & 255, 128 + (x ^ y) % 100, 255 if (x // 4 + y // 4) % 5 else 128) for x in range(32)] for y in range(32)]
bm = Shape([('bitmap', 0x40, 1, matrix(20.0, 20.0))], [])
bm.style(fill1=1, move=(0, 0)); bm.line(32 * 20 * 4, 0); bm.line(0, 32 * 20 * 3); bm.line(-32 * 20 * 4, 0); bm.line(0, -32 * 20 * 3)
T['bitmap'] = movie([bgcolor((255, 255, 255)), bitmap_lossless2(1, 32, 32, rows),
    define_shape3(2, (0, 128 * 20, 0, 96 * 20), [('bitmap', 0x40, 1, matrix(20.0, 20.0))], [], bm),
    place(1, 2, 30 * 20, 30 * 20), SHOW, end()])

# (f) text with an embedded 2-glyph font
def glyph(w, h, tri=False):
    s = Shape([1], [])
    s.style(fill0=1, move=(0, 0))
    if tri: s.line(w // 2, -h); s.line(w // 2, h); s.line(-w, 0)
    else: s.line(w, 0); s.line(0, -h); s.line(-w, 0); s.line(0, h)
    return s.encode(b'', b'')
gl = [glyph(700, 800), glyph(700, 800, True)]
hdr = 2 + 1 + 1 + 1 + 4 + 2 + 4 * len(gl) + 4  # up to offsettable start handled below
def font2():
    name = b'T'
    d = struct.pack('<HBBB', 5, 0x80 | 0x08 | 0x04, 0, len(name)) + name + struct.pack('<H', len(gl))
    base = len(gl) * 4 + 4
    offs, pos = [], base
    for g in gl: offs.append(pos); pos += len(g)
    d += b''.join(struct.pack('<I', o) for o in offs) + struct.pack('<I', pos) + b''.join(gl)
    d += b''.join(struct.pack('<H', c) for c in (ord('A'), ord('B')))
    d += struct.pack('<hhh', 800, 200, 0) + struct.pack('<hh', 800, 800) + rect(0, 700, -800, 0) * 2 + struct.pack('<H', 0)
    return tag(48, d)
et = struct.pack('<H', 6) + rect(0, 200 * 20, 0, 60 * 20) + bytes([0x8d, 0x09]) + struct.pack('<HH', 5, 40 * 20) + rgba((200, 0, 0, 255)) + b'\0ABBA\0'
T['text'] = movie([bgcolor((255, 255, 255)), font2(), tag(37, et), place(1, 6, 20 * 20, 30 * 20), SHOW, end()])

from abcgen import build_main
def as3_movie(ops, exc=False):
    return movie([tag(69, b'\x08\0\0\0'), bgcolor((255, 255, 255)), do_abc(build_main(ops, exc)), symbol_class([(0, 'Main')]), SHOW, end()], version=10)
T['as3'] = as3_movie([(0xff8800, 20, 20, 200, 100), (0x2244ff, 100, 90, 150, 100)])
T['as3exc'] = as3_movie([(0xff8800, 20, 20, 200, 100), (0x2244ff, 100, 90, 150, 100)], exc=True)
if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    for n, d in T.items(): open(f'{OUT}/{n}.swf', 'wb').write(d)
    print('wrote', ', '.join(T))
