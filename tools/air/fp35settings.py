#!/usr/bin/env python3
# Copies Flash Player 35's built-in Settings movie (the compressed v6 SWF that SettingsManager::ShowSettings plays:
# Display, Privacy, Local Storage, Microphone, Camera tabs, all languages) out of the FP35 Mach-O and puts one
# DoAction in front of its first frame's code, standing in for what SettingsManager gives it:
#  - inputState (the object the movie reads: Mode, domain, kcurrent, ...) from FlashVars is_* (the page passes them);
#  - every 50 ms, a set AlertResponse (the movie's answer: 'klimit', 'always', 'ok', ...) is reported to the page with
#    getURL("http://flashwasm-settings.invalid/<answer>?<values>"), which the page intercepts (airsettings.js),
#    then cleared. Values: the domain's and the player's settings the movie keeps in its SharedObjects;
#  - _root.CheckVisibility, which the player installs (SettingsManager::VisibleProc), and System.security.escapeDomain.
# The SWF is Adobe's data: it goes to the work directory, never into the repo.
#   python3 -I tools/air/fp35settings.py <fp35 binary> <workdir>/fp35/settings.swf
import struct, sys, zlib

d = open(sys.argv[1], 'rb').read()
found = []
i = d.find(b'CWS')
while i >= 0:
    n = struct.unpack('<I', d[i + 4:i + 8])[0]
    if 10000 < n < 1 << 22:
        try:
            z = zlib.decompressobj(); body = z.decompress(d[i + 8:i + 8 + 2 * n])
            if len(body) >= n - 8 and b'Adobe Flash Player Settings' in body and b'AlertResponse' in body:
                found.append(b'FWS' + d[i + 3:i + 8] + body[:n - 8])
        except zlib.error:
            pass
    i = d.find(b'CWS', i + 1)
if len(found) != 1: sys.exit('fp35settings: expected one settings SWF, found %d' % len(found))
swf = found[0]

# ---- a few AVM1 bytecodes (SWF 6 actions)
def P(*vals):
    o = b''
    for v in vals:
        if v is None: o += b'\x03'
        elif v is True: o += b'\x05\x01'
        elif v is False: o += b'\x05\x00'
        elif isinstance(v, str): o += b'\x00' + v.encode() + b'\0'
        else: o += b'\x07' + struct.pack('<i', v)
    return b'\x96' + struct.pack('<H', len(o)) + o
GETVAR, SETVAR, GETM, SETM, CALLF, CALLM, NEWO, POP, ADD2, EQ2, NOT = b'\x1c', b'\x1d', b'\x4e', b'\x4f', b'\x3d', b'\x52', b'\x40', b'\x17', b'\x47', b'\x49', b'\x12'
def E(x): return x if isinstance(x, bytes) else P(x)
def v(n): return P(n) + GETVAR
def mem(o, n): return E(o) + P(n) + GETM
def setv(n, val): return P(n) + E(val) + SETVAR
def setm(o, n, val): return E(o) + P(n) + E(val) + SETM
def callf(n, *a): return b''.join(E(x) for x in reversed(a)) + P(len(a), n) + CALLF
def add(*xs):
    o = E(xs[0])
    for x in xs[1:]: o += E(x) + ADD2
    return o
def ifnot(cond, then): return E(cond) + b'\x9d\x02\x00' + struct.pack('<h', len(then)) + then   # run `then` when cond is false
def func(params, body):
    h = b'\0' + struct.pack('<H', len(params)) + b''.join(p.encode() + b'\0' for p in params) + struct.pack('<H', len(body))
    return b'\x9b' + struct.pack('<H', len(h)) + h + body
def geturl2(url, target):   # GetURL2 (method 0): url and target from the stack
    return E(url) + E(target) + b'\x9a\x01\x00\x00'

code = setv('inputState', callf('Object'))   # new Object (as a function call: same result for Object)
num = lambda k: callf('Number', v('is_' + k))
for k in ('Mode', 'kcurrent', 'klimit'): code += setm(v('inputState'), k, num(k))
for k in ('domain', 'url', 'scope'): code += setm(v('inputState'), k, v('is_' + k))
for k in ('isPrivate', 'secure', 'showNativeDialog', 'isAOL', 'useCGI'): code += setm(v('inputState'), k, False)
# function fwReport() { if (AlertResponse != undefined) { getURL("http://flashwasm-settings.invalid/" + AlertResponse + "?...", "_self"); AlertResponse = undefined; } }
ds, ps = mem(v('domainSettings'), 'data'), mem(v('playerSettings'), 'data')
url = add('http://flashwasm-settings.invalid/', v('AlertResponse'),
          '?klimit=', mem(ds, 'klimit'), '&always=', mem(ds, 'always'), '&alwaysSecure=', mem(ds, 'alwaysSecure'),
          '&echosuppression=', mem(ps, 'echosuppression'), '&safefullscreen=', mem(ps, 'safefullscreen'))
then = geturl2(url, '_self') + setv('AlertResponse', None)
body = ifnot(v('AlertResponse') + P(None) + EQ2, then)   # skip when AlertResponse == undefined
code += setv('fwReport', func([], body))
# _root.CheckVisibility(w, h): the player's answer to "is the whole panel visible, nothing over it" (VisibleProc). The
# page shows the panel in its own top-most canvas, so it is; the movie ignores clicks until it has seen true 10 times.
code += setm(v('_root'), 'CheckVisibility', func(['w', 'h'], P(True) + b'\x3e'))
# System.security.escapeDomain(d): Flash Player's own helper for showing a domain in the panel's HTML text (not in
# AIR). The page passes location.hostname, which holds no HTML characters, so it comes back as it is.
code += setm(mem(v('System'), 'security'), 'escapeDomain', func(['d'], v('d') + b'\x3e'))
code += callf('setInterval', v('fwReport'), 50) + POP
code += b'\x00'

b = swf[8:]; nb = b[0] >> 3; rl = (5 + 4 * nb + 7) // 8
out = bytearray(b[:rl + 4]); i = rl + 4; done = False
while i < len(b):
    h = struct.unpack('<H', b[i:i + 2])[0]; t = h >> 6; l = h & 63; hl = 2
    if l == 63: l = struct.unpack('<I', b[i + 2:i + 6])[0]; hl = 6
    if t == 12 and not done: out += struct.pack('<HI', (12 << 6) | 63, len(code)) + code; done = True
    out += b[i:i + hl + l]; i += hl + l
    if t == 0: break
if not done: sys.exit('fp35settings: no DoAction in the settings SWF')
res = swf[:4] + struct.pack('<I', 8 + len(out)) + bytes(out)
open(sys.argv[2], 'wb').write(res)
print('fp35settings: %d bytes, SWF version %d' % (len(res), res[3]))
