# airapi.py: make avmglue's ABC (AIR's player classes) show a web movie the API Flash Player 35 shows it.
# Called by lcabc.py on its copy of the ABC. AIR's VM runs in Flash Player's API series here (tools/air/irpatch.txt,
# PlayerAvmCore), so a name whose namespace carries an AIR-only version marker is hidden from movies; this gives
#  - names Flash Player lacks (flash.desktop.NativeApplication, MouseEvent.clickCount, Socket.remoteAddress, ...)
#    the marker of AIR_1_0, so a movie neither sees them nor clashes with them (a subclass can define its own
#    clickCount instead of failing with VerifyError #1053), and
#  - names Flash Player versions differently (System.disposeXML: FP 10.1, MouseEvent.RIGHT_CLICK: SWF 18) its marker,
# and adds ContextMenuBuiltInItems.clone (Flash Player has it; AIR doesn't).
# The two tables are `python3 -I apidiff.py --plan <AbcData.ll> <PlayerAvmCore.ll> <fp35 binary>` (public API names
# and their versions, as in Adobe's ActionScript reference). AIR's own code runs at VM_INTERNAL and still sees all.
# Markers: a namespace URI ending in U+E000 + 660 + ApiVersion (avmplus api-versions); 661 = AIR_1_0.
import struct

