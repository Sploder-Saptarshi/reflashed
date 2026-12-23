# The ActionScript 2 movies of tests/windows/context-menus.spec.ts: python3 make_menus.py <output directory>. Each puts a menu (ContextMenu, hideBuiltInItems,
# builtInItems, customItems, Stage.showMenu, a clip's own menu, onSelect) on the movie or on a clip, in hand-written byte code.
import struct, sys

out = sys.argv[1] + '/'


def tag(c, b):
    return struct.pack('<HI', c << 6 | 63, len(b)) + b


def bits(v):
    s = ''.join(format(x & (1 << n) - 1, '0%db' % n) for x, n in v if n)
    s += '0' * (-len(s) % 8)
    return bytes(int(s[i : i + 8], 2) for i in range(0, len(s), 8))


rect = lambda a, b, c, d, n=15: bits([(n, 5), (a, n), (b, n), (c, n), (d, n)])


def push(*v):
    b = b''
    for s in v:
        if isinstance(s, bool):
            b += b'\5' + bytes([s])
        elif isinstance(s, int):
            b += b'\7' + struct.pack('<i', s)
        else:
            b += b'\0' + s.encode() + b'\0'
    return b'\x96' + struct.pack('<H', len(b)) + b


GET, SETM, GETM, NEW, CALLM, POP, DEF, SETV = (
    b'\x1c',
    b'\x4f',
    b'\x4e',
    b'\x40',
    b'\x52',
    b'\x17',
    b'\x3c',
    b'\x1d',
)
fn = lambda body: (
    b'\x9b' + struct.pack('<H', len(b'\0\0\0') + 2) + b'\0\0\0' + struct.pack('<H', len(body)) + body
)


def shape(i, w, h, rgb):
    n = 15
    e = lambda v, d: [(1, 1), (1, 1), (n - 2, 4), (0, 1), (v, 1), (d, n)]
    r = [(0, 1), (0b00010, 5), (1, 1)] + e(0, w) + e(1, h) + e(0, -w) + e(1, -h) + [(0, 6)]
    return tag(
        2, struct.pack('<H', i) + rect(0, w, 0, h) + bytes([1, 0]) + bytes(rgb) + bytes([0, 0x10]) + bits(r)
    )


place = lambda i, d, x, y, name: tag(
    26,
    bytes([38])
    + struct.pack('<HH', d, i)
    + bits([(0, 1), (0, 1), (15, 5), (x, 15), (y, 15)])
    + name.encode()
    + b'\0',
)
SHOW = tag(1, b'')
cm = push('m', 0, 'ContextMenu') + NEW + SETV
hide = push(0, 'm') + GET + push('hideBuiltInItems') + CALLM + POP
root = push('_root') + GET + push('menu', 'm') + GET + SETM
stage = push('Stage') + GET + push('showMenu', False) + SETM


def bi(k):
    return push('m') + GET + push('builtInItems') + GETM + push(k, False) + SETM


def item(cap, sep=False, en=True, vis=True):  # m.customItems.push(new ContextMenuItem(cap, fn, sep, en, vis))
    f = fn(push('_root') + GET + push('box') + GETM + push('_x', 200) + SETM)
    return (
        push(vis, en, sep)
        + f
        + push(cap, 5, 'ContextMenuItem')
        + NEW
        + push(1, 'm')
        + GET
        + push('customItems')
        + GETM
        + push('push')
        + CALLM
        + POP
    )


box = push('_root') + GET + push('box') + GETM + push('menu', 'm') + GET + SETM
V = {
    'a0': b'',
    'a1': stage,
    'a2': cm + hide + root,
    'a3': cm + hide + item('Hello') + item('Off', True, False) + item('Gone', False, True, False) + root,
    'a4': cm + item('Hello') + stage + root,
    'a5': cm + bi('zoom') + bi('quality') + bi('print') + root,
    'a6': cm + hide + box,
    'a7': cm + item('Hello') + root,
    'a8': cm + bi('play') + bi('loop') + bi('rewind') + bi('forward_back') + bi('save') + root,
}
for k, c in V.items():
    for ver in (8,):
        b = (
            tag(9, b'\x33\x66\x99')
            + shape(1, 2000, 2000, (255, 200, 0))
            + place(1, 1, 3000, 3000, 'box')
            + tag(12, c + b'\x07\0')
            + SHOW
            + SHOW
            + tag(0, b'')
        )
        b = rect(0, 11000, 0, 8000) + struct.pack('<HH', 12 << 8, 2) + b
        open(out + k + '.swf', 'wb').write(b'FWS' + bytes([ver]) + struct.pack('<I', len(b) + 8) + b)
V = {
    'c0': cm + hide + item('BoxItem') + box,  # clip menu only: inside / outside
    'c1': cm
    + hide
    + item('Root')
    + root
    + push('m2', 0, 'ContextMenu')
    + NEW
    + SETV
    + push(True, True, False)
    + fn(b'')
    + push('Box2', 5, 'ContextMenuItem')
    + NEW
    + push(1, 'm2')
    + GET
    + push('customItems')
    + GETM
    + push('push')
    + CALLM
    + POP
    + push('_root')
    + GET
    + push('box')
    + GETM
    + push('menu', 'm2')
    + GET
    + SETM,
    'c2': cm
    + item('Settings')
    + item('A')
    + item('B', True)
    + item('C', True, False)
    + item('Dee\nEff')
    + item('A')
    + item('')
    + root,
    'c3': cm
    + push('m')
    + GET
    + push('onSelect')
    + fn(push('this') + GET + push('customItems') + GETM + push(0) + GETM + push('caption', 'Changed') + SETM)
    + SETM
    + item('First')
    + root,
    'c4': b'',
    'c5': cm
    + hide
    + push('_global')
    + GET
    + push('x', 1)
    + SETM
    + push('MovieClip')
    + GET
    + push('prototype')
    + GETM
    + push('menu', 'm')
    + GET
    + SETM,
}
for k, c in V.items():
    b = (
        tag(9, b'\x33\x66\x99')
        + shape(1, 2000, 2000, (255, 200, 0))
        + place(1, 1, 3000, 3000, 'box')
        + tag(12, c + b'\x07\0')
        + SHOW
        + tag(12, b'\x07\0')
        + SHOW
        + SHOW
        + tag(0, b'')
    )
    if k == 'c4':
        b = b.replace(b'\x07\0', b'\0\0')
    b = rect(0, 11000, 0, 8000) + struct.pack('<HH', 12 << 8, 3) + b
    open(out + k + '.swf', 'wb').write(b'FWS' + bytes([8]) + struct.pack('<I', len(b) + 8) + b)


