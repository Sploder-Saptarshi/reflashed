# find_fields.py <FP35 Debugger arm64 disassembly> <AIR layout dir (LayoutDump output)> <out.json>
# Flash Player 35's Debugger build is unoptimized: arguments are spilled to stack slots on entry and reloaded at
# every use, and even one-line getters are real calls. So a field access is visible as
#   ldr xD, [xS, #off] / str ... / add xD, xS, #off   with xS loaded from a slot that holds a typed argument.
# This walks every function, types registers and stack slots from the demangled parameter types (pointers,
# references and MMgc GCRef<T> of classes AIR also has) and from calls to GCRef<T>'s conversions, and records
# the offsets used on each class. out.json: { function: { "acc": { class: [offsets] }, "calls": [callee, ...] } }
import collections
import json
import os
import re
import subprocess
import sys


def demangle_all(names):
    r = subprocess.run(['c++filt'], input='\n'.join(names), capture_output=True, text=True)
    return r.stdout.split('\n')


def split_args(s):
    out = []
    d = 0
    cur = ''
    for ch in s:
        if ch in '<(':
            d += 1
        elif ch in '>)':
            d -= 1
        if ch == ',' and d == 0:
            out.append(cur.strip())
            cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def parse_sig(dm):
    # 'Ns::Class::method(args) const' -> (qualified class or None, [arg type strings])
    d = 0
    i = len(dm) - 1
    while i >= 0:
        if dm[i] == ')':
            d += 1
        elif dm[i] == '(':
            d -= 1
            if d == 0:
                break
        i -= 1
    if i < 0:
        return None, []
    name, args = dm[:i], dm[i + 1 : dm.rfind(')')]
    k = name.rfind('::')
    cls = name[:k] if k > 0 else None
    return cls, ([] if args in ('', 'void') else split_args(args))


def class_of(t, known):
    t = t.strip()
    m = re.match(r'^MMgc::GCAPI::GCRef<(.+)>$', t)
    if m:
        t = m.group(1) + '*'
    if not (t.endswith('*') or t.endswith('&')):
        return None
    t = re.sub(r'\bconst\b', '', t.rstrip('*&')).strip()
    if t.endswith('*'):
        return None
    for p in ('class.', 'struct.'):
        if p + t in known:
            return p + t
    return None


FLOATY = re.compile(r'^(float|double|long double)$')
MEM = re.compile(
    r'^(ldr|ldur|ldrb|ldurb|ldrh|ldurh|ldrsb|ldursb|ldrsh|ldursh|ldrsw|ldursw|str|stur|strb|sturb|strh|sturh|ldp|stp)\s+(.*)$'
)


def canon(n):
    return re.sub(r'(\.\d+)+$', '', n)


def split_fields(body):
    out = []
    d = 0
    cur = ''
    for ch in body:
        if ch in '{[<(':
            d += 1
        elif ch in '}]>)':
            d -= 1
        if ch == ',' and d == 0:
            out.append(cur.strip())
            cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


PTR = re.compile(r'^%"?([^"*]+)"?\*$')