CLASSES = {
    ('flash.desktop', 'InvokeEventReason'): 661,
    ('flash.desktop', 'NativeApplication'): 661,
    ('flash.desktop', 'NativeDragActions'): 661,
    ('flash.desktop', 'NativeDragOptions'): 661,
    ('flash.desktop', 'Updater'): 661,
    ('flash.display', 'NativeWindow'): 661,
    ('flash.events', 'DRMDeviceGroupErrorEvent'): 692,
    ('flash.events', 'DRMDeviceGroupEvent'): 692,
    ('flash.events', 'NativeDragEvent'): 661,
    ('flash.events', 'PermissionEvent'): 661,
    ('flash.events', 'TouchEventIntent'): 661,
    ('flash.filesystem', 'StorageVolumeInfo'): 661,
    ('flash.html', 'HTMLHost'): 661,
    ('flash.html', 'HTMLLoader'): 661,
    ('flash.html', 'HTMLPDFCapability'): 661,
    ('flash.net', 'URLRequestDefaults'): 661,
    ('flash.net.drm', 'DRMContentData'): 663,
    ('flash.net.drm', 'DRMDeviceGroup'): 675,
    ('flash.net.drm', 'DRMPlaybackTimeWindow'): 663,
    ('flash.permissions', 'PermissionStatus'): 661,
    ('flash.security', 'IURIDereferencer'): 661,
    ('flash.security', 'RevocationCheckSettings'): 661,
    ('flash.security', 'SignatureStatus'): 661,
    ('flash.security', 'SignerTrustSettings'): 661,
    ('flash.security', 'XMLSignatureValidator'): 661,
    ('flash.system', 'SecurityPrivilege'): 661,
}
MEMBERS = {}   # (package, class, 'i'|'s', name, kind): marker, from the lines of _M (package class side name kind marker)
_M = '''
flash.display3D Context3D i createVideoTexture method 706
flash.display3D Context3D s supportsVideoTexture getter 706
flash.display3D.textures VideoTexture i attachCamera method 706
flash.display3D.textures VideoTexture i attachNetStream method 706
flash.display3D.textures VideoTexture i videoHeight getter 706
flash.display3D.textures VideoTexture i videoWidth getter 706
flash.display NativeMenu i parent getter 661
flash.display NativeMenu i numItems getter 661
flash.display NativeMenu i items getter 661
flash.display NativeMenu i items setter 661
flash.display NativeMenu i addItem method 661
flash.display NativeMenu i addItemAt method 661
flash.display NativeMenu i containsItem method 661
flash.display NativeMenu i getItemAt method 661
flash.display NativeMenu i getItemByName method 661
flash.display NativeMenu i removeItem method 661
flash.display NativeMenu i removeItemAt method 661
flash.display NativeMenu i removeAllItems method 661
flash.display NativeMenu i getItemIndex method 661
flash.display NativeMenu i setItemIndex method 661
flash.display NativeMenu i addSubmenuAt method 661
flash.display NativeMenu i addSubmenu method 661
flash.display NativeMenu i display method 661
flash.display NativeMenuItem i menu getter 661
flash.display NativeMenuItem i name getter 661
flash.display NativeMenuItem i name setter 661
flash.display NativeMenuItem i isSeparator getter 661
flash.display NativeMenuItem i checked getter 661
flash.display NativeMenuItem i checked setter 661
flash.display NativeMenuItem i label getter 661
flash.display NativeMenuItem i label setter 661
flash.display NativeMenuItem i keyEquivalent getter 661
flash.display NativeMenuItem i keyEquivalent setter 661
flash.display NativeMenuItem i keyEquivalentModifiers getter 661
flash.display NativeMenuItem i keyEquivalentModifiers setter 661
flash.display NativeMenuItem i mnemonicIndex getter 661
flash.display NativeMenuItem i mnemonicIndex setter 661
flash.display NativeMenuItem i submenu getter 661
flash.display NativeMenuItem i submenu setter 661
flash.display NativeMenuItem i data getter 661
flash.display NativeMenuItem i data setter 661
flash.ui ContextMenu i numItems getter 661
flash.ui ContextMenu i items getter 661
flash.ui ContextMenu i items setter 661
flash.ui ContextMenu i addItemAt method 661
flash.ui ContextMenu i containsItem method 661
flash.ui ContextMenu i getItemAt method 661
flash.ui ContextMenu i removeItemAt method 661
flash.ui ContextMenu i getItemIndex method 661
flash.ui ContextMenu i removeAllItems method 661
flash.ui ContextMenu i display method 661
flash.events DRMErrorEvent i contentData getter 663
flash.events DRMErrorEvent i contentData setter 663
flash.events DRMStatusEvent i contentData getter 663
flash.events DRMStatusEvent i contentData setter 663
flash.events DRMStatusEvent i detail getter 661
flash.events DRMStatusEvent i isAnonymous getter 661
flash.events DRMStatusEvent i isAvailableOffline getter 661
flash.events DRMStatusEvent i isLocal getter 663
flash.events DRMStatusEvent i isLocal setter 663
flash.events DRMStatusEvent i policies getter 661
flash.events DRMStatusEvent i voucher getter 663
flash.events DRMStatusEvent i voucher setter 663
flash.events DRMStatusEvent i voucherEndDate getter 661
flash.events Event s CLOSING const 661
flash.events Event s DISPLAYING const 661
flash.events Event s EXITING const 661
flash.events Event s HTML_BOUNDS_CHANGE const 661
flash.events Event s HTML_DOM_INITIALIZE const 661
flash.events Event s HTML_RENDER const 661
flash.events Event s LOCATION_CHANGE const 661
flash.events Event s NETWORK_CHANGE const 661
flash.events Event s USER_IDLE const 661
flash.events Event s USER_PRESENT const 661
flash.events FocusEvent i direction getter 661
flash.events FocusEvent i direction setter 661
flash.events GestureEvent i commandKey getter 661
flash.events GestureEvent i commandKey setter 661
flash.events GestureEvent i controlKey getter 661
flash.events GestureEvent i controlKey setter 661
flash.events MouseEvent i clickCount getter 661
flash.events MouseEvent i commandKey getter 661
flash.events MouseEvent i commandKey setter 661
flash.events MouseEvent i controlKey getter 661
flash.events MouseEvent i controlKey setter 661
flash.events MouseEvent s CONTEXT_MENU const 678
flash.events MouseEvent s MIDDLE_CLICK const 678
flash.events MouseEvent s MIDDLE_MOUSE_DOWN const 678
flash.events MouseEvent s MIDDLE_MOUSE_UP const 678
flash.events MouseEvent s RIGHT_CLICK const 678
flash.events MouseEvent s RIGHT_MOUSE_DOWN const 678
flash.events MouseEvent s RIGHT_MOUSE_UP const 678
flash.events TouchEvent i commandKey getter 661
flash.events TouchEvent i commandKey setter 661
flash.events TouchEvent i controlKey getter 661
flash.events TouchEvent i controlKey setter 661
flash.events VideoTextureEvent i codecInfo const 706
flash.events VideoTextureEvent i colorSpace getter 706
flash.events VideoTextureEvent i status getter 706
flash.events VideoTextureEvent s RENDER_STATE const 706
flash.net FileReference i extension getter 661
flash.net LocalConnection i isPerUser getter 660
flash.net LocalConnection i isPerUser setter 660
flash.net SecureSocket i connect method 674
flash.net SecureSocket i serverCertificateStatus getter 674
flash.net SecureSocket s isSupported getter 674
flash.net.drm DRMContentData i getVoucherAccessInfo method 667
flash.net.drm DRMDeviceGroup i serverUrl getter 661
flash.net.drm DRMManager i resetDRMVouchers method 663
flash.sensors Geolocation s LOCATION_ACCURACY_BEST const 661
flash.sensors Geolocation s LOCATION_ACCURACY_HUNDRED_METERS const 661
flash.sensors Geolocation s LOCATION_ACCURACY_KILOMETER const 661
flash.sensors Geolocation s LOCATION_ACCURACY_NEAREST_TEN_METERS const 661
flash.sensors Geolocation s LOCATION_ACCURACY_THREE_KILOMETERS const 661
flash.system Capabilities s languages getter 661
flash.system System s disposeXML method 667
'''

