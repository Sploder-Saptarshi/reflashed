#!/usr/bin/env python3
# Copies Flash Player 35's built-in Settings movie (the compressed v6 SWF that SettingsManager::ShowSettings plays:
# Display, Privacy, Local Storage, Microphone, Camera tabs, all languages) out of the FP35 Mach-O and puts one
# DoAction in front of its first frame's code, standing in for what SettingsManager gives it:
#  - inputState (the object the movie reads: Mode, domain, secure, kcurrent, ...) from FlashVars is_*;
#  - the player's settings ("settings": last panel, microphone gain, ...) and the site's ("<domain>/settings": allow,
#    always, klimit, ...), the two SharedObjects SettingsAccess and the movie share in Flash Player: here objects filled
#    from FlashVars ps_* and ds_*. The page keeps them (src/settings/record.ts);
#  - every 20 ms, a set AlertResponse (the movie's answer: 'klimit', 'allow', 'ok', ...) or a changed setting goes to the
#    page with getURL("http://reflashed-settings.invalid/<answer>?<all settings>"), which the page intercepts;
#  - the one question the movie asks the player directly, { query: "defaultMicrophone" }, answered at once by a watch;
#  - the browser gives the devices' names only with its permission: when the list changes while a tab shows it, the tab's
#    menu gets the new one (the page puts the device in use first);
#  - the title says Reflashed in place of Adobe Flash Player;
#  - _root.CheckVisibility, which the player installs (SettingsManager::VisibleProc), and System.security.escapeDomain.
# The SWF is Adobe's data: it goes to the work directory, never into the repo.
#   python3 -I reflashed/fp35/settings_movie.py <fp35 binary> <workdir>/fp35/settings.swf
import re
import struct
import sys
import zlib

d = open(sys.argv[1], 'rb').read()
found = []
i = d.find(b'CWS')
while i >= 0:
    n = struct.unpack('<I', d[i + 4 : i + 8])[0]
    if 10000 < n < 1 << 22:
        try:
            z = zlib.decompressobj()
            body = z.decompress(d[i + 8 : i + 8 + 2 * n])
            if len(body) >= n - 8 and b'Adobe Flash Player Settings' in body and b'AlertResponse' in body:
                found.append(b'FWS' + d[i + 3 : i + 8] + body[: n - 8])
        except zlib.error:
            pass
    i = d.find(b'CWS', i + 1)
if len(found) != 1:
    sys.exit('fp35settings: expected one settings SWF, found %d' % len(found))
swf = found[0]


# ---- a few AVM1 bytecodes (SWF 6 actions)
def P(*vals):
    o = b''
    for v in vals:
        if v is None:
            o += b'\x03'
        elif v is True:
            o += b'\x05\x01'
        elif v is False:
            o += b'\x05\x00'
        elif isinstance(v, str):
            o += b'\x00' + v.encode() + b'\0'
        else:
            o += b'\x07' + struct.pack('<i', v)
    return b'\x96' + struct.pack('<H', len(o)) + o


GETVAR, SETVAR, GETM, SETM, CALLF, CALLM, NEWO, POP, ADD2, EQ2, NOT = (
    b'\x1c',
    b'\x1d',
    b'\x4e',
    b'\x4f',
    b'\x3d',
    b'\x52',
    b'\x40',
    b'\x17',
    b'\x47',
    b'\x49',
    b'\x12',
)


def E(x):
    return x if isinstance(x, bytes) else P(x)


def v(n):
    return P(n) + GETVAR


def mem(o, n):
    return E(o) + P(n) + GETM


def setv(n, val):
    return P(n) + E(val) + SETVAR


def setm(o, n, val):
    return E(o) + P(n) + E(val) + SETM


def callf(n, *a):
    return b''.join(E(x) for x in reversed(a)) + P(len(a), n) + CALLF