def load_types(tdir, layout):
    # return struct of functions (typed-pointer IR), and per struct: armv7 offset -> pointee struct of a pointer
    # field / struct type of an embedded member (GCMember-like wrappers around one pointer count as that pointer)
    ret = {}
    defs = {}
    for f in os.listdir(tdir):
        for l in open(os.path.join(tdir, f), encoding='latin-1'):
            if l.startswith('define') or l.startswith('declare'):
                m = re.match(
                    r'^(?:define|declare)\s+(?:[a-z_]+\s+)*(%"[^"]+"\*|%[\w.:]+\*)\s+@"?([^"( ]+)"?\(', l
                )
                if m:
                    pm = PTR.match(m.group(1))
                    if pm:
                        ret.setdefault(m.group(2), canon(pm.group(1)))
            elif ' = type ' in l:
                n, body = l.split(' = type ', 1)
                n = canon(n.strip().lstrip('%').strip('"'))
                body = body.strip()
                if body.startswith('<{'):
                    body = body[2:-2]
                elif body.startswith('{'):
                    body = body[1:-1]
                else:
                    continue
                defs.setdefault(n, split_fields(body))

    def ptr_of(t, depth=0):
        m = PTR.match(t)
        if m:
            return ('ptr', canon(m.group(1)))
        if t.startswith('%') and depth < 4:
            n = canon(t.lstrip('%').strip('"'))
            fs = defs.get(n)
            if fs and len(fs) == 1:
                r = ptr_of(fs[0], depth + 1)
                if r:
                    return r
            return ('emb', n)
        return None

    fields = collections.defaultdict(dict)
    for f in os.listdir(os.path.join(layout, 'armv7')):
        cur = None
        for l in open(os.path.join(layout, 'armv7', f)):
            if l.startswith('S '):
                cur = canon(l[2:].rsplit(' ', 4)[0])
                continue
            if l.startswith('F ') and cur in defs:
                p = l.split(' ', 4)
                idx, off = int(p[1]), int(p[2])
                fs = defs[cur]
                if idx < len(fs) and off not in fields[cur]:
                    r = ptr_of(fs[idx])
                    if r:
                        fields[cur][off] = r
    return ret, fields


