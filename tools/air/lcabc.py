# lcabc.py <PlayerAvmCore.ll> <out.c>: AIR for iOS ships flash.net.LocalConnection as an AS3 stub (empty methods,
# isSupported false) although the C++ LocalConnectionObject is compiled in. This writes a copy of avmglue's ABC
# (avmplus::NativeID::avmglue_abc_data) with the LocalConnection methods made native (their bodies removed, so the
# parser accepts them) and isSupported returning true, plus the method ids, in the order reflashed/plat/lconn.c's
# thunks expect. The copy keeps the original's size (the removed bodies leave zero padding, which the parser ignores).
# flash.ui.ContextMenu, ContextMenuItem and ContextMenuBuiltInItems are stubs there too (isSupported false, every
# property null): their properties become native (reflashed/plat/ctxmenu.c binds them to ContextMenuObject and
# ContextMenuItemObject, also compiled in), isSupported true, and ContextMenuItem's constructor puts its four arguments
# into caption, separatorBefore, enabled, visible. airstubs.py does the rest (ContextMenu's constructor and clone, clipboard
# items, and other stub classes).
# Then airapi.py makes the copy show web movies Flash Player's API (AIR-only names hidden, ContextMenuBuiltInItems.clone).
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import abcdump

GLOBAL = '_ZN7avmplus8NativeID16avmglue_abc_dataE'
ORDER = [('close', 'method'), ('connect', 'method'), ('domain', 'getter'), ('send', 'method'), ('client', 'getter'),
         ('client', 'setter'), ('isPerUser', 'getter'), ('isPerUser', 'setter'), ('allowDomain', 'method'),
         ('allowInsecureDomain', 'method')]

def u30(v):
    out = bytearray()
    while True:
        c = v & 0x7f; v >>= 7
        out.append(c | (0x80 if v else 0))
        if not v: return bytes(out)

b = abcdump.ir_bytes(sys.argv[1], GLOBAL)
strs, mns, methods, inst, bodies = abcdump.parse(b)
lay = abcdump.parse.layout
cls = [c for c in inst if c['name'] == 'LocalConnection']
assert len(cls) == 1, 'LocalConnection class'
tr = {(nm, k): m for nm, k, m in cls[0]['traits']}
ids = [tr[x] for x in ORDER]
sup = [m for nm, k, m in cls[0]['ctraits'] if nm == 'isSupported' and k == 'getter'][0]
assert all(methods[m]['flags'] & 0x20 == 0 and m in bodies for m in ids), 'already native?'
assert bodies[sup] == bytes.fromhex('d0302748'), 'isSupported body %s' % bodies[sup].hex()

out = bytearray(b)
for m in ids: out[methods[m]['fpos']] |= 0x20
s0, s1, cpos = lay['spans'][sup]
out[cpos + 2] = 0x26   # pushfalse -> pushtrue

# ---- ContextMenu family
def klass(n):
    c = [c for c in inst if c['name'] == n]; assert len(c) == 1, n; return c[0]
CM, CMI, BII, NMI, NM = klass('ContextMenu'), klass('ContextMenuItem'), klass('ContextMenuBuiltInItems'), klass('NativeMenuItem'), klass('NativeMenu')
def trait(c, nm, k):
    t = [m for n, kk, m in c['traits'] if n == nm and kk == k]; assert len(t) == 1, (c['name'], nm, k); return t[0]
# the order plat/ctxmenu.c's thunks expect
CM_ORDER = [(CM, 'builtInItems', 'getter'), (CM, 'builtInItems', 'setter'), (CM, 'customItems', 'getter'), (CM, 'customItems', 'setter'),
            (CM, 'hideBuiltInItems', 'method'), (CMI, 'caption', 'getter'), (CMI, 'caption', 'setter'),
            (CMI, 'separatorBefore', 'getter'), (CMI, 'separatorBefore', 'setter'), (CMI, 'visible', 'getter'), (CMI, 'visible', 'setter'),
            (NMI, 'enabled', 'getter'), (NMI, 'enabled', 'setter')]
for it in ['save', 'zoom', 'quality', 'play', 'loop', 'rewind', 'forwardAndBack', 'print']:
    CM_ORDER += [(BII, it, 'getter'), (BII, it, 'setter')]