def add(*xs):
    o = E(xs[0])
    for x in xs[1:]:
        o += E(x) + ADD2
    return o


def ifnot(cond, then):
    return E(cond) + b'\x9d\x02\x00' + struct.pack('<h', len(then)) + then  # run `then` when cond is false


def func(params, body):
    h = (
        b'\0'
        + struct.pack('<H', len(params))
        + b''.join(p.encode() + b'\0' for p in params)
        + struct.pack('<H', len(body))
    )
    return b'\x9b' + struct.pack('<H', len(h)) + h + body


def geturl2(url, target):  # GetURL2 (method 0): url and target from the stack
    return E(url) + E(target) + b'\x9a\x01\x00\x00'


RET = b'\x3e'
code = setv('inputState', callf('Object'))  # new Object (as a function call: same result for Object)
for k in ('Mode', 'kcurrent'):
    code += setm(v('inputState'), k, callf('Number', v('is_' + k)))
for k in ('domain', 'url', 'scope'):
    code += setm(v('inputState'), k, v('is_' + k))
code += setm(v('inputState'), 'secure', v('is_secure') + P('true') + EQ2)
for k in ('isPrivate', 'showNativeDialog', 'isAOL', 'useCGI'):
    code += setm(v('inputState'), k, False)
# the two settings objects; a setting the page does not send stays undefined, as one never set
N, B, S = (lambda x: callf('Number', x)), (lambda x: x + P('true') + EQ2), (lambda x: x)
PS = (
    ('panel', N),
    ('gain', N),
    ('echosuppression', B),
    ('safefullscreen', B),
    ('defaultMicrophone', S),
    ('defaultCamera', S),
    ('defaultAudio', S),
)
DS = (('klimit', N), ('allow', B), ('allowSecure', B), ('always', B), ('alwaysSecure', B))
state = [P('')]
for obj, pre, keys in (('fwPlayer', 'ps_', PS), ('fwDomain', 'ds_', DS)):
    code += setv(obj, callf('Object')) + setm(v(obj), 'data', callf('Object'))
    for k, conv in keys:
        code += ifnot(v(pre + k) + P(None) + EQ2, setm(mem(v(obj), 'data'), k, conv(v(pre + k))))
        state += ['&%s%s=' % (pre, k), callf('escape', mem(mem(v(obj), 'data'), k))]
# SharedObject.getLocal(name): a SharedObject on the main timeline comes before the player's own
code += setv('SharedObject', callf('Object'))
code += setm(
    v('SharedObject'),
    'getLocal',
    func(['name', 'path'], ifnot(v('name') + P('settings') + EQ2, v('fwDomain') + RET) + v('fwPlayer') + RET),
)
# function fwReport() { s = <state>; if (AlertResponse != undefined || s != fwState) { fwState = s; getURL(...); AlertResponse = undefined; } }
send = (
    setv('fwState', v('fwNow'))
    + geturl2(add('http://reflashed-settings.invalid/', v('AlertResponse'), '?', v('fwNow')), '_self')
    + setv('AlertResponse', None)
)
body = setv('fwNow', add(*state)) + ifnot(
    v('AlertResponse') + P(None) + EQ2 + v('fwNow') + v('fwState') + EQ2 + b'\x10', send
)
code += setv('fwReport', func([], body))
# watch("AlertResponse", function (name, was, is) { if (is.query != undefined) is.response = is_mic; return is; })
code += (
    callf(
        'watch',
        'AlertResponse',
        func(
            ['name', 'was', 'now'],
            ifnot(mem(v('now'), 'query') + P(None) + EQ2, setm(v('now'), 'response', v('is_mic')))
            + v('now')
            + RET,
        ),
    )
    + POP
)
# _root.CheckVisibility(w, h): the player's answer to "is the whole panel visible, nothing over it" (VisibleProc). The
# page shows the panel in its own top-most canvas, so it is; the movie ignores clicks until it has seen true 10 times.
code += setm(v('_root'), 'CheckVisibility', func(['w', 'h'], P(True) + RET))
# System.security.escapeDomain(d): Flash Player's own helper for showing a domain in the panel's HTML text (not in
# AIR). The page passes location.hostname, which holds no HTML characters, so it comes back as it is.
code += setm(mem(v('System'), 'security'), 'escapeDomain', func(['d'], v('d') + RET))