def main():
    dis, mapf, outf = sys.argv[1:4]
    ret, fields, fmap = {}, {}, {}
    if '--types' in sys.argv:
        ret, fields = load_types(sys.argv[sys.argv.index('--types') + 1], mapf)
    if '--fieldmap' in sys.argv:
        fmap = json.load(open(sys.argv[sys.argv.index('--fieldmap') + 1]))

    def field_type(c, off):
        e = fmap.get(c, {}).get(str(off))
        if not e:
            return None
        return fields.get(c, {}).get(e[0])

    known = (
        set()
    )  # every struct name in AIR's armv7 layout dumps (<layout dir>/armv7/*.txt), ".N" suffixes dropped
    import os

    for f in os.listdir(os.path.join(mapf, 'armv7')):
        for l in open(os.path.join(mapf, 'armv7', f)):
            if l.startswith('S '):
                known.add(re.sub(r'(\.\d+)+$', '', l[2:].rsplit(' ', 4)[0]))
    funcs = collections.OrderedDict()
    cur = None
    for l in open(dis):
        if l.endswith(':\n') and not l.startswith(' ') and not l[0].isdigit():
            n = l[:-2]
            cur = n[1:] if n.startswith('_') else n
            funcs[cur] = []
            continue
        if cur is None:
            continue
        p = l.split('\t')
        if len(p) >= 3:
            funcs[cur].append((p[1].strip(), p[2].strip().split(' ;')[0]))
    names = list(funcs)
    dms = demangle_all(names)
    out = {}
    convs = {}  # callee -> class it returns, for 'operator Foo*()' and GCRef/GCMember 'operator->()'
    for n, dm in zip(names, dms):
        m = re.search(r'::operator ([\w:<>, ]+?)\s*\*\(\) const$', dm) or re.search(
            r'GC(?:Ref|Member)<([\w:]+)>::operator->\(\) const$', dm
        )
        if m:
            c = class_of(m.group(1).strip() + '*', known)
            if c:
                convs[n] = canon(c)
    for n, dm in zip(names, dms):
        cls, args = parse_sig(dm)
        regs = {}
        slots = {}
        fp_sp = None
        ai = 0
        if cls:  # a method of a class AIR has: x0 is this (static methods give noise that fieldmatch's voting drops)
            c = class_of(cls + '*', known)
            if c:
                regs['x0'] = c
            ai = 1
        for a in args:
            if ai > 7:
                break
            if FLOATY.match(a.strip()):
                continue
            c = class_of(a, known)
            if c:
                regs['x%d' % ai] = c
            ai += 1
        acc = collections.defaultdict(set)
        calls = []

        def R(r):
            return 'x' + r[1:] if r[0] in 'wx' and r[1:].isdigit() else r

        def slot(base, off):
            if base == 'sp':
                return ('sp', off)
            if base == 'x29' and fp_sp is not None:
                return ('sp', off + fp_sp)
            return (base, off)

        for op, a in funcs[n]:
            if op == 'add' and a.startswith('x29, sp, #'):
                try:
                    fp_sp = int(a.split('#')[1].split(',')[0], 0)
                except ValueError:
                    pass
                continue
            if op == 'mov':
                d, s = [x.strip() for x in a.split(',')[:2]]
                if R(s) in regs and d.startswith('x'):
                    regs[R(d)] = regs[R(s)]
                else:
                    regs.pop(R(d), None)
                continue
            if op in ('add', 'sub'):
                ps = [x.strip() for x in a.split(',')]
                if (
                    len(ps) >= 3
                    and ps[2].startswith('#')
                    and op == 'add'
                    and R(ps[1]) in regs
                    and ps[1] not in ('sp', 'x29')
                ):
                    try:
                        off = int(ps[2][1:], 0)
                    except ValueError:
                        off = None
                    if off is not None:
                        if len(ps) > 3 and 'lsl #12' in ps[3]:
                            off <<= 12
                        c0 = regs[R(ps[1])]
                        acc[c0].add(off)
                        ft = field_type(c0, off)
                        if ft and ft[0] == 'emb':
                            regs[R(ps[0])] = ft[1]
                            continue
                regs.pop(R(ps[0]), None)
                continue
            m = MEM.match(op + ' ' + a)
            if m:
                ins, rest = m.group(1), m.group(2)
                mm = re.search(r'\[(\w+)(?:,\s*#(-?(?:0x)?[0-9a-fA-F]+))?\]', rest)
                if not mm:
                    continue
                base, off = mm.group(1), int(mm.group(2), 0) if mm.group(2) else 0
                rlist = [x.strip() for x in rest[: rest.index('[')].rstrip(', ').split(',')]
                if base in ('sp', 'x29'):
                    s = slot(base, off)
                    if ins.startswith('st'):
                        for k, r in enumerate(rlist):
                            sk = (s[0], s[1] + 8 * k)
                            if r.startswith('x') and R(r) in regs:
                                slots[sk] = regs[R(r)]
                            else:
                                slots.pop(sk, None)
                    else:
                        for k, r in enumerate(rlist):
                            sk = (s[0], s[1] + 8 * k)
                            if r.startswith('x') and sk in slots:
                                regs[R(r)] = slots[sk]
                            else:
                                regs.pop(R(r), None)
                    continue
                bt = regs.get(R(base))
                if bt:
                    acc[bt].add(off)
                if ins.startswith('ld'):
                    for r in rlist:
                        regs.pop(R(r), None)
                    ft = field_type(bt, off) if bt else None
                    if ft and ft[0] == 'ptr' and len(rlist) == 1 and rlist[0].startswith('x'):
                        regs[R(rlist[0])] = ft[1]
                continue
            if op == 'bl':
                t = a.split()[0]
                t = t[1:] if t.startswith('_') else t
                calls.append(t)
                for k in range(19):
                    regs.pop('x%d' % k, None)
                rt = ret.get(t) or convs.get(t)
                if rt:
                    regs['x0'] = rt
                continue
            if op not in ('b', 'cbz', 'cbnz', 'tbz', 'tbnz', 'ret', 'cmp', 'b.eq', 'b.ne') and a:
                d = a.split(',')[0].strip()
                if d and d[0] in 'wx':
                    regs.pop(R(d), None)
        if acc or calls:
            out[n] = {'acc': {k: sorted(v) for k, v in acc.items()}, 'calls': calls}
    json.dump(out, open(outf, 'w'))
    print('functions', len(funcs), 'with typed accesses', sum(1 for v in out.values() if v['acc']))


if __name__ == '__main__':
    main()
