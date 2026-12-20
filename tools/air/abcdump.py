# abcdump.py <module.ll> <global name> [class name]: dump an ABC byte array held in LLVM IR (e.g. AIR's avmglue_abc_data in
# PlayerAvmCore) - classes and, for the named class, its traits and method bodies' opcodes (names only for common ops).
import re, struct, sys

def ir_bytes(path, name):
    for line in open(path, encoding='latin-1'):
        if line.startswith('@' + name + ' '):
            s = line.split(' c"', 1)[1].rsplit('"', 1)[0]
            out = bytearray(); i = 0
            while i < len(s):
                if s[i] == '\\':
                    if s[i+1] == '\\': out.append(92); i += 2
                    else: out.append(int(s[i+1:i+3], 16)); i += 3
                else: out.append(ord(s[i])); i += 1
            return bytes(out)
    raise SystemExit('not found')

class R:
    def __init__(s, b): s.b = b; s.p = 0
    def u8(s): v = s.b[s.p]; s.p += 1; return v
    def u16(s): v = struct.unpack_from('<H', s.b, s.p)[0]; s.p += 2; return v
    def u30(s):
        v = 0; sh = 0
        while True:
            c = s.u8(); v |= (c & 0x7f) << sh; sh += 7
            if not c & 0x80 or sh >= 35: return v
    def s32(s):
        v = s.u30(); return v - (1 << 32) if v & 0x80000000 else v
    def d(s): v = struct.unpack_from('<d', s.b, s.p)[0]; s.p += 8; return v

def parse(b):
    r = R(b); r.u16(); r.u16()
    ints = [0] + [r.s32() for _ in range(max(r.u30() - 1, 0))]
    uints = [0] + [r.u30() for _ in range(max(r.u30() - 1, 0))]
    dbls = [0] + [r.d() for _ in range(max(r.u30() - 1, 0))]
    strs = ['*']
    for _ in range(max(r.u30() - 1, 0)):
        n = r.u30(); strs.append(r.b[r.p:r.p+n].decode('utf-8', 'replace')); r.p += n
    nss = [None]
    for _ in range(max(r.u30() - 1, 0)): k = r.u8(); nss.append((k, strs[r.u30()]))
    nssets = [None]
    for _ in range(max(r.u30() - 1, 0)): nssets.append([r.u30() for _ in range(r.u30())])
    mns = [None]; parse.mn_ns = {}
    for _ in range(max(r.u30() - 1, 0)):
        k = r.u8()
        if k in (7, 13): ns = r.u30(); nm = r.u30(); mns.append(strs[nm]); parse.mn_ns[len(mns) - 1] = nss[ns]
        elif k in (15, 16): mns.append(strs[r.u30()])
        elif k in (17, 18): mns.append('<rtqlate>')
        elif k in (9, 14): nm = r.u30(); r.u30(); mns.append(strs[nm])
        elif k in (27, 28): r.u30(); mns.append('<late>')
        elif k == 29: q = r.u30(); ps = [r.u30() for _ in range(r.u30())]; mns.append('Vector')
        else: raise SystemExit('mn kind %d' % k)
    methods = []
    for _ in range(r.u30()):
        pc = r.u30(); rt = r.u30(); pt = [r.u30() for _ in range(pc)]; nm = r.u30(); fpos = r.p; fl = r.u8()
        if fl & 8: [ (r.u30(), r.u8()) for _ in range(r.u30()) ]
        if fl & 0x80: [r.u30() for _ in range(pc)]
        methods.append({'name': strs[nm], 'flags': fl, 'fpos': fpos, 'ret': mns[rt], 'params': [mns[t] for t in pt]})
    for _ in range(r.u30()):
        r.u30()
        for _ in range(r.u30()): r.u30(); r.u30()
    tmn = parse.trait_mn = {}   # trait name -> its multiname index (last one seen; see cmabc in lcabc.py)
    def traits():
        out = []; parse.last_tmn = {}
        for _ in range(r.u30()):
            mi = r.u30(); nm = mns[mi]; tmn[nm] = mi; parse.last_tmn[nm] = mi; kb = r.u8(); k = kb & 15
            if k in (0, 6): r.u30(); r.u30(); vi = r.u30(); (r.u8() if vi else 0); out.append((nm, 'slot', None))
            elif k in (1, 2, 3): r.u30(); m = r.u30(); out.append((nm, ['', 'method', 'getter', 'setter'][k], m))
            elif k == 4: r.u30(); r.u30(); out.append((nm, 'class', None))
            elif k == 5: r.u30(); m = r.u30(); out.append((nm, 'function', m))
            if kb & 0x40: [r.u30() for _ in range(r.u30())]
        return out
    inst = []
    nc = r.u30()
    for _ in range(nc):
        ci = r.u30(); nm = mns[ci]; tmn[nm] = ci; sup = mns[r.u30()]; fl = r.u8()
        if fl & 8: r.u30()
        [r.u30() for _ in range(r.u30())]
        iinit = r.u30(); tr = traits(); inst.append({'name': nm, 'super': sup, 'iinit': iinit, 'traits': tr, 'tmn': parse.last_tmn, 'cmn': ci})
    for i in range(nc):
        inst[i]['cinit'] = r.u30(); inst[i]['ctraits'] = traits()
    for _ in range(r.u30()): r.u30(); traits()
    bodies = {}; spans = {}; parse.headers = {}; bstart = r.p; nb = r.u30(); bfirst = r.p
    for _ in range(nb):
        b0 = r.p; m = r.u30(); hdr = (r.u30(), r.u30(), r.u30(), r.u30()); n = r.u30(); cpos = r.p; code = r.b[r.p:r.p+n]; r.p += n
        parse.headers[m] = hdr
        for _ in range(r.u30()): [r.u30() for _ in range(5)]
        traits(); bodies[m] = code; spans[m] = (b0, r.p, cpos)
    parse.layout = {'bstart': bstart, 'bfirst': bfirst, 'end': r.p, 'spans': spans}
    return strs, mns, methods, inst, bodies

if __name__ == '__main__':
    b = ir_bytes(sys.argv[1], sys.argv[2])
    strs, mns, methods, inst, bodies = parse(b)
    if len(sys.argv) < 4:
        for c in inst: print(c['name'], 'extends', c['super'])
        sys.exit()
    for c in inst:
        if c['name'] != sys.argv[3]: continue
        print('class', c['name'], 'extends', c['super'], 'iinit', c['iinit'], 'native' if methods[c['iinit']]['flags'] & 0x20 else '')
        for nm, k, m in c['traits'] + [('static ' + t[0], t[1], t[2]) for t in c['ctraits']]:
            if m is None: print('  ', k, nm); continue
            nat = methods[m]['flags'] & 0x20
            body = bodies.get(m)
            print('  ', k, nm, '#%d' % m, 'NATIVE' if nat else ('body %d bytes: %s' % (len(body), body[:48].hex()) if body is not None else 'no body'))
