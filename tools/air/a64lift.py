# a64lift.py: arm64 (Flash Player 35 Debugger, unoptimized) -> LLVM IR for wasm32, with AIR's 32-bit layouts.
# a64lift.py <dis> <functions.txt> <layout dir> <types dir> <fieldmap.json> <vtmap.json> <macho> <syms> <out.ll>
#
# Model: x0..x30 are i64 locals, v0..v31 i128 locals, NZCV four i1 locals, sp an i64 into a frame alloca; all of it
# becomes SSA under mem2reg/SROA, so the spill-everything code of the Debugger build optimizes back down (opt -O2).
# Memory accesses go through a64types' inference:
#   - a field of an AIR class: the offset is mapped to AIR's armv7 field; an 8-byte access to a 4-byte AIR field
#     (pointer, atom, long) is narrowed (loads sign-extend: wasm addresses stay below 2 GB);
#   - the function's own stack: unchanged (objects there that AIR code sees are laid out by their 32-bit offsets
#     inside the 64-bit slot: every AIR layout is no larger than the arm64 one);
#   - anything else: as written (reported).
# Calls: to AIR functions with AIR's signatures (typed-pointer IR, opaque here); arguments come out of the arm64
# registers by the arm64 calling convention. Lifted functions get the C signature AIR would have (AIR's own when it
# declares them, else derived from the demangled name), so AIR can call them, directly or through pointers.
# Virtual calls use vtmap.json's FP35 -> AIR slot offsets.
import collections, json, os, re, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import a64types as T
import fp35fields as F

COND = {'eq': 'z', 'ne': '!z', 'hs': 'c', 'cs': 'c', 'lo': '!c', 'cc': '!c', 'mi': 'n', 'pl': '!n', 'vs': 'v', 'vc': '!v',
        'hi': 'c&!z', 'ls': '!c|z', 'ge': 'n=v', 'lt': 'n!=v', 'gt': '!z&n=v', 'le': 'z|n!=v', 'al': '1'}
INV = {'eq': 'ne', 'ne': 'eq', 'hs': 'lo', 'cs': 'lo', 'lo': 'hs', 'cc': 'hs', 'mi': 'pl', 'pl': 'mi', 'vs': 'vc', 'vc': 'vs',
       'hi': 'ls', 'ls': 'hi', 'ge': 'lt', 'lt': 'ge', 'gt': 'le', 'le': 'gt'}

def opaque(t):
    t = t.strip()
    if t.endswith('*'): return 'ptr'
    return t

def sig_params(pl):
    """AIR IR param list text -> [(irtype, attrs)] with pointer types made opaque"""
    out = []
    for p in F.split_fields(pl):
        if p == '...': out.append(('...', '')); continue
        toks = p.split()
        # type is everything up to the first attribute keyword or %name
        m = re.match(r'^((?:\[[^\]]*\]|\{[^}]*\}|<\{[^}]*\}>|%"[^"]*"\**|%[\w.:$]+\**|[\w]+\**)(?:\*)*)\s*(.*)$', p)
        if not m: out.append((p, '')); continue
        ty, rest = m.group(1), m.group(2)
        attrs = ' '.join(a for a in ('zeroext', 'signext', 'sret', 'byval') if re.search(r'\b%s\b' % a, rest))
        out.append((opaque(ty), attrs))
    return out

