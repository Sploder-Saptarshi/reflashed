# apidiff.py: compare the built-in ActionScript 3 API (the classes, functions and constants the player defines) of
# two players: AIR's (its builtin and avmglue ABC, from the IR of AvmCore / PlayerAvmCore) and Flash Player 35's (the
# same two ABC blocks, from the Mach-O debug player). Prints what web content would see differently.
#   python3 -I apidiff.py <AbcData.ll> <PlayerAvmCore.ll> <fp35 binary> [--swf N | --api N] [--json out.json]
#   python3 -I apidiff.py --plan <AbcData.ll> <PlayerAvmCore.ll> <fp35 binary>: airapi.py's tables
# Versioned names: avmplus marks a name with the API versions that see it by a private-use character (U+E000 + n)
# at the end of its namespace URI; --swf picks the SWF version of the web movie (Flash Player's API version for it).
import json, re, struct, sys
sys.path.insert(0, __import__('os').path.dirname(__file__))
from abcdump import ir_bytes, R

KIND = {0: 'slot', 1: 'method', 2: 'getter', 3: 'setter', 4: 'class', 5: 'function', 6: 'const'}
NSK = {8: 'ns', 22: 'pub', 23: 'pkgint', 24: 'prot', 25: 'expl', 26: 'sprot', 5: 'priv'}

def macho_bytes(path, sym_data, sym_len):
    b = open(path, 'rb').read()
    magic, cpu, sub, ft, ncmds, sz, fl, _ = struct.unpack_from('<8I', b, 0)
    assert magic == 0xfeedfacf, 'not a 64-bit Mach-O'
    p = 32; segs = []; symoff = nsyms = stroff = 0
    for _ in range(ncmds):
        cmd, csz = struct.unpack_from('<2I', b, p)
        if cmd == 0x19:
            name = b[p+8:p+24].rstrip(b'\0'); vm, vs, fo, fs = struct.unpack_from('<4Q', b, p + 24); segs.append((vm, vs, fo, fs))
        elif cmd == 2:
            symoff, nsyms, stroff, strsize = struct.unpack_from('<4I', b, p + 8)
        p += csz
    addr = {}
    for i in range(nsyms):
        sx, ty, sect, desc, val = struct.unpack_from('<IBBhQ', b, symoff + 16 * i)
        e = b.index(b'\0', stroff + sx); n = b[stroff + sx:e].decode('latin-1')
        if n in (sym_data, sym_len) and not ty & 0xe0 and (ty & 0x0e) == 0x0e: addr[n] = val
    def at(a, n):
        for vm, vs, fo, fs in segs:
            if vm <= a < vm + vs: return b[fo + a - vm:fo + a - vm + n]
        raise SystemExit('address %x not in a segment' % a)
    ln = struct.unpack('<I', at(addr[sym_len], 4))[0]
    return at(addr[sym_data], ln)

def ver_of(uri):
    """(uri without its version marker, versions or None)"""
    vs = []
    while uri and 0xe000 <= ord(uri[-1]) <= 0xf8ff: vs.append(ord(uri[-1]) - 0xe000); uri = uri[:-1]
    return uri, (sorted(vs) if vs else None)

