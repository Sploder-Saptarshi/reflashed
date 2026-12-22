# abcedit.py: an ABC file as a Python object that can be changed and written back (tools/air/airstubs.py uses it on AIR's
# player classes). Indices never move: pools, methods and bodies only grow at their ends. Parsing then writing an
# unchanged file gives the same bytes.
#   python3 -I abcedit.py <file.abc | module.ll global> <Class>[.member] ...   lists members with their code
import re, struct, sys

def u30(v):
    out = bytearray()
    while True:
        c = v & 0x7f; v >>= 7
        out.append(c | (0x80 if v else 0))
        if not v: return bytes(out)
def s24(v): return struct.pack('<i', v)[:3]

# opcode: (name, operand kinds) - m multiname, i int, u uint, d double, s string, n namespace, f method, c class, 3 s24, b byte, v u30
OPS = {}
for l in '''01 bkpt|02 nop|03 throw|04 getsuper m|05 setsuper m|06 dxns s|07 dxnslate|08 kill v|09 label|0c ifnlt 3|0d ifnle 3|0e ifngt 3|0f ifnge 3|10 jump 3|11 iftrue 3|12 iffalse 3|13 ifeq 3|14 ifne 3|15 iflt 3|16 ifle 3|17 ifgt 3|18 ifge 3|19 ifstricteq 3|1a ifstrictne 3|1b lookupswitch L|1c pushwith|1d popscope|1e nextname|1f hasnext|20 pushnull|21 pushundefined|23 nextvalue|24 pushbyte b|25 pushshort v|26 pushtrue|27 pushfalse|28 pushnan|29 pop|2a dup|2b swap|2c pushstring s|2d pushint i|2e pushuint u|2f pushdouble d|30 pushscope|31 pushnamespace n|32 hasnext2 vv|40 newfunction f|41 call v|42 construct v|43 callmethod vv|44 callstatic fv|45 callsuper mv|46 callproperty mv|47 returnvoid|48 returnvalue|49 constructsuper v|4a constructprop mv|4c callproplex mv|4e callsupervoid mv|4f callpropvoid mv|53 applytype v|55 newobject v|56 newarray v|57 newactivation|58 newclass c|59 getdescendants m|5a newcatch v|5d findpropstrict m|5e findproperty m|60 getlex m|61 setproperty m|62 getlocal v|63 setlocal v|64 getglobalscope|65 getscopeobject v|66 getproperty m|68 initproperty m|6a deleteproperty m|6c getslot v|6d setslot v|70 convert_s|71 esc_xelem|72 esc_xattr|73 convert_i|74 convert_u|75 convert_d|76 convert_b|77 convert_o|78 checkfilter|80 coerce m|82 coerce_a|85 coerce_s|86 astype m|87 astypelate|90 negate|91 increment|92 inclocal v|93 decrement|94 declocal v|95 typeof|96 not|97 bitnot|a0 add|a1 subtract|a2 multiply|a3 divide|a4 modulo|a5 lshift|a6 rshift|a7 urshift|a8 bitand|a9 bitor|aa bitxor|ab equals|ac strictequals|ad lessthan|ae lessequals|af greaterthan|b0 greaterequals|b1 instanceof|b2 istype m|b3 istypelate|b4 in|c0 increment_i|c1 decrement_i|c2 inclocal_i v|c3 declocal_i v|c4 negate_i|c5 add_i|c6 subtract_i|c7 multiply_i|d0 getlocal0|d1 getlocal1|d2 getlocal2|d3 getlocal3|d4 setlocal0|d5 setlocal1|d6 setlocal2|d7 setlocal3|ef debug D|f0 debugline v|f1 debugfile s'''.split('|'):
    p = l.split(); OPS[int(p[0], 16)] = (p[1], p[2] if len(p) > 2 else '')
BYNAME = {v[0]: (k, v[1]) for k, v in OPS.items()}

