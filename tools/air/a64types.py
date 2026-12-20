# a64types.py: type inference over Flash Player 35's unoptimized arm64 code (Debugger build), the first stage of
# the AVM1 lifter. Every memory access needs to know what it touches: a field of an AIR class (whose 32-bit
# layout replaces the arm64 one) or the function's own stack frame. Types:
#   ('C', class)  pointer to an object of an AIR class      ('S', off)  address of stack slot sp+off (after prologue)
# Values flow through registers and spill slots; blocks join by intersection; functions return the type x0 has at
# every ret (iterated over the whole set, so getters lifted along with their callers type the callers' values).
# Library use: Prog(dis, closure).infer(seed); stats(). CLI: a64types.py <dis> <closure.txt> <layout dir> <types dir>
#   <fieldmap.json> -> coverage of non-stack memory accesses.
import collections, json, os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fp35fields as F

MEMOPS = {'ldr', 'ldur', 'ldrb', 'ldurb', 'ldrh', 'ldurh', 'ldrsb', 'ldursb', 'ldrsh', 'ldursh', 'ldrsw', 'ldursw',
          'str', 'stur', 'strb', 'sturb', 'strh', 'sturh', 'ldp', 'stp', 'ldpsw', 'ldar', 'stlr'}
BR = {'b', 'b.eq', 'b.ne', 'b.lt', 'b.le', 'b.gt', 'b.ge', 'b.hi', 'b.hs', 'b.lo', 'b.ls', 'b.mi', 'b.pl', 'cbz', 'cbnz', 'tbz', 'tbnz'}

def R(r):
    r = r.strip()
    if r in ('xzr', 'wzr'): return None
    if r[0] in 'wx' and r[1:].isdigit(): return 'x' + r[1:]
    if r in ('sp', 'x29', 'x30', 'fp', 'lr'): return r
    return None

def imm(s):
    s = s.strip().lstrip('#')
    try: return int(s, 0)
    except ValueError: return None

class Func:
    def __init__(s, name, insns): s.name = name; s.insns = insns   # [(addr, op, args)]