def fnp(params, body):
    h = b''.join(p.encode() + b'\0' for p in params)
    h = b'\0' + struct.pack('<H', len(params)) + h
    return b'\x9b' + struct.pack('<H', len(h) + 2) + h + struct.pack('<H', len(body)) + body


def nofn(cap):
    return (
        push(cap, 1, 'ContextMenuItem')
        + NEW
        + push(1, 'm')
        + GET
        + push('customItems')
        + GETM
        + push('push')
        + CALLM
        + POP
    )


ALPHA = [chr(65 + i) * 3 for i in range(17)]
V = {
    'd0': cm
    + hide
    + b''.join(
        item(x)
        for x in (
            'P & Q',
            'R&S',
            'T&&U',
            '&Volt',
            'Playground',
            'Ab',
            'My settings',
            'print...',
            'Zoom',
            'About us',
            '  trimmed  ',
            'L' * 110,
            'aa',
            'A&A',
            'low',
        )
    )
    + nofn('nofn')
    + root,
    'd1': cm + hide + b''.join(item(x, i == 3, True, i != 5) for i, x in enumerate(ALPHA)) + root,
    'd2': cm
    + hide
    + push('m')
    + GET
    + push('onSelect')
    + fnp(
        ['o', 'mm'],
        push('mm')
        + GET
        + push('customItems')
        + GETM
        + push(0)
        + GETM
        + push('caption')
        + push('_root')
        + GET
        + push('box')
        + GETM
        + push('_name')
        + GETM
        + SETM
        + push('o')
        + GET
        + push('_x', 30)
        + SETM,
    )
    + SETM
    + item('First')
    + root,
}
for k, c in V.items():
    b = (
        tag(9, b'\x33\x66\x99')
        + shape(1, 2000, 2000, (255, 200, 0))
        + place(1, 1, 3000, 3000, 'box')
        + tag(12, c + b'\x07\0')
        + SHOW
        + tag(12, b'\x07\0')
        + SHOW
        + SHOW
        + tag(0, b'')
    )
    b = rect(0, 11000, 0, 8000) + struct.pack('<HH', 12 << 8, 3) + b
    open(out + k + '.swf', 'wb').write(b'FWS' + bytes([8]) + struct.pack('<I', len(b) + 8) + b)
sprite = lambda i, *t: tag(39, struct.pack('<HH', i, 1) + b''.join(t) + SHOW + tag(0, b''))


def menu(v, cap):
    return (
        push(v, 0, 'ContextMenu')
        + NEW
        + SETV
        + push(v)
        + GET
        + push('hideBuiltInItems')
        + CALLM
        + POP
        + push(True, True, False)
        + fn(push('_root') + GET + push('_x', 40) + SETM)
        + push(cap, 5, 'ContextMenuItem')
        + NEW
        + push(1, v)
        + GET
        + push('customItems')
        + GETM
        + push('push')
        + CALLM
        + POP
    )


def on(path, v):
    b = push(path[0]) + GET
    for p in path[1:]:
        b += push(p) + GETM
    return b + push('menu', v) + GET + SETM


handler = lambda p: push('_root') + GET + push(p) + GETM + push('onRelease') + fn(b'') + SETM
V = {
    'e0': menu('m', 'Box') + on(['_root', 'spr'], 'm'),
    'e1': menu('m', 'Box') + on(['_root', 'spr'], 'm') + menu('r', 'Root') + on(['_root'], 'r'),
    'e2': menu('m', 'Outer')
    + on(['_root', 'spr'], 'm')
    + menu('r', 'Root')
    + on(['_root'], 'r')
    + menu('i', 'Inner')
    + on(['_root', 'spr', 'in'], 'i'),
    'e3': menu('m', 'Box')
    + on(['_root', 'spr'], 'm')
    + menu('r', 'Root')
    + on(['_root'], 'r')
    + handler('spr'),
}
if True:
    for k, c in V.items():
        for ver in (7, 8):
            b = (
                tag(9, b'\x33\x66\x99')
                + shape(1, 2000, 2000, (255, 200, 0))
                + shape(2, 1000, 1000, (200, 0, 0))
                + sprite(3, place(2, 1, 0, 0, 's'))
                + sprite(4, place(1, 1, 0, 0, 's'), place(3, 2, 1000, 1000, 'in'))
                + place(4, 1, 3000, 3000, 'spr')
                + tag(12, c + b'\x07\0')
                + SHOW
                + tag(0, b'')
            )
            b = rect(0, 11000, 0, 8000) + struct.pack('<HH', 12 << 8, 1) + b
            open(out + '%s_%d.swf' % (k, ver), 'wb').write(
                b'FWS' + bytes([ver]) + struct.pack('<I', len(b) + 8) + b
            )