class R:
    def __init__(s, b, p=0): s.b = b; s.p = p
    def u8(s): v = s.b[s.p]; s.p += 1; return v
    def u30(s):
        v = 0; sh = 0
        while True:
            c = s.u8(); v |= (c & 0x7f) << sh; sh += 7
            if not c & 0x80 or sh >= 35: return v
    def raw(s, n): v = bytes(s.b[s.p:s.p + n]); s.p += n; return v
    def s24(s): v = struct.unpack('<i', s.raw(3) + b'\0')[0]; return v - (1 << 24) if v & 0x800000 else v

class Trait:   # name: multiname; kind 0 slot 1 method 2 getter 3 setter 4 class 5 function 6 const; attr: the high bits; a, b: its two numbers
    def __init__(s, name, kind, a, b, vi=0, vk=0, attr=0, meta=None): s.name = name; s.kind = kind; s.a = a; s.b = b; s.vi = vi; s.vk = vk; s.attr = attr; s.meta = meta
    def bytes(s):
        o = u30(s.name) + bytes([s.kind | s.attr]) + u30(s.a) + u30(s.b)
        if s.kind in (0, 6): o += u30(s.vi) + (bytes([s.vk]) if s.vi else b'')
        if s.attr & 0x40: o += u30(len(s.meta)) + b''.join(map(u30, s.meta))
        return o
class Method:
    def __init__(s, ret=0, params=(), name=0, flags=0, opts=(), pnames=None): s.ret = ret; s.params = list(params); s.name = name; s.flags = flags; s.opts = list(opts); s.pnames = pnames
    def bytes(s):
        o = u30(len(s.params)) + u30(s.ret) + b''.join(map(u30, s.params)) + u30(s.name) + bytes([s.flags])
        if s.flags & 8: o += u30(len(s.opts)) + b''.join(u30(v) + bytes([k]) for v, k in s.opts)
        if s.flags & 0x80: o += b''.join(map(u30, s.pnames))
        return o
class Body:
    def __init__(s, method, stack, local, init, maxs, code, exc=(), traits=()): s.method = method; s.stack = stack; s.local = local; s.init = init; s.maxs = maxs; s.code = code; s.exc = list(exc); s.traits = list(traits)
    def bytes(s): return b''.join(map(u30, (s.method, s.stack, s.local, s.init, s.maxs, len(s.code)))) + s.code + u30(len(s.exc)) + b''.join(b''.join(map(u30, e)) for e in s.exc) + tr_bytes(s.traits)
def tr_bytes(ts): return u30(len(ts)) + b''.join(t.bytes() for t in ts)