def parse_api(b):
    r = R(b); r.u16(); r.u16()
    ints = [0] + [r.s32() for _ in range(max(r.u30() - 1, 0))]
    uints = [0] + [r.u30() for _ in range(max(r.u30() - 1, 0))]
    dbls = [0] + [r.d() for _ in range(max(r.u30() - 1, 0))]
    strs = [None]
    for _ in range(max(r.u30() - 1, 0)):
        n = r.u30(); strs.append(r.b[r.p:r.p+n].decode('utf-8', 'surrogatepass')); r.p += n
    nss = [None]
    for _ in range(max(r.u30() - 1, 0)): k = r.u8(); nss.append((k, strs[r.u30()] or ''))
    nssets = [None]
    for _ in range(max(r.u30() - 1, 0)): nssets.append([r.u30() for _ in range(r.u30())])
    mns = [None]
    for _ in range(max(r.u30() - 1, 0)):
        k = r.u8()
        if k in (7, 13): ns = r.u30(); nm = r.u30(); mns.append(('q', nss[ns], strs[nm]))
        elif k in (15, 16): mns.append(('rtq', None, strs[r.u30()]))
        elif k in (17, 18): mns.append(('rtql', None, None))
        elif k in (9, 14): nm = r.u30(); s = r.u30(); mns.append(('m', [nss[i] for i in nssets[s]], strs[nm]))
        elif k in (27, 28): s = r.u30(); mns.append(('ml', [nss[i] for i in nssets[s]], None))
        elif k == 29: q = r.u30(); ps = [r.u30() for _ in range(r.u30())]; mns.append(('vec', q, ps))
        else: raise SystemExit('mn kind %d' % k)
    def tname(i):
        if not i: return '*'
        m = mns[i]
        if m[0] == 'q':
            uri, _ = ver_of(m[1][1]); return (uri + '::' if uri else '') + m[2]
        if m[0] == 'vec': return tname(m[1]) + '.<' + ','.join(tname(x) for x in m[2]) + '>'
        return m[2] or '?'
    def cval(kind, idx):
        if kind == 3: return ints[idx]
        if kind == 4: return uints[idx]
        if kind == 6: return dbls[idx]
        if kind == 1: return repr(strs[idx])
        return {0xc: 'undefined', 0xa: 'false', 0xb: 'true', 0x0: 'undefined'}.get(kind, 'ns' if kind in NSK else kind)
    methods = []
    for _ in range(r.u30()):
        pc = r.u30(); rt = r.u30(); pt = [r.u30() for _ in range(pc)]; nm = r.u30(); fl = r.u8(); opts = []
        if fl & 8: opts = [cval(*reversed((r.u30(), r.u8()))) for _ in range(r.u30())]
        if fl & 0x80: [r.u30() for _ in range(pc)]
        ps = [tname(t) for t in pt]
        for i, o in enumerate(opts): ps[pc - len(opts) + i] += '=' + str(o)
        if fl & 4: ps.append('...rest')
        methods.append('(%s):%s' % (','.join(ps), tname(rt)))
    for _ in range(r.u30()):
        r.u30()
        for _ in range(r.u30()): r.u30(); r.u30()
    def traits():
        out = []
        for _ in range(r.u30()):
            mi = r.u30(); kb = r.u8(); k = kb & 15; att = kb >> 4; m = mns[mi]
            nsk, uri = m[1] if m[0] == 'q' else m[1][0]; uri, vers = ver_of(uri)
            ent = {'name': m[2], 'nsk': NSK.get(nsk, nsk), 'uri': uri, 'vers': vers, 'kind': KIND[k],
                   'final': bool(att & 1), 'override': bool(att & 2)}
            if k in (0, 6):
                r.u30(); ti = r.u30(); vi = r.u30(); vk = r.u8() if vi else 0
                ent['sig'] = tname(ti) + ('=' + str(cval(vk, vi)) if vi else '')
            elif k in (1, 2, 3): r.u30(); ent['sig'] = methods[r.u30()]
            elif k == 4: r.u30(); ent['cls'] = r.u30()
            elif k == 5: r.u30(); ent['sig'] = methods[r.u30()]
            if kb & 0x40: [r.u30() for _ in range(r.u30())]
            out.append(ent)
        return out
    inst = []
    for _ in range(r.u30()):
        m = mns[r.u30()]; uri, vers = ver_of((m[1] if m[0] == 'q' else m[1][0])[1])
        sup = r.u30(); fl = r.u8()
        if fl & 8: r.u30()
        ifs = [tname(i) for i in [r.u30() for _ in range(r.u30())]]
        ii = r.u30(); tr = traits()
        inst.append({'pkg': uri, 'name': m[2], 'vers': vers, 'super': tname(sup), 'sealed': bool(fl & 1), 'final': bool(fl & 2),
                     'interface': bool(fl & 4), 'ifaces': sorted(ifs), 'ctor': methods[ii], 'traits': tr})
    for c in inst: r.u30(); c['static'] = traits()
    scripts = []
    for _ in range(r.u30()): r.u30(); scripts.extend(traits())
    return inst, scripts