class Prog:
    def __init__(s, dis, names):
        s.funcs = {}; cur = None; want = set(names); s.comment = {}
        for l in open(dis):
            if l.endswith(':\n') and not l.startswith(' ') and not l[0].isdigit():
                n = l[:-2]; n = n[1:] if n.startswith('_') else n
                cur = [] if n in want else None
                if cur is not None: s.funcs[n] = Func(n, cur)
                continue
            if cur is None: continue
            p = l.rstrip('\n').split('\t')
            if len(p) >= 2 and p[0].endswith(':'):
                ad = int(p[0][:-1], 16)
                cur.append((ad, p[1].strip(), p[2].split(' ;')[0].strip() if len(p) > 2 else ''))
                if len(p) > 2 and ' ; ' in p[2]: s.comment[ad] = p[2].split(' ; ', 1)[1].strip()
        s.ret = {}; s.learned = {}; s.params_of = lambda t: {}; s.objs = {}; s.vclasses = set()

    def blocks(s, f):
        addrs = [a for a, _, _ in f.insns]; starts = {addrs[0]} if addrs else set(); idx = {a: i for i, a in enumerate(addrs)}
        for i, (a, op, args) in enumerate(f.insns):
            if op in BR or op in ('ret', 'br'):
                t = args.split(',')[-1].strip()
                if t.startswith('0x') and int(t, 16) in idx: starts.add(int(t, 16))
                if i + 1 < len(addrs): starts.add(addrs[i + 1])
        return sorted(starts), idx

    def infer_func(s, f, params, ext_ret, fieldtype):
        """returns (access list [(addr, base type or None, offset, op)], return type)"""
        starts, idx = s.blocks(f)
        if not starts: return [], None
        learned = s.learned.setdefault(f.name, {})
        ins_state = {starts[0]: ({k: v for k, v in params.items()}, dict(learned))}
        origin = {}   # register -> slots holding the same value (reset at block starts)
        work = [starts[0]]; accesses = {}; rets = []; fp_sp = [None]
        sset = set(starts); seen_count = collections.Counter()
        while work:
            b = work.pop(); seen_count[b] += 1
            if seen_count[b] > 40: continue
            regs, slots = (dict(x) for x in ins_state[b]); origin.clear()
            for k, v in learned.items(): slots.setdefault(k, v)
            i = idx[b]
            while i < len(f.insns):
                a, op, args = f.insns[i]
                if i != idx[b] and a in sset:
                    s._flow(ins_state, work, a, regs, slots); break
                s._step(f, a, op, args, regs, slots, accesses, fp_sp, ext_ret, fieldtype, rets, origin, learned)
                if op in ('ret', 'br') or op == 'b':
                    if op == 'b':
                        t = args.strip()
                        if t.startswith('0x') and int(t, 16) in idx: s._flow(ins_state, work, int(t, 16), regs, slots)
                    break
                if op in BR:
                    t = args.split(',')[-1].strip()
                    if t.startswith('0x') and int(t, 16) in idx: s._flow(ins_state, work, int(t, 16), regs, slots)
                i += 1
        rt = set(rets)
        return list(accesses.values()), (rt.pop() if len(rt) == 1 and None not in rt else None)

    def _flow(s, st, work, a, regs, slots):
        if a not in st: st[a] = (dict(regs), dict(slots)); work.append(a); return
        r0, s0 = st[a]
        r1 = {k: v for k, v in r0.items() if regs.get(k) == v}; s1 = {k: v for k, v in s0.items() if slots.get(k) == v}
        if len(r1) != len(r0) or len(s1) != len(s0): st[a] = (r1, s1); work.append(a)

    def _step(s, f, a, op, args, regs, slots, acc, fp_sp, ext_ret, fieldtype, rets, origin=None, learned=None):
        ps = [x.strip() for x in re.split(r',(?![^\[]*\])', args)] if args else []
        def put(r, t, org=None):
            r = R(r) if r else None
            if r is None: return
            if origin is not None:
                if org: origin[r] = set(org)
                else: origin.pop(r, None)
            if t is None: regs.pop(r, None)
            else: regs[r] = t
        def val(r):
            r = R(r)
            if r == 'sp': return ('S', 0)
            if r == 'x29': return ('S', fp_sp[0]) if fp_sp[0] is not None else None
            return regs.get(r)
        if op in MEMOPS:
            m = re.search(r'\[(\w+)(?:,\s*#(-?(?:0x)?[0-9a-fA-F]+))?\](!?)', args)
            post = re.search(r'\],\s*#(-?(?:0x)?[0-9a-fA-F]+)', args)
            if not m: return
            bt = val(m.group(1)); off = int(m.group(2), 0) if m.group(2) else 0
            rl = [x for x in ps if not x.startswith('[') and not x.startswith('#') and ']' not in x]
            if post: off = 0
            width = 8 if rl and rl[0].startswith('x') else 4 if rl and rl[0].startswith('w') else 8
            if op.endswith('b') or op in ('ldrsb', 'ldursb'): width = 1
            elif op.endswith('h') or op in ('ldrsh', 'ldursh'): width = 2
            elif op in ('ldrsw', 'ldursw', 'ldpsw'): width = 4
            if bt and bt[0] == 'S':
                so = bt[1] + off
                if op.startswith('st'):
                    for k, r in enumerate(rl):
                        v = val(r) if r.startswith('x') else None
                        if v is None: slots.pop(so + k * width, None)
                        else: slots[so + k * width] = v
                        if r.startswith('x') and R(r) and origin is not None:
                            origin.setdefault(R(r), set()).add(so + k * width)
                else:
                    for k, r in enumerate(rl): put(r, slots.get(so + k * width) if r.startswith('x') else None, {so + k * width} if r.startswith('x') else None)
                if R(m.group(1)) not in ('sp', 'x29'): acc[a] = (a, bt, off, op)
                return
            acc[a] = (a, bt, off, op)
            if bt and bt[0] == 'G':   # a global: the lifter resolves the address to a symbol
                if op.startswith('ld'):
                    for r in rl: put(r, ('GP', bt[1] + off) if r.startswith('x') else None)
                return
            if op.startswith('ld') and bt and bt[0] == 'C' and off == 0 and bt[1] in s.vclasses and len(rl) == 1 and rl[0].startswith('x'):
                put(rl[0], ('V', bt[1])); return    # the vtable pointer of a polymorphic class
            if op.startswith('ld') and bt and bt[0] == 'V' and len(rl) == 1 and rl[0].startswith('x'):
                put(rl[0], ('F', bt[1], off)); return   # a virtual function slot
            if op.startswith('ld'):
                ft = fieldtype(bt[1], off) if bt and bt[0] == 'C' else None
                for r in rl: put(r, ('C', ft[1]) if ft and ft[0] == 'ptr' and len(rl) == 1 and r.startswith('x') else None)
            return
        if op == 'add' and len(ps) >= 3 and ps[0] == 'x29' and ps[1] == 'sp':
            fp_sp[0] = imm(ps[2]); return
        if op == 'sub' and len(ps) >= 3 and ps[0] == 'sp' and ps[1] == 'sp' and fp_sp[0] is not None:
            k = imm(ps[2])     # frame grown after x29 was set: sp-relative slots move, x29-relative ones don't
            if k is not None and len(ps) > 3 and 'lsl #12' in ps[3]: k <<= 12
            if k is not None: fp_sp[0] += k
            return
        if op in ('add', 'sub') and len(ps) >= 3 and ps[2].startswith('#'):
            b = val(ps[1]); k = imm(ps[2])
            if k is not None and len(ps) > 3 and 'lsl #12' in ps[3]: k <<= 12
            if b and k is not None and b[0] == 'S': put(ps[0], ('S', b[1] + (k if op == 'add' else -k))); return
            if b and k is not None and b[0] == 'G' and op == 'add': put(ps[0], ('G', b[1] + k)); return
            if b and k is not None and b[0] == 'C' and op == 'add':
                acc[a] = (a, b, k, 'add')
                ft = fieldtype(b[1], k)
                put(ps[0], ('C', ft[1]) if ft and ft[0] == 'emb' else None); return
            put(ps[0], None); return
        if op in ('adrp', 'adr') and len(ps) == 2:
            k = imm(ps[1])
            if k is None: put(ps[0], None); return
            put(ps[0], ('G', (a & ~0xfff) + (k << 12) if op == 'adrp' else a + k)); return
        if op == 'mov' and len(ps) == 2:
            if ps[1].startswith('#'): k = imm(ps[1]); put(ps[0], ('K', k) if k is not None else None); return
            put(ps[0], val(ps[1]) if R(ps[1]) else None, origin.get(R(ps[1])) if origin is not None and R(ps[1]) else None); return
        if op == 'add' and len(ps) == 3 and R(ps[2]) and (val(ps[2]) or ('',))[0] == 'K' and val(ps[1]):
            ps = ps[:2] + ['#%d' % val(ps[2])[1]]   # add xD, xB, xK with xK a constant: same as an immediate
        if op == 'blr' and args.strip() == 'x16': return   # ___chkstk_darwin probe: preserves registers
        if op == 'blr':
            acc[a] = (a, regs.get(R(args.strip())), 0, 'blr')
        if op in ('bl', 'blr'):
            t = args.split()[0]; t = t[1:] if t.startswith('_') else t
            if op == 'bl':
                for r, c in s.params_of(t).items():   # a stack address passed as a class pointer: an object there
                    v = regs.get(r)
                    if v and v[0] == 'S': s.objs.setdefault(f.name, {}).setdefault(v[1], c)
            if op == 'bl' and origin is not None and learned is not None:
                for r, c in s.params_of(t).items():   # an argument of a known class: the slots it came from hold one
                    if r not in regs and origin.get(r):
                        for k in origin[r]: learned.setdefault(k, ('C', c))
            for k in range(19): regs.pop('x%d' % k, None); origin.pop('x%d' % k, None) if origin is not None else None
            rt = s.ret.get(t) or ext_ret(t) if op == 'bl' else None
            if rt: regs['x0'] = ('C', rt)
            return
        if op == 'ret':
            rets.append(regs.get('x0')); return
        if op in BR or op in ('cmp', 'cmn', 'tst', 'fcmp', 'nop', 'dmb', 'br'): return
        if ps: put(ps[0], None)