class Abc:
    def __init__(a, b):
        r = R(b); a.ver = r.raw(4)
        def pool(f): n = r.u30(); return n, [None] + [f() for _ in range(max(n - 1, 0))]
        n, a.ints = pool(r.u30); n, a.uints = pool(r.u30); n, a.doubles = pool(lambda: r.raw(8))
        n, a.strings = pool(lambda: r.raw(r.u30()).decode('utf-8', 'surrogatepass'))
        n, a.nss = pool(lambda: (r.u8(), r.u30())); n, a.nssets = pool(lambda: [r.u30() for _ in range(r.u30())])
        def mn():
            k = r.u8()
            if k in (7, 13): return (k, r.u30(), r.u30())
            if k in (15, 16): return (k, r.u30())
            if k in (17, 18): return (k,)
            if k in (9, 14): return (k, r.u30(), r.u30())
            if k in (27, 28): return (k, r.u30())
            if k == 29: q = r.u30(); return (k, q, tuple(r.u30() for _ in range(r.u30())))
            raise SystemExit('abcedit: multiname kind %d' % k)
        n, a.mns = pool(mn)
        def meth():
            pc = r.u30(); m = Method(r.u30()); m.params = [r.u30() for _ in range(pc)]; m.name = r.u30(); m.flags = r.u8()
            if m.flags & 8: m.opts = [(r.u30(), r.u8()) for _ in range(r.u30())]
            if m.flags & 0x80: m.pnames = [r.u30() for _ in range(pc)]
            return m
        a.methods = [meth() for _ in range(r.u30())]
        p = r.p
        for _ in range(r.u30()):
            r.u30(); n = r.u30(); [r.u30() for _ in range(2 * n)]
        a.metadata = bytes(b[p:r.p])
        def trait():
            nm = r.u30(); kb = r.u8(); k = kb & 15; t = Trait(nm, k, r.u30(), r.u30(), attr=kb & 0xf0)
            if k in (0, 6): t.vi = r.u30(); t.vk = r.u8() if t.vi else 0
            if kb & 0x40: t.meta = [r.u30() for _ in range(r.u30())]
            return t
        def traits(): return [trait() for _ in range(r.u30())]
        a.classes = []
        class C: pass
        for _ in range(r.u30()):
            c = C(); c.name = r.u30(); c.sup = r.u30(); c.flags = r.u8(); c.pns = r.u30() if c.flags & 8 else 0
            c.ifs = [r.u30() for _ in range(r.u30())]; c.iinit = r.u30(); c.traits = traits(); a.classes.append(c)
        for c in a.classes: c.cinit = r.u30(); c.ctraits = traits()
        a.scripts = [(r.u30(), traits()) for _ in range(r.u30())]
        def body():
            h = [r.u30() for _ in range(5)]; code = r.raw(r.u30()); exc = [tuple(r.u30() for _ in range(5)) for _ in range(r.u30())]
            return Body(*h, code, exc, traits())
        a.bodies = [body() for _ in range(r.u30())]; a.end = r.p
        a.body_of = {x.method: x for x in a.bodies}
    def bytes(a):
        def pool(l, f): return u30(len(l) if len(l) > 1 else 0) + b''.join(f(x) for x in l[1:])
        def st(s): e = s.encode('utf-8', 'surrogatepass'); return u30(len(e)) + e
        def mn(m): return bytes([m[0]]) + (u30(m[1]) + u30(len(m[2])) + b''.join(map(u30, m[2])) if m[0] == 29 else b''.join(map(u30, m[1:])))
        o = [a.ver, pool(a.ints, u30), pool(a.uints, u30), pool(a.doubles, bytes), pool(a.strings, st), pool(a.nss, lambda n: bytes([n[0]]) + u30(n[1])),
             pool(a.nssets, lambda l: u30(len(l)) + b''.join(map(u30, l))), pool(a.mns, mn), u30(len(a.methods)), b''.join(m.bytes() for m in a.methods), a.metadata, u30(len(a.classes))]
        for c in a.classes:
            o += [u30(c.name), u30(c.sup), bytes([c.flags]), u30(c.pns) if c.flags & 8 else b'', u30(len(c.ifs)), b''.join(map(u30, c.ifs)), u30(c.iinit), tr_bytes(c.traits)]
        for c in a.classes: o += [u30(c.cinit), tr_bytes(c.ctraits)]
        o += [u30(len(a.scripts))] + [u30(i) + tr_bytes(t) for i, t in a.scripts]
        o += [u30(len(a.bodies))] + [x.bytes() for x in a.bodies]
        return b''.join(o)
    # ---- names
    def uri(a, ns): k, s = a.nss[ns]; s = a.strings[s] if s else ''; return k, re.sub('[\ue000-\uf8ff]+$', '', s)
    def local(a, i):
        m = a.mns[i]
        if i == 0: return '*'
        if m[0] in (7, 13): return a.strings[m[2]] if m[2] else '*'
        if m[0] in (9, 14, 15, 16): return a.strings[m[1]] if m[1] else '*'
        if m[0] == 29: return a.local(m[1]) + '.<' + ','.join(map(a.local, m[2])) + '>'
        return '[]'
    def show(a, i):
        m = a.mns[i] if i else None; n = a.local(i)
        if not m: return n
        if m[0] in (7, 13): k, u = a.uri(m[1]); return ({5: 'private ', 0x17: 'internal ', 0x18: 'protected ', 0x1a: 'static_protected '}.get(k, '')) + (u + '::' if u else '') + n
        if m[0] == 9: return '{%s}' % n
        return n
    def pkg(a, i):   # package of a class name
        m = a.mns[i]; ns = m[1] if m[0] == 7 else a.nssets[m[2]][0]; return a.uri(ns)[1]
    def cls(a, name):   # "flash.ui.ContextMenu"
        p, _, n = name.rpartition('.')
        c = [c for c in a.classes if a.local(c.name) == n and a.pkg(c.name) == p]
        assert len(c) == 1, ('class', name, len(c)); return c[0]
    def trait(a, c, name, kind, static=False):
        k = ['slot', 'method', 'getter', 'setter', 'class', 'function', 'const'].index(kind)
        t = [t for t in (c.ctraits if static else c.traits) if a.local(t.name) == name and t.kind == k]
        assert len(t) == 1, ('trait', a.local(c.name), name, kind, len(t)); return t[0]
    def add(a, pool, v):
        if v in pool: return pool.index(v)
        pool.append(v); return len(pool) - 1
    def string(a, s): return a.add(a.strings, s)
    def private(a, c, name):   # a new private name of class c
        ns = a.add(a.nss, (5, a.string('air$' + a.local(c.name)))); return a.add(a.mns, (7, ns, a.string(name)))
    # ---- code
    def asm(a, src, names):   # "getlocal0; getproperty @x; pushstring 'a'; iffalse L1; ... L1: returnvoid"; @x: names['x'] (a multiname)
        out = bytearray(); labels = {}; fix = []
        for line in [x.strip() for x in re.split(r'[;\n]', src) if x.strip()]:
            while True:
                m = re.match(r'(\w+):\s*(.*)$', line)
                if not m: break
                labels[m.group(1)] = len(out); line = m.group(2)
            if not line: continue
            p = line.split(None, 1); op, kinds = BYNAME[p[0]]; args = re.findall(r"'[^']*'|\S+", p[1]) if len(p) > 1 else []
            out.append(op); assert len(args) == len(kinds), line
            for k, x in zip(kinds, args):
                if k == 'm': out += u30(names[x[1:]] if x[0] == '@' else int(x))
                elif k == 's': out += u30(a.string(x[1:-1]))
                elif k == '3': fix.append((len(out), x)); out += b'\0\0\0'
                elif k == 'b': out.append(int(x) & 255)
                else: out += u30(int(x))
        for p, l in fix: out[p:p + 3] = s24(labels[l] - p - 3)
        return bytes(out)
    def set_body(a, m, src, names, stack=4, local=None):   # gives method m this code (a native one stops being native)
        code = a.asm(src, names); a.methods[m].flags &= ~0x20; b = a.body_of.get(m); n = 1 + len(a.methods[m].params) if local is None else local
        if a.methods[m].flags & 5: n += 1
        if not b:
            c = [c for c in a.classes if m == c.iinit or any(t.kind in (1, 2, 3) and t.b == m for t in c.traits + c.ctraits)][0]
            # scope depth as the class's constructor has it (instance and static methods of one class differ by less than the slack)
            h = a.body_of[c.iinit]; b = Body(m, stack, n, h.init, h.maxs + 1, code); a.bodies.append(b); a.body_of[m] = b; return b
        b.stack = max(stack, b.stack); b.local = max(n, b.local); b.code = code; b.exc = []; b.traits = []; b.maxs = max(b.maxs, b.init + 2); return b
    def ops(a, m):   # [(offset, name, argument text)] of a method
        return [(int(p[0]), p[1], p[2] if len(p) > 2 else '') for p in (l.split(None, 2) for l in a.dis(a.body_of[m].code))]
    def splice(a, m, p0, p1, src, names):   # the code at offsets p0..p1 becomes src; jumps over it follow
        b = a.body_of[m]; new = a.asm(src, names); old = b.code; d = len(new) - (p1 - p0)
        def moved(p): assert not p0 < p < p1, 'splice: a jump into the replaced code'; return p + d if p >= p1 else p
        out = bytearray(old[:p0] + new + old[p1:]); r = R(old)
        def put(at, base, v): q = at if at < p0 else at + d; out[q:q + 3] = s24(moved(base + v) - moved(base))
        while r.p < len(old):
            q = r.p; kinds = OPS.get(r.u8(), ('', ''))[1]
            for k in kinds:
                if k == '3':
                    at = r.p; v = r.s24()
                    if not p0 <= q < p1: put(at, r.p, v)
                elif k == 'b': r.u8()
                elif k == 'L':
                    at = r.p; tg = [(at, r.s24())]; n = r.u30()
                    for _ in range(n + 1): at = r.p; tg.append((at, r.s24()))
                    if not p0 <= q < p1: [put(x, q, v) for x, v in tg]
                elif k == 'D': r.u8(); r.u30(); r.u8(); r.u30()
                else: r.u30()
        b.code = bytes(out); b.exc = [(moved(e[0]), moved(e[1]), moved(e[2])) + tuple(e[3:]) for e in b.exc]; b.stack += 1
    def dis(a, code):
        r = R(code); out = []
        while r.p < len(code):
            p0 = r.p; op = r.u8(); nm, kinds = OPS.get(op, ('op%02x' % op, '')); ar = []
            for k in kinds:
                if k == '3': v = r.s24(); ar.append('-> %d' % (r.p + v))
                elif k == 'b': v = r.u8(); ar.append(str(v - 256 if v > 127 else v))
                elif k == 'L': d = r.s24(); n = r.u30(); ar.append(' '.join(str(p0 + x) for x in [d] + [r.s24() for _ in range(n + 1)]))
                elif k == 'D': r.u8(); r.u30(); r.u8(); r.u30()
                else:
                    v = r.u30(); ar.append(a.show(v) if k == 'm' else repr(a.strings[v]) if k == 's' else str(struct.unpack('<d', a.doubles[v])[0]) if k == 'd' else str(a.ints[v]) if k == 'i' else str(v))
            out.append('%4d %s %s' % (p0, nm, ', '.join(ar)))
        return out
    def sig(a, m): x = a.methods[m]; return '(%s):%s' % (', '.join(a.show(p) for p in x.params) + (' opt %d' % len(x.opts) if x.opts else ''), a.show(x.ret))