def u30(v):
    out = bytearray()
    while True:
        c = v & 0x7f; v >>= 7
        out.append(c | (0x80 if v else 0))
        if not v: return bytes(out)

class Rd:
    def __init__(s, b, p=0): s.b = b; s.p = p
    def u8(s): v = s.b[s.p]; s.p += 1; return v
    def u30(s):
        v = 0; sh = 0
        while True:
            c = s.u8(); v |= (c & 0x7f) << sh; sh += 7
            if not c & 0x80 or sh >= 35: return v

def rewrite(b, classes, members, clone=True):
    """b: ABC bytes. Returns new ABC bytes."""
    r = Rd(b, 4)
    pos = {}
    def pool(name, item):
        pos[name] = r.p; n = r.u30()
        for _ in range(max(n - 1, 0)): item()
        pos[name + '_end'] = r.p
        return n
    n_int = pool('int', r.u30); n_uint = pool('uint', r.u30)
    pos['dbl'] = r.p; nd = r.u30(); r.p += 8 * max(nd - 1, 0); pos['dbl_end'] = r.p
    strs = [None]
    pos['str'] = r.p; ns_ = r.u30()
    for _ in range(max(ns_ - 1, 0)):
        n = r.u30(); strs.append(b[r.p:r.p + n].decode('utf-8', 'surrogatepass')); r.p += n
    pos['str_end'] = r.p
    nss = [None]; pos['ns'] = r.p; nn = r.u30()
    for _ in range(max(nn - 1, 0)): k = r.u8(); nss.append((k, r.u30()))
    pos['ns_end'] = r.p
    nssets = [None]; pos['nsset'] = r.p; nset = r.u30()
    for _ in range(max(nset - 1, 0)): nssets.append([r.u30() for _ in range(r.u30())])
    mns = [None]; pos['mn'] = r.p; nm = r.u30()
    for _ in range(max(nm - 1, 0)):
        k = r.u8()
        if k in (7, 13): mns.append(('q', r.u30(), r.u30()))
        elif k in (15, 16): mns.append(('x', r.u30()))
        elif k in (17, 18): mns.append(('x',))
        elif k in (9, 14): nmi = r.u30(); mns.append(('m', nmi, r.u30()))
        elif k in (27, 28): mns.append(('x', r.u30()))
        elif k == 29: q = r.u30(); mns.append(('x', q, [r.u30() for _ in range(r.u30())]))
        else: raise SystemExit('airapi: multiname kind %d' % k)
    pos['mn_end'] = r.p
    pos['meth'] = r.p; nmeth = r.u30()
    for _ in range(nmeth):
        pc = r.u30(); r.u30(); [r.u30() for _ in range(pc)]; r.u30(); fl = r.u8()
        if fl & 8: [(r.u30(), r.u8()) for _ in range(r.u30())]
        if fl & 0x80: [r.u30() for _ in range(pc)]
    pos['meth_end'] = r.p
    for _ in range(r.u30()):
        r.u30()
        for _ in range(r.u30()): r.u30(); r.u30()
    # traits: record (name field position, length, multiname index) per trait
    patches = []   # (pos, old_len, new_bytes)
    def traits(owner, side):
        cnt_pos = r.p; n = r.u30(); out = []
        for _ in range(n):
            p0 = r.p; mi = r.u30(); p1 = r.p; kb = r.u8(); k = kb & 15
            if k in (0, 6): r.u30(); r.u30(); vi = r.u30(); (r.u8() if vi else 0)
            elif k in (1, 2, 3, 5): r.u30(); r.u30()
            elif k == 4: r.u30(); r.u30()
            if kb & 0x40: [r.u30() for _ in range(r.u30())]
            out.append((p0, p1 - p0, mi, k))
        return cnt_pos, n, out, r.p
    ninst = r.u30(); inst = []
    for _ in range(ninst):
        p0 = r.p; ci = r.u30(); p1 = r.p; r.u30(); fl = r.u8()
        if fl & 8: r.u30()
        [r.u30() for _ in range(r.u30())]
        iinit = r.u30(); inst.append({'cname': (p0, p1 - p0, ci), 'iinit': iinit, 'itr': traits(ci, 'i')})
    for c in inst: r.u30(); c['str'] = traits(c['cname'][2], 's')
    script_traits = []
    for _ in range(r.u30()): r.u30(); script_traits.append(traits(None, 'g'))
    pos['body'] = r.p; nbody = r.u30(); bodies = {}
    for _ in range(nbody):
        b0 = r.p; m = r.u30(); hdr = (r.u30(), r.u30(), r.u30(), r.u30()); n = r.u30(); r.p += n
        for _ in range(r.u30()): [r.u30() for _ in range(5)]
        traits(None, 'b'); bodies[m] = hdr
    pos['end'] = r.p

    def qname(mi):
        """(namespace kind, URI without version marker, name) of a QName, or of a Multiname by its first namespace"""
        m = mns[mi]
        if m[0] == 'm' and nssets[m[2]]: m = ('q', nssets[m[2]][0], m[1])   # as apidiff.py reads it
        if m[0] != 'q': return None
        k, si = nss[m[1]]; uri = strs[si] or ''
        base = uri
        while base and 0xe000 <= ord(base[-1]) <= 0xf8ff: base = base[:-1]
        return k, base, strs[m[2]]
    new_strs = []; new_ns = []; new_mn = []
    str_ix = {s: i for i, s in enumerate(strs) if s is not None}
    ns_ix = {}; mn_ix = {}
    def string(s):
        if s not in str_ix: str_ix[s] = len(strs) + len(new_strs); new_strs.append(s)
        return str_ix[s]
    def namespace(kind, uri, marker):
        key = (kind, uri, marker)
        if key not in ns_ix:
            ns_ix[key] = len(nss) + len(new_ns); new_ns.append((kind, string(uri + chr(0xe000 + marker))))
        return ns_ix[key]
    def multiname(ns, name):
        key = (ns, name)
        if key not in mn_ix: mn_ix[key] = len(mns) + len(new_mn); new_mn.append((ns, string(name)))
        return mn_ix[key]
    def renamed(mi, marker):
        k, base, name = qname(mi)
        return multiname(namespace(k, base, marker), name)

    # class names: the script trait (what a movie looks up) and the instance's own name
    cls_of = {}   # (pkg, name) -> inst index
    done_c = set()
    for cnt_pos, n, trs, end in script_traits:
        for p0, ln, mi, k in trs:
            q = qname(mi)
            if not q or q[0] != 0x16: continue
            key = (q[1], q[2])
            if k == 4: cls_of[key] = None
            if key in classes:
                patches.append((p0, ln, u30(renamed(mi, classes[key])))); done_c.add(key)
    for i, c in enumerate(inst):
        q = qname(c['cname'][2])
        if not q: continue
        key = (q[1], q[2]); cls_of[key] = i
        if key in classes:
            p0, ln, mi = c['cname']; patches.append((p0, ln, u30(renamed(mi, classes[key]))))
    missing = set(classes) - done_c
    assert not missing, 'airapi: classes not found %s' % sorted(missing)
    KIND = {0: 'slot', 1: 'method', 2: 'getter', 3: 'setter', 6: 'const'}
    done_m = set()
    for (pkg, cn, side, name, kind), marker in members.items():
        i = cls_of.get((pkg, cn))
        assert i is not None, 'airapi: class %s.%s' % (pkg, cn)
        for p0, ln, mi, k in inst[i]['itr' if side == 'i' else 'str'][2]:
            q = qname(mi)
            if q and q[0] == 0x16 and q[1] == '' and q[2] == name and KIND.get(k) == kind:
                patches.append((p0, ln, u30(renamed(mi, marker)))); done_m.add((pkg, cn, side, name, kind))
    missing = set(members) - done_m
    assert not missing, 'airapi: members not found %s' % sorted(missing)

    extra_meth = b''; extra_body = b''; n_extra = 0
    if clone:
        # ContextMenuBuiltInItems.clone(): a new ContextMenuBuiltInItems with this one's eight flags
        bi = cls_of[('flash.ui', 'ContextMenuBuiltInItems')]; c = inst[bi]
        props = {}
        for p0, ln, mi, k in c['itr'][2]:
            q = qname(mi)
            if q and KIND.get(k) == 'getter': props[q[2]] = mi
        assert all(qname(mi)[2] != 'clone' for _, _, mi, _ in c['itr'][2]), 'airapi: clone exists'
        cmn = c['cname'][2]
        ms = mns[props['save']]; pubns = ms[1] if ms[0] == 'q' else nssets[ms[2]][0]   # the namespace its properties have
        m_clone = nmeth
        extra_meth = u30(0) + u30(cmn) + u30(0) + b'\x00'
        code = b'\xd0\x30\x5d' + u30(cmn) + b'\x4a' + u30(cmn) + b'\x00\xd5'
        for it in ['save', 'zoom', 'quality', 'play', 'loop', 'rewind', 'forwardAndBack', 'print']:
            code += b'\xd1\xd0\x66' + u30(props[it]) + b'\x61' + u30(props[it])
        code += b'\xd1\x48'
        h = bodies[c['iinit']]
        extra_body = u30(m_clone) + u30(3) + u30(2) + u30(h[2]) + u30(h[3]) + u30(len(code)) + code + u30(0) + u30(0)
        trait = u30(multiname(pubns, 'clone')) + b'\x01' + u30(0) + u30(m_clone)
        cnt_pos, n, trs, end = c['itr']
        patches.append((cnt_pos, len(u30(n)), u30(n + 1)))
        patches.append((end, 0, trait))
        n_extra = 1

    # rebuild: pools grow at their ends, the method and body lists by one, then the trait patches
    def blob(lst_pos, cnt, items):
        return u30(cnt + len(items) if cnt else len(items) + 1)
    def sstr(s): e = s.encode('utf-8', 'surrogatepass'); return u30(len(e)) + e
    pre = []
    pre.append((pos['str'], len(u30(ns_)), u30(len(strs) + len(new_strs))))
    pre.append((pos['str_end'], 0, b''.join(sstr(s) for s in new_strs)))
    pre.append((pos['ns'], len(u30(nn)), u30(len(nss) + len(new_ns))))
    pre.append((pos['ns_end'], 0, b''.join(bytes([k]) + u30(si) for k, si in new_ns)))
    pre.append((pos['mn'], len(u30(nm)), u30(len(mns) + len(new_mn))))
    pre.append((pos['mn_end'], 0, b''.join(b'\x07' + u30(ns) + u30(si) for ns, si in new_mn)))
    if n_extra:
        pre.append((pos['meth'], len(u30(nmeth)), u30(nmeth + 1)))
        pre.append((pos['meth_end'], 0, extra_meth))
        pre.append((pos['body'], len(u30(nbody)), u30(nbody + 1)))
        pre.append((pos['end'], 0, extra_body))
    allp = sorted(pre + patches, key=lambda x: (x[0], x[1]))
    out = bytearray(); cur = 0
    for p, ln, nb in allp:
        assert p >= cur, 'airapi: overlapping patches'
        out += b[cur:p]; out += nb; cur = p + ln
    out += b[cur:pos['end']]
    return bytes(out), nmeth + n_extra

for _l in _M.strip().splitlines():
    _p = _l.split(); MEMBERS[(_p[0], _p[1], _p[2], _p[3], _p[4])] = int(_p[5])