# the menu itself: InteractiveObject.onContextMenuEvent (AS3, on MouseEvent.CONTEXT_MENU) calls these two, stubs in AIR
CM_ORDER += [(NM, 'dispatchContextMenuSelect', 'method'), (CM, 'display', 'method')]
for it in ['link', 'clipboardMenu', 'clipboardItems']: CM_ORDER += [(CM, it, 'getter'), (CM, it, 'setter')]
cm_ids = [trait(c, nm, k) for c, nm, k in CM_ORDER]
assert all(methods[m]['flags'] & 0x20 == 0 and m in bodies for m in cm_ids), 'ContextMenu: already native?'
for m in cm_ids: out[methods[m]['fpos']] |= 0x20
cm_ids += [m for nm, k, m in klass('AudioDeviceManager')['ctraits'] if nm == 'getInstance']; assert len(cm_ids) == 38   # (native already; returns null)
cms = [m for nm, k, m in CM['ctraits'] if nm == 'isSupported' and k == 'getter'][0]
assert bodies[cms] == bytes.fromhex('d0302748'), 'ContextMenu.isSupported body %s' % bodies[cms].hex()
out[lay['spans'][cms][2] + 2] = 0x26
# a new constructor body (it names only multinames already in the pool: the traits' own and the class's)
tm = lambda c, n: u30(c['tmn'][n])
new_bodies = {}
new_bodies[CMI['iinit']] = (2, 5, bytes.fromhex('d030d04900') + b'\xd0\xd1\x61' + tm(CMI, 'caption') + b'\xd0\xd2\x61' + tm(CMI, 'separatorBefore')
                             + b'\xd0\xd3\x61' + tm(NMI, 'enabled') + b'\xd0\x62\x04\x61' + tm(CMI, 'visible') + b'\x47')
for m in new_bodies: assert bodies[m] == bytes.fromhex('d030d0490047'), 'constructor %d: %s' % (m, bodies[m].hex())
def body_bytes(m):
    if m not in new_bodies: return bytes(out[lay['spans'][m][0]:lay['spans'][m][1]])
    ms, lc, code = new_bodies[m]; h = abcdump.parse.headers[m]
    return u30(m) + u30(max(ms, h[0])) + u30(max(lc, h[1])) + u30(h[2]) + u30(h[3]) + u30(len(code)) + code + u30(0) + u30(0)

keep = [m for m in lay['spans'] if m not in ids and m not in cm_ids]
body = u30(len(keep)) + b''.join(body_bytes(m) for m in sorted(keep, key=lambda m: lay['spans'][m][0]))
new = bytes(out[:lay['bstart']]) + body + bytes(out[lay['end']:])
# Flash Player's API surface for web movies (airapi.py): AIR-only names hidden, versions as Flash Player's, one method more
import airapi
new, nmeth = airapi.rewrite(new, airapi.CLASSES, airapi.MEMBERS)
import airstubs
new = airstubs.patch(new)   # AIR's stub classes with Flash Player's behaviour
SIZE = len(b) + 4096   # tools/air/irpatch.txt gives AIR this length (and one method more)
assert len(new) <= SIZE and nmeth == 5572 and len(b) == 358932, (len(new), nmeth, len(b))
new += bytes(SIZE - len(new))

with open(sys.argv[2], 'w') as f:
    f.write('// generated by tools/air/lcabc.py from AIR\'s PlayerAvmCore: do not commit\n')
    f.write('const int air_lc_ids[%d] = {%s};\n' % (len(ids), ', '.join(map(str, ids))))
    f.write('const int air_cm_ids[%d] = {%s};\n' % (len(cm_ids), ', '.join(map(str, cm_ids))))
    f.write('const unsigned char %s[%d] = {\n' % (GLOBAL, len(new)))
    for i in range(0, len(new), 32): f.write(','.join(str(x) for x in new[i:i+32]) + ',\n')
    f.write('};\n')
print('lcabc: methods', ids, 'isSupported', sup, 'ContextMenu natives', len(cm_ids), 'bodies %d -> %d' % (len(lay['spans']), len(keep)))