def api_view(inst, scripts, api):
    """name -> description of everything a web movie at FP-series API version `api` sees (None: no filtering).
    A marker is 660 + an ApiVersion; the FP series is 0 (VM_ALLVERSIONS, in both), 2, 5, 7, 10 and the even versions
    from 12 (kApiVersionSeriesMembership), and a name is seen by versions from its own on. AIR-only versions become
    VM_INTERNAL in the FP series: never seen."""
    def fp(v): return v in (0, 2, 5, 7, 10) or (v >= 12 and v % 2 == 0)
    def sees(vs):
        if api is None or vs is None: return True
        return any(fp(v) and v <= api for v in (x - 660 for x in vs))
    out = {}
    for t in scripts:
        if not sees(t['vers']) or t['nsk'] not in ('pub', 'ns'): continue
        q = (t['uri'] + '.' if t['uri'] else '') + t['name']
        if t['kind'] == 'class':
            c = inst[t['cls']]
            mem = {}
            for side, tr in (('', c['traits']), ('static ', c['static'])):
                for m in tr:
                    if not sees(m['vers']) or m['nsk'] in ('priv',): continue
                    ns = '' if m['nsk'] == 'pub' else ('%s(%s) ' % (m['nsk'], m['uri']) if m['nsk'] == 'ns' else m['nsk'] + ' ')
                    key = side + ns + m['name'] + ('' if m['kind'] not in ('getter', 'setter') else ' ' + m['kind'])
                    mem[key] = ('final ' if m['final'] else '') + ('override ' if m['override'] else '') + \
                               (m['kind'] if m['kind'] not in ('getter', 'setter') else '') + ' ' + m.get('sig', '')
            out[q] = {'kind': 'interface' if c['interface'] else 'class', 'super': c['super'], 'ifaces': c['ifaces'],
                      'final': c['final'], 'sealed': c['sealed'], 'ctor': c['ctor'], 'members': mem}
        else:
            out[q] = {'kind': t['kind'], 'sig': t.get('sig', '')}
    return out

def plan(core_ll, pac_ll, fp):
    """The namespace version each avmglue name should have so that a web movie sees what Flash Player 35 shows it:
    {(package, class): marker} and {(package, class, 'i'|'s', name, kind): marker}. A name Flash Player lacks gets
    AIR_1_0 (661, never seen in the FP series); one it versions differently gets Flash Player's marker, unless that
    is newer than AIR 32's VM knows (> 735). An override is hidden only with its base; the ContextMenu family (lcabc.py rewires it) and its bases NativeMenu and NativeMenuItem are left alone."""
    def fpv(v): return v in (0, 2, 5, 7, 10) or (v >= 12 and v % 2 == 0)
    def vis(vs): return vs is None or any(fpv(v - 660) for v in vs)
    def load(b):
        inst, sc = parse_api(b); top = {}; cls = {}
        for t in sc:
            if t['nsk'] != 'pub': continue
            q = (t['uri'], t['name']); top[q] = t['vers']
            if t['kind'] == 'class':
                c = inst[t['cls']]; mem = {}
                for side, tr in (('i', c['traits']), ('s', c['static'])):
                    for m in tr:
                        if m['nsk'] == 'pub' and m['uri'] == '': mem[(side, m['name'], m['kind'])] = (m['vers'], m['override'])
                cls[q] = mem
        return top, cls
    ft, fc = {}, {}
    for nm in ('builtin', 'avmglue'):
        t, c = load(macho_bytes(fp, '__ZN7avmplus8NativeID16%s_abc_dataE' % nm, '__ZN7avmplus8NativeID18%s_abc_lengthE' % nm)); ft.update(t); fc.update(c)
    at, ac = load(ir_bytes(pac_ll, '_ZN7avmplus8NativeID16avmglue_abc_dataE'))
    skip = {('flash.ui', 'ContextMenu'), ('flash.ui', 'ContextMenuItem'), ('flash.ui', 'ContextMenuBuiltInItems'),
            ('flash.display', 'NativeMenu'), ('flash.display', 'NativeMenuItem')}   # ContextMenu's bases: renaming them breaks its overrides
    def want(av, fv):
        if fv is None: return 661 if vis(av) else None
        f = (fv or [660])[0]
        if f > 735 or (av or [660]) == (fv or [660]) or not (vis(av) or vis(fv)): return None
        return f
    classes = {}; members = {}
    for q, av in at.items():
        if q in skip: continue
        w = want(av, ft[q] if q in ft else None)
        if w: classes[q] = w
    for q, mem in ac.items():
        if q not in fc or q in skip: continue
        for k, (av, ov) in mem.items():
            if ov and k not in fc[q]: continue
            w = want(av, fc[q][k][0] if k in fc[q] else None)
            if w: members[q + k] = w
    return classes, members