if __name__ == '__main__':
    if sys.argv[1].endswith('.ll'):
        import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import abcdump; raw = bytes(abcdump.ir_bytes(sys.argv[1], sys.argv[2])); want = sys.argv[3:]
    else: raw = open(sys.argv[1], 'rb').read(); want = sys.argv[2:]
    a = Abc(raw); assert a.bytes() == raw[:a.end], 'not the same bytes when written back'
    for w in want:
        cn, _, mem = w.partition('.')
        for c in a.classes:
            if a.local(c.name) != cn: continue
            print('class', a.show(c.name), 'extends', a.show(c.sup))
            ms = [('constructor', c.iinit, '')] + [(a.show(t.name), t.b, s + ['slot', 'method', 'get', 'set', 'class', 'function', 'const'][t.kind] + ' ') for s, tt in (('', c.traits), ('static ', c.ctraits)) for t in tt if t.kind in (1, 2, 3)]
            for nm, m, k in ms:
                if mem and mem not in nm: continue
                print('  %s%s #%d %s%s' % (k, nm, m, a.sig(m), '' if m in a.body_of else ' native'))
                if m in a.body_of: b = a.body_of[m]; print('    stack %d local %d scope %d..%d' % (b.stack, b.local, b.init, b.maxs)); print('\n'.join('      ' + l for l in a.dis(b.code)))