class Lifter:
    def __init__(s, C, macho, syms_path, lifted):
        s.C = C; s.lifted = set(lifted)
        s.m = T.__dict__.get('_macho') or None
        import vtmap as VT
        s.mo = VT.macho_arm64(macho); s.segs = VT.segments(s.mo)
        s.syms = {}; s.addr_of = {}
        for l in open(syms_path):
            p = l.split()
            if len(p) >= 3:
                a = int(p[0], 16); n = p[2][1:] if p[2].startswith('_') else p[2]
                s.syms.setdefault(a, n); s.addr_of.setdefault(n, a)
        s.sigs = s.load_sigs(C)
        s.decls = {}; s.globals = {}; s.strings = {}; s.report = collections.Counter(); s.notes = []
        s.v7leaves = s.load_v7_leaves()

    def load_sigs(s, C):
        sigs = {}
        tdir = sys.argv[4]
        for f in os.listdir(tdir):
            for l in open(os.path.join(tdir, f), encoding='latin-1'):
                if not (l.startswith('define') or l.startswith('declare')): continue
                m = re.match(r'^(?:define|declare)\s+((?:(?:internal|linkonce_odr|weak_odr|weak|hidden|dso_local|zeroext|signext|noalias|nonnull|noundef|dereferenceable\(\d+\)|dereferenceable_or_null\(\d+\)|align \d+)\s+)*)(.+?)\s+@"?([^"( ]+)"?\((.*)\)\s*(?:local_unnamed_addr|unnamed_addr|#|align|personality|comdat|section|!|$)', l)
                if not m or m.group(3) in sigs: continue
                rt = opaque(re.sub(r'\b(zeroext|signext|noalias|nonnull|noundef|dereferenceable\(\d+\))\s*', '', m.group(2)).strip())
                pre = m.group(1) or ''
                rext = 'zeroext' if 'zeroext' in pre or 'zeroext' in m.group(2) else 'signext' if 'signext' in pre else ''
                sigs[m.group(3)] = (rt, rext, sig_params(m.group(4)))
        return sigs

    def load_v7_leaves(s):
        lay = sys.argv[3]; out = {}
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import layoutmap as LM
        for f in sorted(os.listdir(os.path.join(lay, 'v7'))):
            st = LM.load(os.path.join(lay, 'v7', f))
            for n in st:
                c = LM.canon(n)
                if c in out: continue
                lv = []; LM.leaves(st, n, 0, lv, 0)
                out[c] = {o: (sz, k) for o, sz, k in lv}
        return out

    # ---- signatures -------------------------------------------------------------------------------------------
    def derived_sig(s, n):
        """C signature for a function AIR does not declare, from its demangled name"""
        dm = s.C.dm.get(n) or F.demangle_all([n])[0]
        cls, args = F.parse_sig(dm)
        ps = []
        if cls and s.C.is_method.get(n, True): ps.append(('ptr', ''))
        for a in args:
            a = a.strip()
            if a.endswith('*') or a.endswith('&') or a.startswith('MMgc::GCAPI::GCRef<'):
                ps.append(('ptr' if not a.startswith('MMgc::GCAPI::GCRef<') else 'i32', ''))
            elif a in ('bool',): ps.append(('i1', 'zeroext'))
            elif a in ('char', 'signed char', 'unsigned char'): ps.append(('i8', 'zeroext' if a.startswith('unsigned') else 'signext'))
            elif a in ('short', 'unsigned short'): ps.append(('i16', 'zeroext' if a.startswith('unsigned') else 'signext'))
            elif a in ('long long', 'unsigned long long'): ps.append(('i64', ''))
            elif a in ('double',): ps.append(('double', ''))
            elif a in ('float',): ps.append(('float', ''))
            elif a == '...': ps.append(('...', ''))
            else:
                c = F.class_of(a + '*', s.C.known)
                ps.append(('ptr' if c else 'i32', ''))   # a class by value: passed by address (non-trivial classes)
        # return type: what the code puts in w0/x0/d0 before returning
        rt = s.guess_ret(n)
        return (rt, '', ps)

    def guess_ret(s, n):
        f = s.C.P.funcs.get(n)
        if not f: return 'i32'
        rets = [i for i, x in enumerate(f.insns) if x[1] == 'ret']
        kind = None
        for i in rets:
            for a, op, args in f.insns[max(0, i - 8):i]:
                d = args.split(',')[0].strip() if args else ''
                if op.startswith('st') or op in ('cmp', 'b', 'bl'): continue
                if d in ('x0',): kind = kind or 'i64'
                elif d == 'w0': kind = kind or 'i32'
                elif d in ('d0',): kind = 'double'
                elif d in ('s0',): kind = 'float'
        if kind == 'i64': return 'i32'   # a pointer or long: 32-bit in AIR
        return kind or 'void'

    def sig(s, n):
        return s.sigs.get(n) or s.derived_sig(n)

    # ---- data ---------------------------------------------------------------------------------------------------
    def read(s, a, n):
        for va, vs, fo, fs in s.segs:
            if va <= a < va + fs: return s.mo[fo + a - va:fo + a - va + n]
        return None

    def cstring(s, a):
        b = bytearray()
        while len(b) < 1 << 16:
            c = s.read(a + len(b), 1)
            if not c or c == b'\0': break
            b += c
        return bytes(b)

    def global_ref(s, a, comment):
        """IR constant (i64) for FP35 data/code address a"""
        if comment and comment.startswith('literal pool for: "'):
            if a not in s.strings:
                s.strings[a] = '@.str.%x' % a
            return 'ptrtoint (ptr %s to i64)' % s.strings[a]
        n = s.syms.get(a)
        if n:
            if n in s.lifted or n in s.sigs:
                s.need_fn(n)
                return 'ptrtoint (ptr @%s to i64)' % n
            s.globals.setdefault(n, a)
            return 'ptrtoint (ptr @%s to i64)' % n
        # inside a symbol: base + offset
        best = None
        for b in range(a, a - 4096, -1):
            if b in s.syms: best = b; break
        if best is not None:
            n = s.syms[best]; s.globals.setdefault(n, best)
            return 'add (i64 ptrtoint (ptr @%s to i64), i64 %d)' % (n, a - best)
        s.report['unresolved address'] += 1
        return 'u0x%x' % a

    def need_fn(s, n):
        if n in s.lifted: return
        s.decls[n] = s.sig(n)

    # ---- one function ---------------------------------------------------------------------------------------------
    def lift(s, n):
        C = s.C; f = C.P.funcs[n]; acc = C.acc.get(n, {})
        rt, rext, ps = s.sig(n)
        o = []; tmp = [0]
        def t():
            tmp[0] += 1; return '%%t%d' % tmp[0]
        def emit(x): o.append('  ' + x)
        insns = f.insns
        idx = {a: i for i, (a, _, _) in enumerate(insns)}
        starts, _ = C.P.blocks(f)
        sset = set(starts)
        # frame size: sum of sp decrements (prologue and later) + margin
        fs = 64
        for a, op, args in insns:
            m = re.match(r'(?:stp|str)\s*', op)
            if op == 'sub' and args.startswith('sp, sp, #'):
                k = T.imm(args.split(',')[2]); k = k << 12 if 'lsl #12' in args else k; fs += k or 0
            pm = re.search(r'\[sp, #-(0x[0-9a-f]+|\d+)\]!', args)
            if pm: fs += int(pm.group(1), 0)
        fs = (fs + 15) & ~15
        # params
        plist = []
        for i, (ty, at) in enumerate(ps):
            if ty == '...': plist.append('...'); continue
            plist.append('%s %s %%p%d' % (ty, at.replace('sret', '').replace('byval', '').strip(), i) if at.strip() else '%s %%p%d' % (ty, i))
        o.append('define %s%s @%s(%s) {' % ('' if not rext else rext + ' ', rt, n, ', '.join(plist)))
        o.append('entry:')
        emit('%%frame = alloca [%d x i8], align 16' % fs)
        for r in range(31): emit('%%x%d = alloca i64' % r)
        for r in range(32): emit('%%v%d = alloca i128' % r)
        for fl in 'nzcv': emit('%%f%s = alloca i1' % fl)
        emit('%%sp = alloca i64')
        emit('%%fb = ptrtoint ptr %%frame to i64'); emit('%%spi = add i64 %%fb, %d' % fs); emit('store i64 %%spi, ptr %%sp')
        for r in range(31): emit('store i64 0, ptr %%x%d' % r)
        # params -> registers (arm64 convention)
        xi = 0; vi = 0
        for i, (ty, at) in enumerate(ps):
            if ty == '...': break
            if 'sret' in at:
                emit('%%pa%d = ptrtoint ptr %%p%d to i64' % (i, i)); emit('store i64 %%pa%d, ptr %%x8' % i); continue
            if ty in ('double', 'float'):
                v = t()
                emit('%s = bitcast %s %%p%d to %s' % (v, ty, i, 'i64' if ty == 'double' else 'i32'))
                w = t(); emit('%s = zext %s %s to i128' % (w, 'i64' if ty == 'double' else 'i32', v)); emit('store i128 %s, ptr %%v%d' % (w, vi)); vi += 1; continue
            if xi > 7: s.report['stack-passed params'] += 1; continue
            if ty == 'ptr': v = t(); emit('%s = ptrtoint ptr %%p%d to i64' % (v, i))
            elif ty == 'i64': v = '%%p%d' % i
            elif re.match(r'^i\d+$', ty):
                v = t(); emit('%s = %s %s %%p%d to i64' % (v, 'zext' if 'zeroext' in at or ty == 'i1' else 'sext', ty, i))
            elif ty == '[1 x i32]':
                e = t(); emit('%s = extractvalue [1 x i32] %%p%d, 0' % (e, i)); v = t(); emit('%s = sext i32 %s to i64' % (v, e))
            else:
                s.report['param type ' + ty] += 1; v = '0'
            emit('store i64 %s, ptr %%x%d' % (v, xi)); xi += 1
        emit('br label %%b%x' % insns[0][0])
        # body
        cur_open = False
        for i, (a, op, args) in enumerate(insns):
            if a in sset:
                if cur_open: emit('br label %%b%x' % a)
                o.append('b%x:' % a); cur_open = True
            if not cur_open: continue
            com = C.P.comment.get(a, '')
            try:
                ended = s.insn(emit, t, n, f, i, a, op, args, com, acc, idx, sset, rt, rext)
            except Exception as e:
                s.report['lift error ' + op] += 1; s.notes.append('%s %x %s %s: %s' % (n, a, op, args, e))
                emit('call void @llvm.trap()'); emit('unreachable'); ended = True
            if ended: cur_open = False
        if cur_open: emit('unreachable')
        o.append('}')
        return '\n'.join(o)

    # ---- registers ------------------------------------------------------------------------------------------
    def rd(s, emit, t, r, bits=64):
        """value of a register operand as i64 (w regs zero-extended) or i32 when bits=32"""
        r = r.strip()
        if r in ('xzr', 'wzr'): return '0'
        if r == 'sp' or r == 'wsp':
            v = t(); emit('%s = load i64, ptr %%sp' % v)
        elif r in ('x29', 'fp'): v = t(); emit('%s = load i64, ptr %%x29' % v)
        elif r in ('x30', 'lr'): v = t(); emit('%s = load i64, ptr %%x30' % v)
        else:
            v = t(); emit('%s = load i64, ptr %%x%s' % (v, r[1:]))
        if bits == 32 or r[0] == 'w':
            w = t(); emit('%s = trunc i64 %s to i32' % (w, v))
            if bits == 32: return w
            z = t(); emit('%s = zext i32 %s to i64' % (z, w)); return z
        return v

    def wr(s, emit, t, r, val, bits=64):
        r = r.strip()
        if r in ('xzr', 'wzr'): return
        if bits == 32:
            z = t(); emit('%s = zext i32 %s to i64' % (z, val)); val = z
        if r in ('sp', 'wsp'): emit('store i64 %s, ptr %%sp' % val)
        else: emit('store i64 %s, ptr %%x%s' % (val, r[1:]))

    def is32(s, r): return r.strip()[0] == 'w'

    def operand(s, emit, t, ps, bits):
        """second source operand: register (with optional shift/extend) or #imm"""
        x = ps[0].strip()
        if x.startswith('#'):
            k = T.imm(x)
            if len(ps) > 1 and 'lsl #12' in ps[1]: k <<= 12
            return str(k if bits == 64 else k & 0xffffffff)
        v = s.rd(s_emit := emit, t, x, bits)
        if len(ps) > 1:
            m = re.match(r'(lsl|lsr|asr|ror|sxtw|uxtw|sxtb|uxtb|sxth|uxth|sxtx|uxtx)\s*#?(\w*)', ps[1].strip())
            if m:
                ty = 'i%d' % bits; sh = int(m.group(2), 0) if m.group(2) else 0
                kind = m.group(1)
                if kind in ('sxtw', 'uxtw', 'sxtb', 'uxtb', 'sxth', 'uxth'):
                    w = {'w': 32, 'b': 8, 'h': 16}[kind[-1]]
                    a = t(); src = v if bits == 32 or x[0] == 'w' else v
                    if x[0] == 'x' or bits == 64:
                        tr = t(); emit('%s = trunc %s %s to i%d' % (tr, ty, v, w))
                    else:
                        tr = t(); emit('%s = trunc i32 %s to i%d' % (tr, v, w))
                    emit('%s = %s i%d %s to %s' % (a, 'sext' if kind[0] == 's' else 'zext', w, tr, ty)); v = a
                    if sh: b = t(); emit('%s = shl %s %s, %d' % (b, ty, v, sh)); v = b
                elif kind in ('sxtx', 'uxtx'):
                    if sh: b = t(); emit('%s = shl %s %s, %d' % (b, ty, v, sh)); v = b
                elif sh:
                    b = t(); emit('%s = %s %s %s, %d' % (b, {'lsl': 'shl', 'lsr': 'lshr', 'asr': 'ashr'}.get(kind, 'shl'), ty, v, sh)); v = b
        return v

    def setflags(s, emit, t, kind, a, b, res, bits):
        ty = 'i%d' % bits
        n = t(); emit('%s = icmp slt %s %s, 0' % (n, ty, res)); emit('store i1 %s, ptr %%fn' % n)
        z = t(); emit('%s = icmp eq %s %s, 0' % (z, ty, res)); emit('store i1 %s, ptr %%fz' % z)
        if kind == 'sub':
            c = t(); emit('%s = icmp uge %s %s, %s' % (c, ty, a, b)); emit('store i1 %s, ptr %%fc' % c)
            ov = t(); emit('%s = call {%s, i1} @llvm.ssub.with.overflow.%s(%s %s, %s %s)' % (ov, ty, ty, ty, a, ty, b))
        elif kind == 'add':
            cr = t(); emit('%s = call {%s, i1} @llvm.uadd.with.overflow.%s(%s %s, %s %s)' % (cr, ty, ty, ty, a, ty, b))
            c = t(); emit('%s = extractvalue {%s, i1} %s, 1' % (c, ty, cr)); emit('store i1 %s, ptr %%fc' % c)
            ov = t(); emit('%s = call {%s, i1} @llvm.sadd.with.overflow.%s(%s %s, %s %s)' % (ov, ty, ty, ty, a, ty, b))
        else:   # logical: C and V cleared
            emit('store i1 0, ptr %fc'); emit('store i1 0, ptr %fv'); return
        v = t(); emit('%s = extractvalue {%s, i1} %s, 1' % (v, ty, ov)); emit('store i1 %s, ptr %%fv' % v)

    def cond(s, emit, t, cc):
        e = COND[cc]
        if e == '1': return 'true'
        def fl(x):
            v = t(); emit('%s = load i1, ptr %%f%s' % (v, x)); return v
        def neg(x):
            v = t(); emit('%s = xor i1 %s, true' % (v, x)); return v
        if e in ('z', 'c', 'n', 'v'): return fl(e)
        if e in ('!z', '!c', '!n', '!v'): return neg(fl(e[1]))
        if e == 'c&!z': a = fl('c'); b = neg(fl('z')); v = t(); emit('%s = and i1 %s, %s' % (v, a, b)); return v
        if e == '!c|z': a = neg(fl('c')); b = fl('z'); v = t(); emit('%s = or i1 %s, %s' % (v, a, b)); return v
        if e == 'n=v': a = fl('n'); b = fl('v'); v = t(); emit('%s = icmp eq i1 %s, %s' % (v, a, b)); return v
        if e == 'n!=v': a = fl('n'); b = fl('v'); v = t(); emit('%s = icmp ne i1 %s, %s' % (v, a, b)); return v
        if e == '!z&n=v':
            a = fl('n'); b = fl('v'); q = t(); emit('%s = icmp eq i1 %s, %s' % (q, a, b)); z = neg(fl('z')); v = t(); emit('%s = and i1 %s, %s' % (v, q, z)); return v
        if e == 'z|n!=v':
            a = fl('n'); b = fl('v'); q = t(); emit('%s = icmp ne i1 %s, %s' % (q, a, b)); z = fl('z'); v = t(); emit('%s = or i1 %s, %s' % (v, q, z)); return v
        raise ValueError('cond ' + cc)

    # ---- memory ---------------------------------------------------------------------------------------------------
    def addr(s, emit, t, base_reg, off):
        b = s.rd(emit, t, base_reg)
        if off: v = t(); emit('%s = add i64 %s, %d' % (v, b, off)); b = v
        p = t(); emit('%s = inttoptr i64 %s to ptr' % (p, b)); return p

    def mem(s, emit, t, n, a, op, args, acc):
        ps = [x.strip() for x in re.split(r',(?![^\[]*\])', args)]
        m = re.search(r'\[(\w+)(?:,\s*(#-?(?:0x)?[0-9a-fA-F]+|[wx]\d+)(?:,\s*(\w+)\s*#?(\d*))?)?\](!?)', args)
        post = re.search(r'\],\s*#(-?(?:0x)?[0-9a-fA-F]+)', args)
        base = m.group(1); offs = m.group(2) or '#0'; pre = m.group(5) == '!'
        regs = [x for x in ps if not x.startswith('[') and ']' not in x and not x.startswith('#')]
        width = {'b': 1, 'h': 2}.get(op[-1], None) if op not in ('ldp', 'stp', 'ldpsw') else None
        if op in ('ldrsw', 'ldursw', 'ldpsw'): width = 4
        sign = op.startswith('ldrs') or op.startswith('ldurs') or op == 'ldpsw'
        r0 = regs[0]
        regw = {'x': 8, 'w': 4, 'd': 8, 's': 4, 'q': 16, 'h': 2, 'b': 1}[r0[0]]
        if width is None: width = regw
        roff = None
        if offs.startswith('#'): off = T.imm(offs)
        else:
            off = 0; roff = s.rd(emit, t, offs)
            if m.group(3) in ('sxtw',): tr = t(); emit('%s = trunc i64 %s to i32' % (tr, roff)); se = t(); emit('%s = sext i32 %s to i64' % (se, tr)); roff = se
            if m.group(4): sh = t(); emit('%s = shl i64 %s, %s' % (sh, roff, m.group(4))); roff = sh
        if post: off = 0
        info = acc.get(a)
        bt = info[0] if info else None
        # where the access goes: (address pointer, AIR width or None)
        def target(k):
            o = off + k * width
            if bt and bt[0] == 'C' and roff is None:
                mo = s.C.map_off(bt[1], o)
                if mo is None:
                    s.report['unmatched field'] += 1; s.notes.append('%s %x unmatched %s+%d' % (n, a, bt[1], o))
                    return s.addr(emit, t, base, o), None
                lv = s.v7leaves.get(bt[1], {}).get(mo)
                aw = lv[0] if lv else None
                return s.addr(emit, t, base, mo), aw
            if bt is None and base not in ('sp', 'x29'): s.report['untyped access'] += 1
            if roff is not None:
                b = s.rd(emit, t, base); v = t(); emit('%s = add i64 %s, %s' % (v, b, roff))
                if o: v2 = t(); emit('%s = add i64 %s, %d' % (v2, v, o)); v = v2
                p = t(); emit('%s = inttoptr i64 %s to ptr' % (p, v)); return p, None
            return s.addr(emit, t, base, o), None
        for k, r in enumerate(regs):
            p, aw = target(k)
            w = width if not (aw and aw < width and width == 8 and r[0] == 'x') else aw
            ity = 'i%d' % (8 * w)
            if op.startswith('ld') or op == 'ldar':
                v = t(); emit('%s = load %s, ptr %s, align 1' % (v, ity, p))
                if r[0] in 'xw':
                    if w < 8 and r[0] == 'x' or w < 4:
                        e = t(); emit('%s = %s %s %s to i64' % (e, 'sext' if (sign or w != width) else 'zext', ity, v, ))
                        if r[0] == 'w' and sign and width < 4:
                            tr = t(); emit('%s = trunc i64 %s to i32' % (tr, e)); z = t(); emit('%s = zext i32 %s to i64' % (z, tr)); e = z
                        s.wr(emit, t, r, e)
                    elif w == 4: z = t(); emit('%s = zext i32 %s to i64' % (z, v)); s.wr(emit, t, r, z)
                    else: s.wr(emit, t, r, v)
                else:   # fp/simd register
                    z = t(); emit('%s = zext %s %s to i128' % (z, ity, v) if w < 16 else '%s = add i128 %s, 0' % (z, v))
                    emit('store i128 %s, ptr %%v%s' % (z, r[1:]))
            else:
                if r[0] in 'xw' or r in ('xzr', 'wzr'):
                    v = s.rd(emit, t, r) if r not in ('xzr', 'wzr') else '0'
                    if w < 8: tr = t(); emit('%s = trunc i64 %s to %s' % (tr, v, ity)); v = tr
                else:
                    q = t(); emit('%s = load i128, ptr %%v%s' % (q, r[1:]))
                    if w < 16: tr = t(); emit('%s = trunc i128 %s to %s' % (tr, q, ity)); v = tr
                    else: v = q
                emit('store %s %s, ptr %s, align 1' % (ity, v, p))
        if pre or post:
            b = s.rd(emit, t, base); v = t(); emit('%s = add i64 %s, %d' % (v, b, T.imm(post.group(1)) if post else off))
            s.wr(emit, t, base, v)

    # ---- one instruction; returns True when the block ends ---------------------------------------------------
    def insn(s, emit, t, n, f, i, a, op, args, com, acc, idx, sset, rt, rext):
        ps = [x.strip() for x in re.split(r',(?![^\[]*\])', args)] if args else []
        def nxt():
            return '%%b%x' % f.insns[i + 1][0] if i + 1 < len(f.insns) else None
        def tgt(x): return '%%b%x' % int(x, 16)
        if op in T.MEMOPS:
            s.mem(emit, t, n, a, op, args, acc); return False
        if op == 'nop' or op == 'dmb': return False
        if op in ('adrp', 'adr'):
            k = T.imm(ps[1]); g = (a & ~0xfff) + (k << 12) if op == 'adrp' else a + k
            # resolved at the instruction that completes the address (add/ldr); here only the page
            s.wr(emit, t, ps[0], str(g) if op == 'adrp' else s.global_ref(g, com)); s.pending = (ps[0], g); return False
        if op == 'add' and com and len(ps) == 3 and ps[2].startswith('#') and ('literal pool for' in com or com.startswith('0x')):
            pass
        if op in ('add', 'sub', 'adds', 'subs', 'cmp', 'cmn'):
            if op in ('cmp', 'cmn'): d, src, rest = None, ps[0], ps[1:]
            else: d, src, rest = ps[0], ps[1], ps[2:]
            bits = 32 if s.is32(src) else 64
            # an add completing a global address (adrp page + low bits)
            if op == 'add' and rest and rest[0].startswith('#') and src[0] == 'x' and getattr(s, 'pending', None) and s.pending[0] == src:
                g = s.pending[1] + T.imm(rest[0]); s.wr(emit, t, d, s.global_ref(g, com)); return False
            if src in ('sp',) and op in ('add', 'sub') and d in ('sp', 'x29') or src == 'sp':
                pass
            av = s.rd(emit, t, src, bits); bv = s.operand(emit, t, rest, bits); ty = 'i%d' % bits
            kind = 'add' if op in ('add', 'adds', 'cmn') else 'sub'
            v = t(); emit('%s = %s %s %s, %s' % (v, kind, ty, av, bv))
            if op in ('adds', 'subs', 'cmp', 'cmn'): s.setflags(emit, t, kind, av, bv, v, bits)
            if d: s.wr(emit, t, d, v, bits)
            # an add/sub on a class pointer giving the address of a field: map the offset
            info = acc.get(a)
            if d and info and info[0] and info[0][0] == 'C' and info[2] == 'add' and rest and rest[0].startswith('#') or (d and info and info[0] and info[0][0] == 'C' and kind == 'add'):
                mo = s.C.map_off(info[0][1], info[1])
                if mo is not None:
                    b = s.rd(emit, t, src); w = t(); emit('%s = add i64 %s, %d' % (w, b, mo)); s.wr(emit, t, d, w)
                else:
                    s.report['unmatched field'] += 1; s.notes.append('%s %x unmatched &%s+%d' % (n, a, info[0][1], info[1]))
            return False
        if op in ('and', 'orr', 'eor', 'ands', 'bic', 'orn', 'tst', 'bics', 'eon'):
            if op == 'tst': d, src, rest = None, ps[0], ps[1:]
            else: d, src, rest = ps[0], ps[1], ps[2:]
            bits = 32 if s.is32(src) else 64; ty = 'i%d' % bits
            av = s.rd(emit, t, src, bits); bv = s.operand(emit, t, rest, bits)
            if op in ('bic', 'bics', 'orn', 'eon'): nb = t(); emit('%s = xor %s %s, -1' % (nb, ty, bv)); bv = nb
            irop = {'and': 'and', 'ands': 'and', 'tst': 'and', 'bic': 'and', 'bics': 'and', 'orr': 'or', 'orn': 'or', 'eor': 'xor', 'eon': 'xor'}[op]
            v = t(); emit('%s = %s %s %s, %s' % (v, irop, ty, av, bv))
            if op in ('ands', 'tst', 'bics'): s.setflags(emit, t, 'logic', av, bv, v, bits)
            if d: s.wr(emit, t, d, v, bits)
            return False
        if op in ('mov', 'mvn', 'neg', 'movk', 'movz', 'movn'):
            d = ps[0]; bits = 32 if s.is32(d) else 64; ty = 'i%d' % bits
            if op == 'movk':
                k = T.imm(ps[1]); sh = int(ps[2].split('#')[1]) if len(ps) > 2 else 0
                old = s.rd(emit, t, d, bits); m1 = t(); emit('%s = and %s %s, %d' % (m1, ty, old, ~(0xffff << sh) & ((1 << bits) - 1)))
                v = t(); emit('%s = or %s %s, %d' % (v, ty, m1, k << sh)); s.wr(emit, t, d, v, bits); return False
            if ps[1].startswith('#'):
                k = T.imm(ps[1])
                if len(ps) > 2 and 'lsl' in ps[2]: k <<= int(ps[2].split('#')[1])
                if op == 'movn': k = ~k
                k &= (1 << bits) - 1
                if bits == 64 and k >= 1 << 63: k -= 1 << 64
                if bits == 32 and k >= 1 << 31: k -= 1 << 32
                s.wr(emit, t, d, str(k), bits); return False
            if op == 'mov' and (ps[1] == 'sp' or d == 'sp'):
                v = s.rd(emit, t, ps[1]); s.wr(emit, t, d, v); return False
            v = s.operand(emit, t, ps[1:], bits)
            if op == 'mvn': w = t(); emit('%s = xor %s %s, -1' % (w, ty, v)); v = w
            if op == 'neg': w = t(); emit('%s = sub %s 0, %s' % (w, ty, v)); v = w
            if op == 'mov' and ps[1][0] in 'dsvq' or d[0] in 'dsvq':
                return s.fmov(emit, t, ['fmov'] + ps)
            s.wr(emit, t, d, v, bits); return False
        if op in ('lsl', 'lsr', 'asr', 'ror'):
            d = ps[0]; bits = 32 if s.is32(d) else 64; ty = 'i%d' % bits
            av = s.rd(emit, t, ps[1], bits); bv = s.operand(emit, t, ps[2:], bits)
            if not ps[2].startswith('#'): mm = t(); emit('%s = and %s %s, %d' % (mm, ty, bv, bits - 1)); bv = mm
            if op == 'ror':
                v = t(); emit('%s = call %s @llvm.fshr.%s(%s %s, %s %s, %s %s)' % (v, ty, ty, ty, av, ty, av, ty, bv))
            else:
                v = t(); emit('%s = %s %s %s, %s' % (v, {'lsl': 'shl', 'lsr': 'lshr', 'asr': 'ashr'}[op], ty, av, bv))
            s.wr(emit, t, d, v, bits); return False
        if op in ('mul', 'madd', 'msub', 'sdiv', 'udiv', 'smull', 'umull', 'smulh', 'umulh', 'umaddl', 'smaddl'):
            d = ps[0]; bits = 32 if s.is32(d) else 64; ty = 'i%d' % bits
            if op in ('smull', 'umull', 'umaddl', 'smaddl'):
                a1 = s.rd(emit, t, ps[1], 32); a2 = s.rd(emit, t, ps[2], 32); ext = 'sext' if op[0] == 's' else 'zext'
                e1 = t(); emit('%s = %s i32 %s to i64' % (e1, ext, a1)); e2 = t(); emit('%s = %s i32 %s to i64' % (e2, ext, a2))
                v = t(); emit('%s = mul i64 %s, %s' % (v, e1, e2))
                if op in ('umaddl', 'smaddl'): c = s.rd(emit, t, ps[3]); w = t(); emit('%s = add i64 %s, %s' % (w, c, v)); v = w
                s.wr(emit, t, d, v); return False
            if op in ('smulh', 'umulh'):
                a1 = s.rd(emit, t, ps[1]); a2 = s.rd(emit, t, ps[2]); ext = 'sext' if op[0] == 's' else 'zext'
                e1 = t(); emit('%s = %s i64 %s to i128' % (e1, ext, a1)); e2 = t(); emit('%s = %s i64 %s to i128' % (e2, ext, a2))
                m_ = t(); emit('%s = mul i128 %s, %s' % (m_, e1, e2)); h = t(); emit('%s = lshr i128 %s, 64' % (h, m_)); v = t(); emit('%s = trunc i128 %s to i64' % (v, h))
                s.wr(emit, t, d, v); return False
            a1 = s.rd(emit, t, ps[1], bits); a2 = s.rd(emit, t, ps[2], bits)
            if op in ('sdiv', 'udiv'):
                z = t(); emit('%s = icmp eq %s %s, 0' % (z, ty, a2)); sd = t(); emit('%s = select i1 %s, %s 1, %s %s' % (sd, z, ty, ty, a2))
                if op == 'sdiv':   # INT_MIN / -1 = INT_MIN on arm64; avoid the IR trap
                    mn = t(); emit('%s = icmp eq %s %s, -1' % (mn, ty, sd)); ng = t(); emit('%s = sub %s 0, %s' % (ng, ty, a1))
                    q = t(); emit('%s = sdiv %s %s, %s' % (q, ty, a1, sd)); q2 = t(); emit('%s = select i1 %s, %s %s, %s %s' % (q2, mn, ty, ng, ty, q)); q = q2
                else:
                    q = t(); emit('%s = udiv %s %s, %s' % (q, ty, a1, sd))
                v = t(); emit('%s = select i1 %s, %s 0, %s %s' % (v, z, ty, ty, q)); s.wr(emit, t, d, v, bits); return False
            v = t(); emit('%s = mul %s %s, %s' % (v, ty, a1, a2))
            if op in ('madd', 'msub'):
                c = s.rd(emit, t, ps[3], bits); w = t(); emit('%s = %s %s %s, %s' % (w, 'add' if op == 'madd' else 'sub', ty, c, v)); v = w
            s.wr(emit, t, d, v, bits); return False
        if op in ('sxtw', 'sxtb', 'sxth', 'uxtb', 'uxth'):
            d = ps[0]; bits = 32 if s.is32(d) else 64; w = {'w': 32, 'b': 8, 'h': 16}[op[-1]]
            v = s.rd(emit, t, ps[1], 32); tr = t(); emit('%s = trunc i32 %s to i%d' % (tr, v, w)) if w < 32 else None
            src = tr if w < 32 else v
            e = t(); emit('%s = %s i%d %s to i%d' % (e, 'sext' if op[0] == 's' else 'zext', w, src, bits)) if w < bits else None
            s.wr(emit, t, d, e if w < bits else src, bits); return False
        if op in ('ubfx', 'sbfx', 'ubfiz', 'sbfiz', 'bfi', 'bfxil'):
            d = ps[0]; bits = 32 if s.is32(d) else 64; ty = 'i%d' % bits
            lsb = T.imm(ps[2]); wd = T.imm(ps[3]); v = s.rd(emit, t, ps[1], bits); mask = (1 << wd) - 1
            if op in ('ubfx', 'sbfx'):
                if op == 'ubfx':
                    x = t(); emit('%s = lshr %s %s, %d' % (x, ty, v, lsb)); y = t(); emit('%s = and %s %s, %d' % (y, ty, x, mask))
                else:
                    x = t(); emit('%s = shl %s %s, %d' % (x, ty, v, bits - lsb - wd)); y = t(); emit('%s = ashr %s %s, %d' % (y, ty, x, bits - wd))
                s.wr(emit, t, d, y, bits); return False
            if op in ('ubfiz', 'sbfiz'):
                if op == 'ubfiz': x = t(); emit('%s = and %s %s, %d' % (x, ty, v, mask))
                else: x0 = t(); emit('%s = shl %s %s, %d' % (x0, ty, v, bits - wd)); x = t(); emit('%s = ashr %s %s, %d' % (x, ty, x0, bits - wd))
                y = t(); emit('%s = shl %s %s, %d' % (y, ty, x, lsb)); s.wr(emit, t, d, y, bits); return False
            old = s.rd(emit, t, d, bits)
            if op == 'bfi':
                fld = t(); emit('%s = and %s %s, %d' % (fld, ty, v, mask)); sh = t(); emit('%s = shl %s %s, %d' % (sh, ty, fld, lsb))
                cl = t(); emit('%s = and %s %s, %d' % (cl, ty, old, ~(mask << lsb) & ((1 << bits) - 1) - (1 << bits if bits == 64 and (~(mask << lsb) & ((1 << bits) - 1)) >= 1 << 63 else 0)))
            else:
                x = t(); emit('%s = lshr %s %s, %d' % (x, ty, v, lsb)); sh = t(); emit('%s = and %s %s, %d' % (sh, ty, x, mask))
                cl = t(); emit('%s = and %s %s, %d' % (cl, ty, old, ~mask & ((1 << bits) - 1) - (1 << bits if bits == 64 else 0)))
            y = t(); emit('%s = or %s %s, %s' % (y, ty, cl, sh)); s.wr(emit, t, d, y, bits); return False
        if op == 'rev':
            d = ps[0]; bits = 32 if s.is32(d) else 64; ty = 'i%d' % bits
            v = s.rd(emit, t, ps[1], bits); w = t(); emit('%s = call %s @llvm.bswap.%s(%s %s)' % (w, ty, ty, ty, v)); s.wr(emit, t, d, w, bits); return False
        if op in ('cset', 'csetm', 'csel', 'csinc', 'csinv', 'csneg', 'cinc', 'cneg', 'cinv'):
            d = ps[0]; bits = 32 if s.is32(d) else 64; ty = 'i%d' % bits
            if op in ('cset', 'csetm'):
                c = s.cond(emit, t, INV[ps[1]]); v = t(); emit('%s = select i1 %s, %s 0, %s %s' % (v, c, ty, ty, '1' if op == 'cset' else '-1'))
                s.wr(emit, t, d, v, bits); return False
            if op in ('cinc', 'cneg', 'cinv'):
                c = s.cond(emit, t, ps[2]); a1 = s.rd(emit, t, ps[1], bits); x = t()
                emit('%s = %s' % (x, {'cinc': 'add %s %s, 1', 'cneg': 'sub %s 0, %s', 'cinv': 'xor %s %s, -1'}[op] % (ty, a1)))
                v = t(); emit('%s = select i1 %s, %s %s, %s %s' % (v, c, ty, x, ty, a1)); s.wr(emit, t, d, v, bits); return False
            c = s.cond(emit, t, ps[3]); a1 = s.rd(emit, t, ps[1], bits); a2 = s.rd(emit, t, ps[2], bits)
            if op == 'csinc': x = t(); emit('%s = add %s %s, 1' % (x, ty, a2)); a2 = x
            if op == 'csinv': x = t(); emit('%s = xor %s %s, -1' % (x, ty, a2)); a2 = x
            if op == 'csneg': x = t(); emit('%s = sub %s 0, %s' % (x, ty, a2)); a2 = x
            v = t(); emit('%s = select i1 %s, %s %s, %s %s' % (v, c, ty, a1, ty, a2)); s.wr(emit, t, d, v, bits); return False
        if op == 'ccmp' or op == 'ccmn':
            bits = 32 if s.is32(ps[0]) else 64; ty = 'i%d' % bits
            c = s.cond(emit, t, ps[3]); nzcv = T.imm(ps[2])
            av = s.rd(emit, t, ps[0], bits); bv = s.operand(emit, t, [ps[1]], bits)
            old = {}
            for fl in 'nzcv': old[fl] = None
            # compute both outcomes, select
            kind = 'sub' if op == 'ccmp' else 'add'
            r = t(); emit('%s = %s %s %s, %s' % (r, kind, ty, av, bv))
            saved = []
            # flags from compare
            s.setflags(emit, t, kind, av, bv, r, bits)
            for k, fl in enumerate('nzcv'):
                cur = t(); emit('%s = load i1, ptr %%f%s' % (cur, fl))
                imm_bit = (nzcv >> (3 - k)) & 1
                v = t(); emit('%s = select i1 %s, i1 %s, i1 %d' % (v, c, cur, imm_bit)); emit('store i1 %s, ptr %%f%s' % (v, fl))
            return False
        if op in ('b',):
            x = args.strip()
            if x.startswith('0x') and int(x, 16) in idx: emit('br label %s' % tgt(x)); return True
            if x.startswith('_'):   # tail call
                return s.call(emit, t, n, a, x[1:], rt, rext, tail=True)
            emit('unreachable'); s.report['branch out'] += 1; return True
        if op.startswith('b.'):
            c = s.cond(emit, t, op[2:]); emit('br i1 %s, label %s, label %s' % (c, tgt(args.strip()), nxt())); return True
        if op in ('cbz', 'cbnz'):
            v = s.rd(emit, t, ps[0], 32 if s.is32(ps[0]) else 64); ty = 'i32' if s.is32(ps[0]) else 'i64'
            c = t(); emit('%s = icmp %s %s %s, 0' % (c, 'eq' if op == 'cbz' else 'ne', ty, v)); emit('br i1 %s, label %s, label %s' % (c, tgt(ps[1]), nxt())); return True
        if op in ('tbz', 'tbnz'):
            v = s.rd(emit, t, ps[0]); bit = T.imm(ps[1]); x = t(); emit('%s = and i64 %s, %d' % (x, v, 1 << bit))
            c = t(); emit('%s = icmp %s i64 %s, 0' % (c, 'eq' if op == 'tbz' else 'ne', x)); emit('br i1 %s, label %s, label %s' % (c, tgt(ps[2]), nxt())); return True
        if op == 'bl':
            x = args.split()[0]
            if x.startswith('0x'):
                m = re.search(r'symbol stub for: _?(\S+)', com)
                if not m: s.report['call to address'] += 1; emit('call void @llvm.trap()'); return False
                x = '_' + m.group(1)
            return s.call(emit, t, n, a, x[1:], rt, rext)
        if op == 'blr':
            if args.strip() == 'x16': return False   # ___chkstk_darwin
            return s.icall(emit, t, n, a, args.strip(), acc, rt, rext)
        if op == 'ret':
            s.ret(emit, t, rt, rext); return True
        if op == 'br':
            s.report['indirect jump'] += 1; s.notes.append('%s %x br %s' % (n, a, args)); emit('unreachable'); return True
        if op.startswith('f') or op in ('scvtf', 'ucvtf', 'movi', 'movi.2d', 'mov.16b', 'dup.2d', 'fcvtzs', 'fcvtzu'):
            return s.fp(emit, t, op, ps)
        s.report['unhandled ' + op] += 1; s.notes.append('%s %x unhandled %s %s' % (n, a, op, args))
        emit('call void @llvm.trap()')
        return False

    # ---- floating point -----------------------------------------------------------------------------------------
    def vrd(s, emit, t, r):
        k = r[0]; q = t(); emit('%s = load i128, ptr %%v%s' % (q, r[1:].split('.')[0]))
        if k == 'd': i = t(); emit('%s = trunc i128 %s to i64' % (i, q)); v = t(); emit('%s = bitcast i64 %s to double' % (v, i)); return v, 'double'
        if k == 's': i = t(); emit('%s = trunc i128 %s to i32' % (i, q)); v = t(); emit('%s = bitcast i32 %s to float' % (v, i)); return v, 'float'
        return q, 'i128'

    def vwr(s, emit, t, r, v, ty):
        if ty == 'double': i = t(); emit('%s = bitcast double %s to i64' % (i, v)); z = t(); emit('%s = zext i64 %s to i128' % (z, i)); v = z
        elif ty == 'float': i = t(); emit('%s = bitcast float %s to i32' % (i, v)); z = t(); emit('%s = zext i32 %s to i128' % (z, i)); v = z
        emit('store i128 %s, ptr %%v%s' % (v, r[1:].split('.')[0]))

    def fmov(s, emit, t, ps):
        d, src = ps[1], ps[2]
        if d[0] in 'ds' and src[0] in 'xw':
            v = s.rd(emit, t, src, 64 if d[0] == 'd' else 32)
            ty = 'i64' if d[0] == 'd' else 'i32'; z = t(); emit('%s = zext %s %s to i128' % (z, ty, v)); emit('store i128 %s, ptr %%v%s' % (z, d[1:])); return False
        if d[0] in 'xw' and src[0] in 'ds':
            q = t(); emit('%s = load i128, ptr %%v%s' % (q, src[1:])); ty = 'i64' if src[0] == 'd' else 'i32'
            v = t(); emit('%s = trunc i128 %s to %s' % (v, q, ty)); s.wr(emit, t, d, v, 64 if ty == 'i64' else 32); return False
        if src.startswith('#'):
            val = float(src[1:]); ty = 'double' if d[0] == 'd' else 'float'
            bits = struct.unpack('<Q', struct.pack('<d', val))[0] if ty == 'double' else struct.unpack('<I', struct.pack('<f', val))[0]
            z = t(); emit('%s = zext i%d %d to i128' % (z, 64 if ty == 'double' else 32, bits if bits < 1 << 63 else bits - (1 << 64))); emit('store i128 %s, ptr %%v%s' % (z, d[1:])); return False
        q = t(); emit('%s = load i128, ptr %%v%s' % (q, src[1:].split('.')[0]))
        if d[0] in 'ds':
            m = t(); emit('%s = and i128 %s, %d' % (m, q, (1 << (64 if d[0] == 'd' else 32)) - 1)); q = m
        emit('store i128 %s, ptr %%v%s' % (q, d[1:].split('.')[0])); return False

    def fp(s, emit, t, op, ps):
        if op == 'fmov': return s.fmov(emit, t, [op] + ps)
        if op in ('movi', 'movi.2d', 'dup.2d'):
            emit('store i128 0, ptr %%v%s' % ps[0][1:].split('.')[0]); return False
        if op == 'mov.16b':
            q = t(); emit('%s = load i128, ptr %%v%s' % (q, ps[1][1:].split('.')[0])); emit('store i128 %s, ptr %%v%s' % (q, ps[0][1:].split('.')[0])); return False
        if op in ('fadd', 'fsub', 'fmul', 'fdiv'):
            a1, ty = s.vrd(emit, t, ps[1]); a2, _ = s.vrd(emit, t, ps[2]); v = t()
            emit('%s = %s %s %s, %s' % (v, op, ty, a1, a2)); s.vwr(emit, t, ps[0], v, ty); return False
        if op in ('fneg', 'fabs', 'fsqrt', 'frintm', 'frintp', 'frintx', 'frintz', 'frinta', 'frintn'):
            a1, ty = s.vrd(emit, t, ps[1]); v = t(); sfx = 'f64' if ty == 'double' else 'f32'
            if op == 'fneg': emit('%s = fneg %s %s' % (v, ty, a1))
            else:
                fn = {'fabs': 'fabs', 'fsqrt': 'sqrt', 'frintm': 'floor', 'frintp': 'ceil', 'frintx': 'rint', 'frintz': 'trunc', 'frinta': 'round', 'frintn': 'roundeven'}[op]
                emit('%s = call %s @llvm.%s.%s(%s %s)' % (v, ty, fn, sfx, ty, a1)); s.need_intr('declare %s @llvm.%s.%s(%s)' % (ty, fn, sfx, ty))
            s.vwr(emit, t, ps[0], v, ty); return False
        if op in ('scvtf', 'ucvtf'):
            src = ps[1]; ty = 'double' if ps[0][0] == 'd' else 'float'
            if src[0] in 'xw':
                v = s.rd(emit, t, src, 32 if src[0] == 'w' else 64); ity = 'i32' if src[0] == 'w' else 'i64'
            else:
                q = t(); emit('%s = load i128, ptr %%v%s' % (q, src[1:])); ity = 'i64' if src[0] == 'd' else 'i32'; v = t(); emit('%s = trunc i128 %s to %s' % (v, q, ity))
            r = t(); emit('%s = %s %s %s to %s' % (r, 'sitofp' if op == 'scvtf' else 'uitofp', ity, v, ty)); s.vwr(emit, t, ps[0], r, ty); return False
        if op in ('fcvtzs', 'fcvtzu'):
            a1, ty = s.vrd(emit, t, ps[1]); d = ps[0]; ity = 'i32' if d[0] == 'w' else 'i64'
            v = t(); emit('%s = call %s @llvm.%s.sat.%s.%s(%s %s)' % (v, ity, 'fptosi' if op == 'fcvtzs' else 'fptoui', ity, 'f64' if ty == 'double' else 'f32', ty, a1))
            s.need_intr('declare %s @llvm.%s.sat.%s.%s(%s)' % (ity, 'fptosi' if op == 'fcvtzs' else 'fptoui', ity, 'f64' if ty == 'double' else 'f32', ty))
            s.wr(emit, t, d, v, 32 if ity == 'i32' else 64); return False
        if op == 'fcvt':
            a1, ty = s.vrd(emit, t, ps[1]); to = 'double' if ps[0][0] == 'd' else 'float'
            v = t(); emit('%s = %s %s %s to %s' % (v, 'fpext' if to == 'double' else 'fptrunc', ty, a1, to)); s.vwr(emit, t, ps[0], v, to); return False
        if op in ('fcmp', 'fcmpe'):
            a1, ty = s.vrd(emit, t, ps[0])
            if ps[1].startswith('#'): a2 = '0.0'
            else: a2, _ = s.vrd(emit, t, ps[1])
            # arm64: eq -> Z C; lt -> N; gt -> C; unordered -> C V
            lt = t(); emit('%s = fcmp olt %s %s, %s' % (lt, ty, a1, a2)); eq = t(); emit('%s = fcmp oeq %s %s, %s' % (eq, ty, a1, a2))
            un = t(); emit('%s = fcmp uno %s %s, %s' % (un, ty, a1, a2))
            emit('store i1 %s, ptr %%fn' % lt); emit('store i1 %s, ptr %%fz' % eq)
            nl = t(); emit('%s = xor i1 %s, true' % (nl, lt)); emit('store i1 %s, ptr %%fc' % nl); emit('store i1 %s, ptr %%fv' % un)
            return False
        if op == 'fcsel':
            c = s.cond(emit, t, ps[3]); a1, ty = s.vrd(emit, t, ps[1]); a2, _ = s.vrd(emit, t, ps[2])
            v = t(); emit('%s = select i1 %s, %s %s, %s %s' % (v, c, ty, a1, ty, a2)); s.vwr(emit, t, ps[0], v, ty); return False
        if op in ('fmadd', 'fmsub', 'fnmadd', 'fnmsub'):
            a1, ty = s.vrd(emit, t, ps[1]); a2, _ = s.vrd(emit, t, ps[2]); a3, _ = s.vrd(emit, t, ps[3])
            m_ = t(); emit('%s = fmul %s %s, %s' % (m_, ty, a1, a2)); v = t()
            emit('%s = %s %s %s, %s' % (v, 'fadd' if op == 'fmadd' else 'fsub', ty, a3, m_) if op in ('fmadd', 'fmsub') else '%s = fsub %s %s, %s' % (v, ty, m_, a3))
            s.vwr(emit, t, ps[0], v, ty); return False
        s.report['unhandled ' + op] += 1; emit('call void @llvm.trap()'); return False

    intr = set()
    def need_intr(s, d): s.intr.add(d)

    # ---- calls ------------------------------------------------------------------------------------------------
    def args_from_regs(s, emit, t, ps):
        out = []; xi = 0; vi = 0
        for ty, at in ps:
            if ty == '...': break
            if 'sret' in at:
                v = s.rd(emit, t, 'x8'); p = t(); emit('%s = inttoptr i64 %s to ptr' % (p, v)); out.append('ptr ' + p); continue
            if ty in ('double', 'float'):
                v, _ = s.vrd(emit, t, ('d' if ty == 'double' else 's') + str(vi)); vi += 1; out.append('%s %s' % (ty, v)); continue
            if xi > 7: out.append('%s %s' % (ty, 'zeroinitializer' if ty.startswith('[') else 'undef')); s.report['stack-passed args'] += 1; continue
            r = 'x%d' % xi; xi += 1
            v = s.rd(emit, t, r)
            if ty == 'ptr': p = t(); emit('%s = inttoptr i64 %s to ptr' % (p, v)); out.append('ptr ' + p)
            elif ty == 'i64': out.append('i64 ' + v)
            elif re.match(r'^i\d+$', ty): tr = t(); emit('%s = trunc i64 %s to %s' % (tr, v, ty)); out.append('%s %s %s' % (ty, at, tr) if at else '%s %s' % (ty, tr))
            elif ty == '[1 x i32]':
                tr = t(); emit('%s = trunc i64 %s to i32' % (tr, v)); ag = t(); emit('%s = insertvalue [1 x i32] undef, i32 %s, 0' % (ag, tr)); out.append('[1 x i32] ' + ag)
            elif re.match(r'^\[(\d) x i32\]$', ty):
                k = int(ty[1]); vals = [v]
                if k > 2: xi_ = xi; vals.append(s.rd(emit, t, 'x%d' % xi)); xi += 1
                ag = 'undef'
                for j in range(k):
                    src = vals[j // 2]; sh = t(); emit('%s = lshr i64 %s, %d' % (sh, src, 32 * (j % 2))); tr = t(); emit('%s = trunc i64 %s to i32' % (tr, sh))
                    a2 = t(); emit('%s = insertvalue %s %s, i32 %s, %d' % (a2, ty, ag, tr, j)); ag = a2
                out.append('%s %s' % (ty, ag))
            else:
                s.report['arg type ' + ty] += 1; out.append('%s %s' % (ty, 'undef'))
        return out

    def store_ret(s, emit, t, v, rt, rext):
        if rt == 'void': return
        if rt == 'ptr': i = t(); emit('%s = ptrtoint ptr %s to i64' % (i, v)); emit('store i64 %s, ptr %%x0' % i)
        elif rt == 'i64': emit('store i64 %s, ptr %%x0' % v)
        elif re.match(r'^i\d+$', rt):
            e = t(); emit('%s = %s %s %s to i64' % (e, 'zext' if rext == 'zeroext' or rt == 'i1' else 'sext', rt, v)); emit('store i64 %s, ptr %%x0' % e)
        elif rt in ('double', 'float'): s.vwr(emit, t, 'd0' if rt == 'double' else 's0', v, rt)
        elif rt == '[2 x i32]' or rt == '{ i32, i32 }':
            a0 = t(); emit('%s = extractvalue %s %s, 0' % (a0, rt, v)); a1 = t(); emit('%s = extractvalue %s %s, 1' % (a1, rt, v))
            z0 = t(); emit('%s = zext i32 %s to i64' % (z0, a0)); z1 = t(); emit('%s = zext i32 %s to i64' % (z1, a1)); h = t(); emit('%s = shl i64 %s, 32' % (h, z1))
            x = t(); emit('%s = or i64 %s, %s' % (x, z0, h)); emit('store i64 %s, ptr %%x0' % x)
        else: s.report['ret type ' + rt] += 1

    def call(s, emit, t, n, a, callee, rt, rext, tail=False):
        if callee in ('__stack_chk_fail',): emit('call void @llvm.trap()'); emit('unreachable'); return True
        crt, crext, cps = s.sig(callee)
        s.need_fn(callee)
        args = s.args_from_regs(emit, t, cps)
        variadic = any(ty == '...' for ty, _ in cps)
        fty = '%s (%s)' % (crt, ', '.join(ty for ty, _ in cps)) if variadic else crt
        if variadic: s.report['variadic call'] += 1
        for r in range(9, 19): pass
        if crt == 'void': emit('call %s @%s(%s)' % (fty, callee, ', '.join(args)))
        else: v = t(); emit('%s = call %s @%s(%s)' % (v, fty, callee, ', '.join(args))); s.store_ret(emit, t, v, crt, crext)
        if tail: s.ret(emit, t, rt, rext); return True
        return False

    def icall(s, emit, t, n, a, reg, acc, rt, rext):
        info = acc.get(a); bt = info[0] if info else None
        target = None
        if bt and bt[0] == 'F':
            z = '_ZTV' + (T.mangle_class(bt[1]) or '')
            so = s.C.vtmap.get(z, {}).get(str(bt[2]))
            if so is not None:
                # the AIR function in that slot of AIR's vtable gives the signature; the pointer comes from the object
                fn = s.air_vslot(z, so)
                if fn: target = (fn, so)
        if not target:
            s.report['indirect call (unknown)'] += 1; s.notes.append('%s %x blr %s %s' % (n, a, reg, bt))
            emit('call void @llvm.trap()'); return False
        fn, so = target
        crt, crext, cps = s.sig(fn)
        # reload the function pointer from the object's AIR vtable: x0 is this
        this = s.rd(emit, t, 'x0'); tp = t(); emit('%s = inttoptr i64 %s to ptr' % (tp, this))
        vt = t(); emit('%s = load ptr, ptr %s' % (vt, tp)); sl = t(); emit('%s = getelementptr i8, ptr %s, i32 %d' % (sl, vt, so))
        fp_ = t(); emit('%s = load ptr, ptr %s' % (fp_, sl))
        args = s.args_from_regs(emit, t, cps)
        if crt == 'void': emit('call %s %s(%s)' % (crt, fp_, ', '.join(args)))
        else: v = t(); emit('%s = call %s %s(%s)' % (v, crt, fp_, ', '.join(args))); s.store_ret(emit, t, v, crt, crext)
        return False

    def air_vslot(s, z, so):
        if not hasattr(s, '_vt'):
            s._vt = {}
            vdir = os.path.join(os.path.dirname(sys.argv[4].rstrip('/')), 'vtables')
            for f in os.listdir(vdir):
                for l in open(os.path.join(vdir, f), encoding='latin-1'):
                    nm = l.split(' = ', 1)[0][1:].strip('"')
                    if nm in s._vt: continue
                    body = l.split(' = ', 1)[1]; mm = re.search(r'\[\d+ x i8\*\] \[', body)
                    if not mm: continue
                    k = mm.end() - 1; d = 0; ents = []; cur = ''
                    for ch in body[k + 1:]:
                        if ch in '([{': d += 1
                        elif ch in ')]}':
                            if d == 0: break
                            d -= 1
                        if ch == ',' and d == 0: ents.append(cur); cur = ''
                        else: cur += ch
                    ents.append(cur)
                    s._vt[nm] = [(re.search(r'@"?([\w$.]+)"?', e).group(1) if re.search(r'@"?([\w$.]+)"?', e) else None) for e in ents][2:]
        e = s._vt.get(z)
        return e[so // 4] if e and so // 4 < len(e) else None

    def ret(s, emit, t, rt, rext):
        if rt == 'void': emit('ret void'); return
        if rt in ('double', 'float'): v, _ = s.vrd(emit, t, 'd0' if rt == 'double' else 's0'); emit('ret %s %s' % (rt, v)); return
        x = s.rd(emit, t, 'x0')
        if rt == 'ptr': p = t(); emit('%s = inttoptr i64 %s to ptr' % (p, x)); emit('ret ptr %s' % p)
        elif rt == 'i64': emit('ret i64 %s' % x)
        elif re.match(r'^i\d+$', rt): tr = t(); emit('%s = trunc i64 %s to %s' % (tr, x, rt)); emit('ret %s %s' % (rt, tr))
        elif rt == '[1 x i32]':
            tr = t(); emit('%s = trunc i64 %s to i32' % (tr, x)); ag = t(); emit('%s = insertvalue [1 x i32] undef, i32 %s, 0' % (ag, tr)); emit('ret [1 x i32] %s' % ag)
        else: s.report['ret type ' + rt] += 1; emit('unreachable')

    # ---- module ---------------------------------------------------------------------------------------------
    def module(s, names):
        bodies = [s.lift(n) for n in names]
        o = ['target datalayout = "e-m:e-p:32:32-p10:8:8-p20:8:8-i64:64-n32:64-S128-ni:1:10:20"', 'target triple = "wasm32-unknown-unknown"', '']
        for a, g in sorted(s.strings.items()):
            b = s.cstring(a) + b'\0'
            o.append('%s = private unnamed_addr constant [%d x i8] c"%s"' % (g, len(b), ''.join(chr(c) if 32 <= c < 127 and c not in (34, 92) else '\\%02X' % c for c in b)))
        for g in sorted(s.globals):
            if g in s.lifted or g in s.sigs or g in s.decls: continue
            o.append('@%s = external global [0 x i8]' % g)
        for d, (rt, rext, ps) in sorted(s.decls.items()):
            if d in s.lifted: continue
            o.append('declare %s%s @%s(%s)' % (rext + ' ' if rext else '', rt, d, ', '.join((ty + (' ' + at.replace('sret', '').replace('byval', '').strip() if at.replace('sret', '').replace('byval', '').strip() else '')) if ty != '...' else '...' for ty, at in ps)))
        o += ['declare void @llvm.trap()'] + sorted(s.intr)
        for ty in ('i32', 'i64'):
            for k in ('ssub', 'sadd', 'uadd'): o.append('declare {%s, i1} @llvm.%s.with.overflow.%s(%s, %s)' % (ty, k, ty, ty, ty))
            o.append('declare %s @llvm.fshr.%s(%s, %s, %s)' % (ty, ty, ty, ty, ty)); o.append('declare %s @llvm.bswap.%s(%s)' % (ty, ty, ty))
        return '\n'.join(o + [''] + bodies) + '\n'

def main():
    dis, fl, layout, tdir, fmf, vtf, macho, syms, out = sys.argv[1:10]
    names = open(fl).read().split()
    allf = sorted(set(names) | set(open(os.environ['CLOSURE']).read().split())) if os.environ.get('CLOSURE') else names
    C = T.Ctx(dis, allf, layout, tdir, fmf, vtf); C.infer(rounds=3)
    L = Lifter(C, macho, syms, allf)
    open(out, 'w').write(L.module(names))
    for k, v in L.report.most_common(): print('  %-40s %d' % (k, v))
    if os.environ.get('NOTES'): open(os.environ['NOTES'], 'w').write('\n'.join(L.notes) + '\n')

if __name__ == '__main__': main()