def main():
    a = sys.argv[1:]; api = None; jout = None
    if '--api' in a: i = a.index('--api'); api = int(a[i + 1]); del a[i:i + 2]
    if '--swf' in a: i = a.index('--swf'); n = int(a[i + 1]); del a[i:i + 2]; api = 0 if n <= 9 else 7 if n == 10 else 10 if n == 11 else 2 * n - 12
    if '--json' in a: i = a.index('--json'); jout = a[i + 1]; del a[i:i + 2]
    if a and a[0] == '--plan':
        c, m = plan(*a[1:4])
        print('CLASSES = {'); [print('    %r: %d,' % (k, v)) for k, v in sorted(c.items())]; print('}')
        print('MEMBERS = {'); [print('    %r: %d,' % (k, v)) for k, v in sorted(m.items())]; print('}')
        return
    core_ll, pac_ll, fp = a
    air = {}; fp35 = {}
    for nm, b in (('builtin', ir_bytes(core_ll, '_ZN7avmplus8NativeID16builtin_abc_dataE')),
                  ('avmglue', ir_bytes(pac_ll, '_ZN7avmplus8NativeID16avmglue_abc_dataE'))):
        air.update(api_view(*parse_api(b), api))
    for nm in ('builtin', 'avmglue'):
        b = macho_bytes(fp, '__ZN7avmplus8NativeID16%s_abc_dataE' % nm, '__ZN7avmplus8NativeID18%s_abc_lengthE' % nm)
        fp35.update(api_view(*parse_api(b), api))
    if jout: json.dump({'air': air, 'fp35': fp35}, open(jout, 'w'), indent=1, sort_keys=True)
    only_air = sorted(set(air) - set(fp35)); only_fp = sorted(set(fp35) - set(air))
    print('== %d names only in AIR' % len(only_air)); [print('  +', n, air[n]['kind']) for n in only_air]
    print('== %d names only in Flash Player 35' % len(only_fp)); [print('  -', n, fp35[n]['kind']) for n in only_fp]
    print('== differences in shared names')
    for n in sorted(set(air) & set(fp35)):
        x, y = air[n], fp35[n]
        if x == y: continue
        print(' ', n)
        for k in ('kind', 'super', 'ifaces', 'final', 'sealed', 'ctor', 'sig'):
            if x.get(k) != y.get(k): print('     %s: AIR %s | FP %s' % (k, x.get(k), y.get(k)))
        if 'members' in x:
            xm, ym = x['members'], y['members']
            for m in sorted(set(xm) | set(ym)):
                if xm.get(m) != ym.get(m): print('     %-40s AIR %s | FP %s' % (m, xm.get(m), ym.get(m)))

if __name__ == '__main__':
    main()