PRIM = re.compile(r'^(?:unsigned |signed )?(char|short|int|long|long long|bool|float|double|unsigned|wchar_t|char16_t|unsigned char|unsigned short|unsigned int|unsigned long|U8|U16|U32|S8|S16|S32|uint8_t|uint16_t|uint32_t|int32_t)$')

def arg_type(x, known):
    # ('C', class) for pointers/references/GCRef of AIR classes; ('P', prim) for pointers to plain numbers, whose
    # layout is the same in both builds; GCRef<T> const& / GCRef<T>* -> the GCRef wrapper (one pointer to T)
    x = x.strip()
    m = re.match(r'^(?:const )?MMgc::GCAPI::GCRef<(.+)>(?: const)?\s*[*&]$', x)
    if m: return ('R', m.group(1))
    c = F.class_of(x, known)
    if c: return ('C', F.canon(c))
    if x.endswith('*') or x.endswith('&'):
        b = re.sub(r'\bconst\b', '', x.rstrip('*&')).strip()
        if PRIM.match(b): return ('P', b)
    return None

def load_params(tdir):
    # per AIR function: {arm64 argument register: pointee class} from the typed-pointer IR signatures
    # (an sret pointer goes in x8; float/double use v registers; anything else takes the next x register)
    out = {}
    for f in os.listdir(tdir):
        for l in open(os.path.join(tdir, f), encoding='latin-1'):
            if not (l.startswith('define') or l.startswith('declare')): continue
            m = re.match(r'^(?:define|declare)\s+.*?@"?([^"( ]+)"?\((.*)\)\s*(?:local_unnamed_addr|unnamed_addr|#|align|personality|comdat|section|!|$)', l)
            if not m or m.group(1) in out: continue
            ps = F.split_fields(m.group(2)); regs = {}; k = 0
            for p in ps:
                t = p.split()[0] if p.split() else ''
                if t in ('float', 'double', '...'): continue
                pm = F.PTR.match(t)
                if ' sret' in p:
                    if pm: regs['x8'] = F.canon(pm.group(1))
                    continue
                if pm and k < 8: regs['x%d' % k] = F.canon(pm.group(1))
                k += 1
            if regs: out[m.group(1)] = regs
    return out

