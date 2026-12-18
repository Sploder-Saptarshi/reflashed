"""Tiny hand-assembled ABC (AS3) generator: class Main extends flash.display.Sprite whose constructor draws via graphics."""
import struct
def u30(v):
    o = b''
    while True:
        b = v & 0x7f; v >>= 7
        if v: o += bytes([b | 0x80])
        else: return o + bytes([b])
def s_(x): return u30(len(x.encode())) + x.encode()

def build_main(draw_ops, with_exc=False):
    """draw_ops: list of (color, x, y, w, h). if with_exc: a throw/catch runs between rect 1 and the last rect."""
    S = ['', 'Main', 'flash.display', 'Sprite', 'graphics', 'beginFill', 'drawRect', 'endFill', 'trace', 'Error', 'boom', 'as3 hello', 'caught']
    si = {s: i for i, s in enumerate(S)}
    ints = [0] + sorted({c for c, *_ in draw_ops})
    ii = {v: i for i, v in enumerate(ints)}
    ns = [(0x16, 0), (0x16, si['flash.display'])]   # idx1 pkg "", idx2 flash.display
    mn = [(1, 'Main'), (2, 'Sprite'), (1, 'graphics'), (1, 'beginFill'), (1, 'drawRect'), (1, 'endFill'), (1, 'trace'), (1, 'Error')]
    mi = {n: i + 1 for i, (_, n) in enumerate(mn)}
    def op(*a): return b''.join(a)
    def pushint(v): return b'\x2d' + u30(ii[v])
    code = b''
    code += b'\xd0\x30' + b'\xd0\x49' + u30(0)           # getlocal0 pushscope; getlocal0 constructsuper 0
    exc = []
    def rect(c, x, y, w, h):
        r = b'\xd0\x66' + u30(mi['graphics']) + pushint(c) + b'\x4f' + u30(mi['beginFill']) + u30(1)
        r += b'\xd0\x66' + u30(mi['graphics']) + b''.join(b'\x25' + u30(v) for v in (x, y, w, h)) + b'\x4f' + u30(mi['drawRect']) + u30(4)
        r += b'\xd0\x66' + u30(mi['graphics']) + b'\x4f' + u30(mi['endFill']) + u30(0)
        return r
    code += b'\x5d' + u30(mi['trace']) + b'\x2c' + u30(si['as3 hello']) + b'\x4f' + u30(mi['trace']) + u30(1)
    for k, r in enumerate(draw_ops):
        if with_exc and k == len(draw_ops) - 1:
            start = len(code)
            code += b'\x5d' + u30(mi['Error']) + b'\x2c' + u30(si['boom']) + b'\x4a' + u30(mi['Error']) + u30(1) + b'\x03'
            end_ = len(code)
            target = len(code)
            code += b'\x09\x29'                              # label; pop(exception object)
            code += b'\x5d' + u30(mi['trace']) + b'\x2c' + u30(si['caught']) + b'\x4f' + u30(mi['trace']) + u30(1)
            exc.append((start, end_, target, mi['Error'], 0))
        code += rect(*r)
    code += b'\x47'
    # ints (s32 vlq): use u30 encoding for positive values (up to 2^28)
    abc = struct.pack('<HH', 16, 46) + u30(len(ints)) + b''.join(u30(v) for v in ints[1:])
    abc += u30(1) + u30(1)                                    # uints, doubles (empty)
    abc += u30(len(S)) + b''.join(s_(x) for x in S[1:])
    abc += u30(len(ns) + 1) + b''.join(bytes([k]) + u30(n) for k, n in ns)
    abc += u30(1)                                             # ns sets
    abc += u30(len(mn) + 1) + b''.join(b'\x07' + u30(n) + u30(si[nm]) for n, nm in mn)
    abc += u30(3)                                             # methods: 0 script init, 1 cinit, 2 iinit
    abc += (u30(0) + u30(0) + u30(0) + b'\x00') * 3
    abc += u30(0)                                             # metadata
    abc += u30(1)                                             # classes
    abc += u30(mi['Main']) + u30(mi['Sprite']) + b'\x01' + u30(0) + u30(2) + u30(0)   # instance_info
    abc += u30(1) + u30(0)                                    # class_info: cinit=1, no traits
    abc += u30(1) + u30(0) + u30(1) + u30(mi['Main']) + b'\x04' + u30(0) + u30(0)       # script: init=0, 1 trait (class)
    abc += u30(3)                                             # method bodies
    sinit = b'\xd0\x30\x5d' + u30(mi['Main']) + b'\x60' + u30(mi['Sprite']) + b'\x30\x60' + u30(mi['Sprite']) + b'\x58' + u30(0) + b'\x1d\x68' + u30(mi['Main']) + b'\x47'
    abc += u30(0) + u30(3) + u30(1) + u30(0) + u30(2) + u30(len(sinit)) + sinit + u30(0) + u30(0)
    abc += u30(1) + u30(1) + u30(1) + u30(3) + u30(3) + u30(1) + b'\x47' + u30(0) + u30(0)
    abc += u30(2) + u30(6) + u30(1) + u30(3) + u30(4) + u30(len(code)) + code + u30(len(exc))
    for f, t, tg, ty, vn in exc: abc += u30(f) + u30(t) + u30(tg) + u30(ty) + u30(vn)
    abc += u30(0)
    return abc