def names(
    cls, menu, cont
):  # if (cont == <cont>) { l = <cls>.names; j = l.join("\n"); if (j != fwNames) {...} }
    title = mem(mem(v(menu), 'sel'), 'title')
    lines = lambda x: add('\n', x, '\n')
    find = E(lines(mem(title, 'text'))) + P(1) + E(lines(v('fwJ'))) + P('indexOf') + CALLM
    pick = setm(title, 'text', E(v('fwL')) + P(0) + GETM) + setm(
        v(menu), 'selected', E(v('fwL')) + P(0) + GETM
    )
    new = (
        callf('killClips', v(menu))
        + POP
        + setv('fwNames', v('fwJ'))
        + setm(v(menu), 'myList', v('fwL'))
        + ifnot(find + P(0) + b'\x48' + NOT, pick)
    )
    look = (
        setv('fwL', mem(v(cls), 'names'))
        + setv('fwJ', P('\n', 1) + v('fwL') + P('join') + CALLM)
        + ifnot(v('fwJ') + v('fwNames') + EQ2, new)
    )
    return ifnot(v('cont') + P(cont) + EQ2 + NOT, look)


code += setv(
    'fwDevices', func([], names('Microphone', 'micmenu', 'microphone') + names('Camera', 'cammenu', 'camera'))
)
# The help button calls getHelpURL, a native function (ASNative(2107, 99)) that AIR does not have; Adobe's help pages are gone too. It calls
# fwHelpPage instead, a name of the same length: the page opens Global Settings.
code += setv('fwHelpPage', func([], setv('AlertResponse', 'help')))
code += callf('setInterval', v('fwReport'), 20) + POP + callf('setInterval', v('fwDevices'), 100) + POP
code += b'\x00'


# The panel's title, in every language, says Reflashed. The string keeps its length (spaces at its end), so no offset in the movie moves.
def title(m):
    return (
        (m[1] + b'Reflashed' + m[2]).ljust(len(m[0]) - 1) + b'\0' if m[1] or m[2] else m[0]
    )  # the bare name is a native dialog's, never shown


swf, n = re.subn(rb'([^\0]*)Adobe Flash Player([^\0]*)\0', title, swf)
if n < 30:
    sys.exit('fp35settings: only %d titles' % n)

old = b'_parent\0\x1c\x96\x0c\0\0getHelpURL\0'
if swf.count(old) != 1:
    sys.exit('fp35settings: no help button')
swf = swf.replace(old, old.replace(b'getHelpURL', b'fwHelpPage'))

b = swf[8:]
nb = b[0] >> 3
rl = (5 + 4 * nb + 7) // 8
out = bytearray(b[: rl + 4])
i = rl + 4
done = False
while i < len(b):
    h = struct.unpack('<H', b[i : i + 2])[0]
    t = h >> 6
    l = h & 63
    hl = 2
    if l == 63:
        l = struct.unpack('<I', b[i + 2 : i + 6])[0]
        hl = 6
    if t == 12 and not done:
        out += struct.pack('<HI', (12 << 6) | 63, len(code)) + code
        done = True
    out += b[i : i + hl + l]
    i += hl + l
    if t == 0:
        break
if not done:
    sys.exit('fp35settings: no DoAction in the settings SWF')
res = swf[:4] + struct.pack('<I', 8 + len(out)) + bytes(out)
open(sys.argv[2], 'wb').write(res)
print('fp35settings: %d bytes, SWF version %d' % (len(res), res[3]))