def spilled_args(f):
    # how many of x0..x7 the prologue stores before the first call or branch (unoptimized code spills them all)
    seen = set()
    for _, op, args in f.insns:
        if op in ('bl', 'blr', 'b', 'ret') or op in BR: break
        if op.startswith('st') and '[' in args:
            for r in args.split('[')[0].split(','):
                r = r.strip()
                if r and r[0] in 'wx' and r[1:].isdigit() and int(r[1:]) < 8: seen.add(int(r[1:]))
        if op == 'and' and args.split(',')[1].strip()[:1] in 'wx':   # bool args: and w9, w2, #0x1 then store
            r = args.split(',')[1].strip()
            if r[1:].isdigit() and int(r[1:]) < 8: seen.add(int(r[1:]))
    return len(seen)

def mangle_class(c):
    # 'class.A::B' -> 'N1A1BE' (no templates), the name inside _ZTV...
    parts = c.split('.', 1)[1].split('::')
    if any('<' in x for x in parts): return None
    return ''.join('%d%s' % (len(x), x) for x in parts) if len(parts) == 1 else 'N' + ''.join('%d%s' % (len(x), x) for x in parts) + 'E'

class Ctx:
    """everything the lifter needs: the program, inferred types, FP35 -> AIR field and vtable maps"""
    def __init__(s, dis, clo, layout, tdir, fmf, vtf=None):
        s.P = P = Prog(dis, clo)
        s.ret, s.fields = F.load_types(tdir, layout)
        s.fmap = json.load(open(fmf))
        s.vtmap = json.load(open(vtf)) if vtf else {}
        s.known = set()
        for f in os.listdir(os.path.join(layout, 'v7')):
            for l in open(os.path.join(layout, 'v7', f)):
                if l.startswith('S '): s.known.add(re.sub(r'(\.\d+)+$', '', l[2:].rsplit(' ', 4)[0]))
        s.lmap = json.load(open(os.path.join(layout, 'map.json')))
        s.consistent = {}
        P.vclasses = set(c for c in s.known if mangle_class(c) and '_ZTV' + mangle_class(c) in s.vtmap)
        names = list(P.funcs); s.dm = dict(zip(names, F.demangle_all(names)))
        s.params = {}; s.is_method = {}
        for n in names:
            cls, args = F.parse_sig(s.dm[n]); p = {}; ai = 0
            nint = sum(1 for x in args if not F.FLOATY.match(x.strip()))
            if cls and spilled_args(P.funcs[n]) == nint:
                cls = None   # unoptimized code spills every incoming argument: one fewer than (this + args) = static
            s.is_method[n] = bool(cls)
            if cls:
                c = F.class_of(cls + '*', s.known)
                if c: p['x0'] = ('C', F.canon(c))
                ai = 1
            for x in args:
                if ai > 7: break
                if F.FLOATY.match(x.strip()): continue
                t = arg_type(x, s.known)
                if t: p['x%d' % ai] = t
                ai += 1
            s.params[n] = p
        allc = set()
        for f in P.funcs.values():
            for _, op, args in f.insns:
                if op == 'bl': t = args.split()[0]; allc.add(t[1:] if t.startswith('_') else t)
        allc = sorted(allc); s.convs = {}
        for n, dm in zip(allc, F.demangle_all(allc)):
            m = re.search(r'::operator ([\w:<>, ]+?)\s*\*\(\) const$', dm) or re.search(r'GC(?:Ref|Member)<([\w:]+)>::operator->\(\) const$', dm)
            if m:
                c = F.class_of(m.group(1).strip() + '*', s.known)
                if c: s.convs[n] = F.canon(c)
        s.ext = lambda t: s.ret.get(t) or s.convs.get(t)
        s.aparams = load_params(tdir)
        fparams = {n: {r: c for r, (k, c) in p.items() if k == 'C'} for n, p in s.params.items()}
        P.params_of = lambda t: s.aparams.get(t) or fparams.get(t, {})
        s.fieldtype = lambda c, off: (lambda e: s.fields.get(c, {}).get(e[0]) if e else None)(s.fmap.get(c, {}).get(str(off)))
        s.acc = {}

    def a64_ok(s, c):
        # AIR's arm64 build agrees with FP35 on every field matched so far: its arm64 -> armv7 map can fill gaps
        if c not in s.consistent:
            e = s.lmap.get(c); fm = s.fmap.get(c, {})
            if not e: s.consistent[c] = None
            else:
                lv = {l[0]: l[1] for l in e['leaves']}
                ok = all(lv.get(int(k)) == v[0] for k, v in fm.items()) and len(fm) > 0
                s.consistent[c] = (lv, e['s64'], e['s32']) if ok else None
        return s.consistent[c]

    def map_off(s, c, off):
        # FP35 arm64 offset in class c -> AIR armv7 offset: matched field; arm64 map where it agrees; array element
        e = s.fmap.get(c, {}).get(str(off))
        if e: return e[0]
        ok = s.a64_ok(c)
        if ok:
            lv, s64, s32 = ok
            if off in lv: return lv[off]
            if s64 and off >= s64:
                q, r = divmod(off, s64); x = s.map_off(c, r)
                return None if x is None else q * s32 + x
        return None

    def infer(s, rounds=4, report=False):
        P = s.P
        for it in range(rounds):
            tot = typed = stack = prim = gref = glob = mapped = 0; unm = collections.Counter(); newret = {}; s.untyped_by = collections.Counter()
            for n, f in P.funcs.items():
                accs, rt = P.infer_func(f, s.params[n], s.ext, s.fieldtype)
                s.acc[n] = {a: (bt, off, op) for a, bt, off, op in accs}
                if rt and rt[0] == 'C': newret[n] = rt[1]
                for a, bt, off, op in accs:
                    if op == 'blr': continue
                    tot += 1
                    if bt and bt[0] == 'C':
                        typed += 1
                        if s.map_off(bt[1], off) is not None: mapped += 1
                        else: unm[(bt[1], off)] += 1
                    elif bt and bt[0] == 'S': stack += 1
                    elif bt and bt[0] == 'P': prim += 1
                    elif bt and bt[0] == 'R': gref += 1
                    elif bt and bt[0] in ('G', 'GP', 'V'): glob += 1
                    else: s.untyped_by[n] += 1
            P.ret = newret
            if report:
                print('round %d: memory/field accesses %d, on AIR classes %d (%.0f%%), on own stack objects %d (%.0f%%), untyped %d; functions with a known return class %d'
                      % (it, tot, typed, 100 * typed / tot, stack, 100 * stack / tot, tot - typed - stack, len(newret)))
                print('   plain-number pointers %d, GCRef wrappers %d, globals/vtables %d, untyped %d; class accesses with a matched 32-bit field %d of %d (%d distinct unmatched)' % (prim, gref, glob, tot - typed - stack - prim - gref - glob, mapped, typed, len(unm)))
        s.unmatched = unm

def main():
    dis, clof, layout, tdir, fmf = sys.argv[1:6]
    C = Ctx(dis, open(clof).read().split(), layout, tdir, fmf, sys.argv[6] if len(sys.argv) > 6 else None)
    C.infer(report=True)
    byc = collections.Counter()
    for (c, o), k in C.unmatched.items(): byc[c] += k
    print('   unmatched by class:', byc.most_common(12))
    for n, k in C.untyped_by.most_common(12): print('   untyped %4d in %s' % (k, C.dm[n][:110]))
    if os.environ.get('SHOW'):
        n = os.environ['SHOW']; f = C.P.funcs[n]
        addr = [x[0] for x in f.insns]
        for a, (bt, off, op) in sorted(C.acc[n].items()):
            if bt is None:
                i = addr.index(a)
                print('--'); [print('   %x %s %s' % x) for x in f.insns[max(0, i - 4):i + 1]]

if __name__ == '__main__': main()
