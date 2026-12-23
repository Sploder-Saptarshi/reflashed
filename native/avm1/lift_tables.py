# lift_tables.py: builds fp35lift's tables (lift/call/data/sizeof/field/vtable rows) by running it and answering
# the problems it lists, from what this repo's tools found:
#   - FP35 functions AIR lacks (inline getters, templates, the AVM1 code itself): lift rows, typed from the
#     mangled name and, for the result, from what the unoptimized code leaves in w0/x0/d0 before ret;
#   - frame objects: sizeof rows, the FP35 size from AIR's arm64 slice, witnessed by an AIR alloca or index;
#   - fields: field rows from match_fields.py's FP35 -> armv7 pairs, the armv7 path and AIR witness from
#     FieldUse.so's getelementptr records, the value from AIR's typed-pointer field types;
#   - vtables: vtable rows (AIR's vtable of the class);
#   - imports: call rows (noreturn, the stack probe) and data rows.
# lift_tables.py <fp35lift> <fp35 arm64 macho> <armv7 bitcode> <work dir> <roots.txt> [rounds]
#   uses <work>/{dbg_a64.s, fp35fields2.json, fieldmap2.json} (FP35) and $W/facts/
#   writes <work>/fp35.tsv (all rows), <work>/fp35lift.log (the last run's problems), <work>/fp35.bc on success.
import collections
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import find_fields as F

W = os.environ['W']
LIFT, MACHO, BITCODE, WORK, ROOTS = sys.argv[1:6]
ROUNDS = int(sys.argv[6]) if len(sys.argv) > 6 else 12
PREFIX = os.environ.get('PREFIX', 'fp35_')


def canon(n):
    return re.sub(r'(\.\d+)+$', '', n)


def cxx(c):
    return c.split('.', 1)[1] if c.startswith(('class.', 'struct.', 'union.')) else c


# ---- AIR facts ------------------------------------------------------------------------------------------------
def load_field_uses():
    geps = collections.defaultdict(list)  # canon struct -> [(path, offset, member, function)]
    allocs = collections.defaultdict(list)  # canon struct -> [(member, function, 'L'|'X')]
    for f in sorted(os.listdir(os.path.join(W, 'facts/field-uses'))):
        mod = f[:-4]
        cur = None
        for l in open(os.path.join(W, 'facts/field-uses', f)):
            if l.startswith('D '):
                cur = l[2:].strip()
                continue
            if l.startswith('G '):
                p = l[2:].rsplit(' ', 2)
                geps[canon(p[0])].append((p[1], int(p[2]), mod, cur, p[0]))
            elif l.startswith('L ') or l.startswith('X '):
                allocs[canon(l[2:].strip())].append((mod, cur, l[0]))
    return geps, allocs


def load_layout(side):
    out = {}
    d = os.path.join(W, 'facts/layouts', side)
    for f in sorted(os.listdir(d)):
        cur = None
        for l in open(os.path.join(d, f)):
            if l.startswith('S '):
                p = l[2:].rsplit(' ', 4)
                c = canon(p[0])
                cur = None if c in out else c
                if cur:
                    out[c] = {'size': int(p[1]), 'fields': []}
            elif l.startswith('F ') and cur:
                p = l.split(' ', 4)
                out[cur]['fields'].append((int(p[2]), int(p[3]), p[4].strip()))
    return out


def load_typed_fields():
    # module -> exact struct name -> list of field type strings (typed pointers), from llvm-dis-14 output
    # (template instances share a name up to the ".N" suffix, so a type is only looked up in its own module)
    defs = collections.defaultdict(dict)
    for f in sorted(os.listdir(os.path.join(W, 'facts/types'))):
        mod = f[:-4]
        for l in open(os.path.join(W, 'facts/types', f), encoding='latin-1'):
            if ' = type ' not in l or not l.startswith('%'):
                continue
            n, body = l.split(' = type ', 1)
            n = n.strip().lstrip('%').strip('"')
            body = body.strip()
            if body.startswith('<{'):
                body = body[2:-2]
            elif body.startswith('{'):
                body = body[1:-1]
            else:
                continue
            defs[mod].setdefault(n, F.split_fields(body))
    return defs


# ---- FP35 facts -------------------------------------------------------------------------------------------------
class FP35:
    def __init__(s, dis):
        s.funcs = {}
        s.addr = {}
        cur = None
        for l in open(dis):
            if l.endswith(':\n') and not l.startswith(' ') and not l[0].isdigit():
                n = l[:-2]
                cur = n[1:] if n.startswith('_') else n
                s.funcs[cur] = []
                continue
            if cur is None:
                continue
            p = l.rstrip('\n').split('\t')
            if len(p) >= 2 and p[0].endswith(':'):
                s.funcs[cur].append((p[1].strip(), p[2].split(' ;')[0].strip() if len(p) > 2 else ''))
                s.addr.setdefault(cur, []).append(int(p[0][:-1], 16))

    def member_type(s, n, at):
        # the FP35 type of the member whose address the instruction at `at` forms (add xD, xB, #off): the class
        # of the method it is passed to as this, or that parameter's type
        ins, ad = s.funcs.get(n, []), s.addr.get(n, [])
        if at not in ad:
            return None
        i = ad.index(at)
        op, a = ins[i]
        if op != 'add':
            return None
        d = a.split(',')[0].strip()
        held = {d}
        for op2, a2 in ins[i + 1 : i + 10]:
            if op2 == 'mov' and a2.split(',')[1].strip() in held:
                held.add(a2.split(',')[0].strip())
                continue
            if op2 == 'bl' and a2.startswith('_'):
                dm = F.demangle_all([a2.strip()[1:]])[0]
                cls, args = F.parse_sig(dm)
                if cls and '::operator' in dm:
                    cls = dm.split('::operator')[0]  # a conversion operator's own name has ::
                for r in sorted(held):
                    if r[0] != 'x' or not r[1:].isdigit() or int(r[1:]) > 7:
                        continue
                    k = int(r[1:])
                    static = not cls or spilled(s.funcs.get(a2.strip()[1:], [])) == len(args)
                    if not static and k == 0:
                        return cls
                    j = k - (0 if static else 1)
                    if 0 <= j < len(args):
                        t = re.sub(r'\bconst\b', '', args[j]).strip()
                        if t.endswith('&') or t.endswith('*'):
                            return t[:-1].strip()
                return None
            dst = a2.split(',')[0].strip() if a2 else ''
            held.discard(dst)
            if op2 in ('b', 'ret') or op2.startswith('b.'):
                return None
        return None

    def loads_vptr(s, n, at):
        # ldr xA, [xB] followed by a load through xA at a slot offset: the vtable pointer
        ins, ad = s.funcs.get(n, []), s.addr.get(n, [])
        if at not in ad:
            return False
        i = ad.index(at)
        op, a = ins[i]
        m = re.match(r'^(x\d+), \[x\d+\]$', a)
        if op != 'ldr' or not m:
            return False
        for op2, a2 in ins[i + 1 : i + 4]:
            if op2 == 'ldr' and re.search(r'\[' + m.group(1) + r'(, #0x[0-9a-f]+)?\]$', a2):
                return True
        return False

    def call_before(s, n, at):
        # the function the last bl before address at (within 8 instructions) calls
        ins, ad = s.funcs.get(n, []), s.addr.get(n, [])
        if at not in ad:
            return None
        i = ad.index(at)
        for j in range(i, max(-1, i - 8), -1):
            if ins[j][0] == 'bl' and ins[j][1].startswith('_'):
                return ins[j][1][1:]
        return None

    def ret_kind(s, n):
        ins = s.funcs.get(n, [])
        kinds = set()
        for i, (op, _a) in enumerate(ins):
            if op != 'ret':
                continue
            k = None
            for op2, a2 in reversed(ins[max(0, i - 10) : i]):
                if op2.startswith('st') or op2 in ('cmp', 'tst', 'cmn'):
                    continue  # writes no register it names first
                d = a2.split(',')[0].strip() if a2 else ''
                if op2 in ('ldp', 'add', 'mov') and d in ('x29', 'sp'):
                    continue
                if op2 == 'ldp' and 'x29' in a2:
                    continue
                if d == 'x0':
                    k = 'x'
                    break
                if d == 'w0':
                    k = (
                        'i1'
                        if op2 == 'and' and a2.endswith('#0x1')
                        else 'b'
                        if op2 in ('ldrb', 'ldurb')
                        else 'w'
                    )
                    break
                if d == 'd0':
                    k = 'double'
                    break
                if d == 's0':
                    k = 'float'
                    break
                if op2 == 'bl':
                    k = ('call', a2.strip()[1:])
                    break
                if op2 == 'blr':
                    k = 'call'
                    break
            kinds.add(k)
        return kinds


def llvm_param(c):
    c = c.strip()
    if c.endswith('*') or c.endswith('&'):
        return 'ptr', None
    if c in ('bool',):
        return 'i1', None
    if c in ('char', 'signed char', 'unsigned char'):
        return 'i8', None
    if c in ('short', 'unsigned short', 'wchar_t', 'char16_t'):
        return 'i16', None
    if c in ('int', 'unsigned int', 'unsigned'):
        return 'i32', None
    if c in ('long', 'unsigned long'):
        return 'i64', 'i32'
    if c in ('long long', 'unsigned long long'):
        return 'i64', None
    if c in ('float', 'double'):
        return c, None
    if c.startswith('MMgc::GCAPI::GCRef<'):
        return '[1 x i32]', None  # one pointer by value, as armv7 passes it
    if c.startswith('MMgc::GCMember<'):
        return 'ptr', None
    if c in ('ScriptAtom',):
        return 'ptr', None  # a class with a copy constructor: passed by reference (AIR does too)
    return 'i32', None  # an enum, or a one-word class by value (the tool checks)


def fn_type(n, dm, fp):
    cls, args = F.parse_sig(dm)
    re.match(r'^(.*)::operator', dm)
    params = []
    armv = []
    if cls:
        # static or not: the unoptimized prologue spills every argument register it receives
        nint = sum(1 for x in args if x.strip() not in ('float', 'double', '...'))
        if spilled(fp.funcs.get(n, [])) != nint:
            params.append('ptr')
            armv.append('ptr')
    for a in args:
        if a.strip() == '...':
            return None
        t, at = llvm_param(a)
        params.append(t)
        armv.append(at or t)
    if sret(fp.funcs.get(n, [])):
        # a class returned by value: the caller's result object in x8
        t = 'void (%s)' % ', '.join(['ptr sret'] + params)
        a = 'void (%s)' % ', '.join(['ptr sret'] + armv)
        return t, (a if a != t else '-')
    rk = resolved_ret(n, fp, 0)
    if None in rk:
        rk = set()
    if not rk or rk == {'call'}:
        rt = 'void'
    elif rk <= {'x', 'call'}:
        rt = 'ptr'
    # a bool or byte result fills w0 (and, ldrb): returned whole, as i32, since its name cannot say how it extends
    elif rk <= {'w', 'b', 'i1', 'call'}:
        rt = 'i32'
    elif rk <= {'double', 'call'}:
        rt = 'double'
    elif rk <= {'float', 'call'}:
        rt = 'float'
    else:
        rt = 'i32'
    t = '%s (%s)' % (rt, ', '.join(params))
    a = '%s (%s)' % (rt, ', '.join(armv))
    return t, (a if a != t else '-')


_air_ret = None


def air_ret(n):
    # the return type of an AIR function, from the define/declare lines of its modules
    global _air_ret
    if _air_ret is None:
        _air_ret = {}
        for f in os.listdir(os.path.join(W, 'facts/types')):
            for l in open(os.path.join(W, 'facts/types', f), encoding='latin-1'):
                if not l.startswith(('define', 'declare')):
                    continue
                m = re.match(r'^(?:define|declare)\b(.*?) @"?([^"(]+)"?\(', l)
                if not m:
                    continue
                t = m.group(1).split()[-1] if m.group(1).split() else ''
                if m.group(2) not in _air_ret:
                    _air_ret[m.group(2)] = t
    return _air_ret.get(n)


def resolved_ret(n, fp, depth):
    # what n returns, a callee's result returned as is resolved through the callee
    out = set()
    for k in fp.ret_kind(n):
        if not isinstance(k, tuple):
            out.add(k)
            continue
        callee = k[1]
        t = air_ret(callee)
        if t is not None:
            out.add(
                None
                if t == 'void'
                else 'x'
                if t.endswith('*') or t == 'ptr'
                else 'i1'
                if t == 'i1'
                else 'b'
                if t == 'i8'
                else 'double'
                if t == 'double'
                else 'float'
                if t == 'float'
                else 'w'
            )
        elif callee in fp.funcs and depth < 6:
            r = resolved_ret(callee, fp, depth + 1)
            out |= r if r else {None}
        else:
            out.add('call')
    return out


KNOWN_CLASSES = set()


def gcref_result(n, fp, depth):
    # the GCRef<T> type an FP35 function returns by value: the last GCRef it constructs, or what the function whose
    # result it returns returns
    ts = [a.strip()[1:] for op, a in fp.funcs.get(n, []) if op == 'bl']
    for t in reversed(ts):
        d = F.demangle_all([t])[0]
        m = re.match(r'^(MMgc::GCAPI::GCRef<.+>)::GCRef\(', d)
        if m:
            return m.group(1)
        m = re.match(r'^MMgc::GCAPI::(GCRef<.+>) MMgc::\w+::GetThisRef<', d)
        if m:
            return 'MMgc::GCAPI::' + m.group(1)
    k = fp.ret_kind(n)
    for x in k:
        if isinstance(x, tuple) and depth < 4:
            r = gcref_result(x[1], fp, depth + 1)
            if r:
                return r
    # the one GCRef<T> whose methods it calls on the object it returns
    ms = set()
    for t in ts:
        m = re.match(r'^MMgc::GCAPI::GCRef<(.+?)>::(operator|GCRef)', F.demangle_all([t])[0])
        if m:
            ms.add(m.group(1))
    if len(ms) == 1:
        return 'MMgc::GCAPI::GCRef<%s>' % ms.pop()
    # a getter named for the class it returns (GetSecurityContext)
    meth = re.sub(r'\(.*$', '', F.demangle_all([n])[0]).split('::')[-1]
    for c in sorted(KNOWN_CLASSES, key=len, reverse=True):
        if (
            len(c) > 6
            and meth.endswith(c)
            and meth[: -len(c)] in ('Get', 'GetRepaired', 'GetCurrent', 'New', 'Create')
        ):
            return 'MMgc::GCAPI::GCRef<%s>' % c
    return None


def sret(ins):
    # the unoptimized prologue spills x8, the result pointer, before anything reads it
    for op, args in ins[:12]:
        if op in ('bl', 'blr', 'b', 'ret', 'cbz', 'cbnz') or op.startswith('b.'):
            return False
        if op in ('str', 'stur') and args.startswith('x8,') and ('[sp' in args or '[x29' in args):
            return True
        if args.split(',')[0].strip() == 'x8':
            return False
    return False


def sret_type(n, fp, depth=0):
    # the class an sret function returns: what it calls a constructor or assignment of on its result, or the type a
    # conversion operator names
    dm = F.demangle_all([n])[0]
    m = re.search(r'::operator ([\w:<>]+)\(\)', dm)
    if m and not m.group(1).endswith('*'):
        return m.group(1)
    for op, a in fp.funcs.get(n, []):
        if op != 'bl' or not a.startswith('_'):
            continue
        d = F.demangle_all([a.strip()[1:]])[0]
        m = re.match(r'^([\w:]+)::(\w+)\((\1 const&)?\)', d)
        if m and m.group(1).split('::')[-1] == m.group(2):
            return m.group(1)
    if depth < 3:  # it hands its result pointer on to a function that also returns a class by value
        for op, a in fp.funcs.get(n, []):
            c = a.strip()[1:] if op == 'bl' and a.startswith('_') else ''
            if c and sret(fp.funcs.get(c, [])):
                t = sret_type(c, fp, depth + 1)
                if t:
                    return t
    return None


def spilled(ins):
    seen = set()
    for op, args in ins:
        if op in ('bl', 'blr', 'b', 'ret', 'cbz', 'cbnz', 'tbz', 'tbnz') or op.startswith('b.'):
            break
        if op.startswith('st') and '[' in args:
            for r in args.split('[')[0].split(','):
                r = r.strip()
                if r and r[0] in 'wx' and r[1:].isdigit() and int(r[1:]) < 8:
                    seen.add(int(r[1:]))
        if op == 'and' and len(args.split(',')) > 1:
            r = args.split(',')[1].strip()
            if r[:1] in 'wx' and r[1:].isdigit() and int(r[1:]) < 8:
                seen.add(int(r[1:]))
    return len(seen)


# ---- field rows -------------------------------------------------------------------------------------------------
TEMPL = re.compile(
    r'^(MMgc::GCAPI::GCRef|MMgc::GCMember|MMgc::GCMemberBase|MMgc::GCTraceableBase::GCMember|MMgc::GCRoot::GCMember|MMgc::GCWeakRefMember)<(.+)>$'
)


def mangle(n):
    # the start of an Itanium nested name for a plain (non-template) qualified class name
    return '_ZN' + ''.join('%d%s' % (len(x), x) for x in n.split('::'))


def mangle_t(n, arg):
    # the start of the nested name of a method of the template instance n<arg>, arg a plain qualified class
    parts = arg.split('::')
    a = (
        '%d%s' % (len(arg), arg)
        if len(parts) == 1
        else 'N' + ''.join('%d%s' % (len(x), x) for x in parts) + 'E'
    )
    return mangle(n) + 'I' + a + 'E'


def struct_of(t, known):
    m = TEMPL.match(t)
    base = m.group(1) if m else re.sub(r'<.*>$', '', t)
    for pre in ('class.', 'struct.'):
        if pre + base in known:
            return pre + base
    return None


def walk(tdefs, c, path):
    # the type string at path inside struct c (exact name, typed-pointer IR of its module), or None
    ty = '%' + c
    for k in path:
        n = ty.lstrip('%').strip('"') if ty.startswith('%') else None
        if n and n in tdefs:
            fs = tdefs[n]
            if k >= len(fs):
                return None
            ty = fs[k]
            continue
        m = re.match(r'^\[(\d+) x (.*)\]$', ty)
        if m:
            ty = m.group(2)
            continue
        return None
    return ty


def unwrap(tdefs, ty):
    # a member that wraps one scalar (GCMember, GCRef) is that scalar
    for _ in range(6):
        if ty.startswith('%') and not ty.endswith('*'):
            n = ty.lstrip('%').strip('"')
            fs = tdefs.get(n)
            if fs and len(fs) == 1:
                ty = fs[0]
                continue
        m = re.match(r'^\[1 x (.*)\]$', ty)
        if m:
            ty = m.group(1)
            continue
        break
    return ty


def ptr_name(ty):
    t = ty[:-1].strip()
    if t.endswith('*'):
        return 'void*'
    if t.startswith('%'):
        return cxx(canon(t.lstrip('%').strip('"')))
    return {
        'i8': 'char',
        'i16': 'short',
        'i32': 'int',
        'i64': 'long long',
        'double': 'double',
        'float': 'float',
    }.get(t, 'void')


WIDTH = [
    ('LDRSW', 4),
    ('LDURSW', 4),
    ('BB', 1),
    ('HH', 2),
    ('SB', 1),
    ('SH', 2),
    ('X', 8),
    ('W', 4),
    ('D', 8),
    ('S', 4),
    ('Q', 16),
]


def op_width(op):
    m = re.match(r'^(LD|ST)U?R(.*?)(ui|i|roX|roW|pre|post)$', op) or re.match(
        r'^(LD|ST)P(.*?)(i|pre|post)$', op
    )
    if not m:
        return None
    mid = m.group(2)
    if op.startswith('LDRSW') or op.startswith('LDURSW'):
        return 4
    for k, w in WIDTH:
        if mid == k or mid.endswith(k):
            return w
    return None


# ---- the loop -------------------------------------------------------------------------------------------------
def write(rows, path):
    with open(path, 'w') as f:
        for k in sorted(rows, key=lambda k: (k[0], k[1])):
            f.write('\t'.join([k[0], k[1]] + list(rows[k])) + '\n')


def main():
    fp = FP35(os.path.join(WORK, 'dbg_a64.s'))
    air_def = set()
    for l in open(os.path.join(W, 'facts/symbols.tsv')):
        p = l.rstrip('\n').split('\t')
        if len(p) == 3 and p[1] == 'D':
            air_def.add(p[2])
    geps, allocs = load_field_uses()
    a64 = load_layout('arm64')
    v7 = load_layout('armv7')
    tdefs = load_typed_fields()
    fmap = json.load(open(os.path.join(WORK, 'fieldmap2.json')))
    rows = {}
    skip = set()

    def add(kind, key, armv7, value, witness, note):
        if (kind, key) not in rows and (kind, key) not in skip:
            rows[(kind, key)] = (armv7, value, witness, note)
            return True
        return False

    for k, n in (
        ('__stack_chk_fail', 'noreturn'),
        ('__clang_call_terminate', 'noreturn'),
        ('_Unwind_Resume', 'unwinding: AIR builds without exceptions'),
    ):
        add('call', k, '-', 'trap', '-', n)
    # the Debugger's assert message: logged, and the code goes on, as in FP35 (native/platform/script/avm1.c)
    add('call', '_Z12mpi_debugstrPKc', '-', 'void (ptr)', '-', 'a failed FP35 debug assert: logged')
    if os.environ.get('FP35_SOFT_CHECKS'):  # diagnosis only: report a failed stack check instead of stopping
        rows.pop(('call', '__stack_chk_fail'), None)
        add('call', '__stack_chk_fail', '-', 'void ()', '-', 'diagnosis: logged')
    add('call', '__chkstk_darwin', '-', 'probe', '-', 'stack probe')
    for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'calls.tsv')):
        if l.startswith('#') or not l.strip():
            continue
        p = l.rstrip('\n').split('\t')
        add(p[0], p[1], p[2], p[3], p[4], p[5])
    add('data', '__stack_chk_guard', '-', 'word', '-', 'stack protector guard')
    for r in open(ROOTS).read().split():
        if r in air_def:
            add('lift', r, '-', '-', '-', 'AVM1: AIR has a stub')
        else:
            t = fn_type(r, F.demangle_all([r])[0], fp)
            if t:
                add('lift', r, t[1], t[0], '-', 'AVM1')
    tsv = os.path.join(WORK, 'fp35.tsv')
    out = os.path.join(WORK, 'fp35.bc')
    known = set(v7) | set(canon(n) for d in tdefs.values() for n in d)
    KNOWN_CLASSES.update(cxx(k) for k in known if '::' not in cxx(k))
    lmap = json.load(open(os.path.join(W, 'facts/layouts', 'map.json')))
    unresolved = collections.Counter()

    def map_off(c, off, depth=0):
        e = fmap.get(c, {}).get(str(off))
        if e:
            return e[0]
        lay = v7.get(c)
        if (
            depth < 4
            and lay
            and lay['fields']
            and lay['fields'][0][0] == 0
            and lay['fields'][0][2].startswith('%')
        ):
            # a member of the base class at offset 0 (both builds put it first): that class's map
            b = canon(lay['fields'][0][2].lstrip('%').strip('"'))
            # (below the first mapped member that lies past the base class)
            ks = [int(k) for k, v in fmap.get(c, {}).items() if v[0] >= lay['fields'][0][1]]
            if b in v7 and (not ks or off < min(ks)):
                r = map_off(b, off, depth + 1)
                if r is not None:
                    return r
        e = lmap.get(c)
        if e:
            lv = {l[0]: l[1] for l in e['leaves']}
            fm = fmap.get(c, {})
            if all(lv.get(int(k)) == v[0] for k, v in fm.items()) and off in lv:
                return lv[off]
        return None

    fixes = {}
    fixfn = {}
    sizefix = {}
    fx = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'layout_fixes.tsv')
    for l in open(fx):
        if l.startswith('#') or not l.strip():
            continue
        p = l.rstrip('\n').split('\t')
        if p[0] == 'field':
            fixes[(p[1], int(p[2], 16))] = (p[3], p[4], p[6])
            fixfn[(p[1], int(p[2], 16))] = p[5]
        else:
            sizefix[p[1]] = (p[2], p[5], p[6])

    def interp(c, off, width, fpop, mtype, taken=False):
        # an FP35 member no shared function maps: between the AIR places of the mapped members on either side,
        # the one AIR field of its kind (its size and int or float, or the class FP35 passes it as)
        fm = dict(fmap.get(c, {}))
        lay = v7.get(c)
        if not lay:
            return None
        # the rows already made for the type are anchors too
        tyn = cxx(c)
        for (kind, key), r in list(rows.items()):
            if kind != 'field' or not key.startswith(tyn + '+0x') or not r[0].startswith(c + ':'):
                continue
            top = r[0].split(':', 1)[1].split('.')[0]
            if top.isdigit() and int(top) < len(lay['fields']):
                fm.setdefault(str(int(key.split('+0x')[1], 16)), [lay['fields'][int(top)][0]])
        if not fm:
            return None
        ks = sorted(int(k) for k in fm)
        lo = max((k for k in ks if k < off), default=None)
        hi = min((k for k in ks if k > off), default=None)
        if lo is None or hi is None:
            return None
        alo, ahi = fm[str(lo)][0], fm[str(hi)][0]
        cand = []
        between = [(o, sz, t.strip()) for o, sz, t in lay['fields'] if alo <= o <= ahi]
        if (
            len(between) > 2
            and len(set((sz, t) for o, sz, t in between)) == 1
            and (hi - lo) % (len(between) - 1) == 0
        ):
            step = (hi - lo) // (len(between) - 1)  # a run of like members, at a fixed step in each build
            if (off - lo) % step == 0:
                return between[(off - lo) // step][0]
        for o, sz, t in lay['fields']:
            if not alo < o < ahi:
                continue
            t = t.strip()
            if mtype is not None:
                n = cxx(canon(t.lstrip('%').strip('"'))) if t.startswith('%') else ''
                if n and (n == mtype.split('<')[0] or TEMPL.match(mtype) and TEMPL.match(n + '<x>')):
                    cand.append(o)
            elif taken:
                if t.startswith('%') and not t.endswith('*'):
                    cand.append(o)
            elif width:
                fl = t in ('double', 'float')
                if fl != fpop:
                    continue
                if sz == width or (width == 8 and not fpop and sz == 4 and t in ('ptr', 'i32')):
                    cand.append(o)
        if len(cand) == 1:
            return cand[0]
        if cand and off - lo <= 8:
            return cand[0]  # right after the member before it
        if cand and hi - off <= 8:
            return cand[-1]  # right before the member after it
        return None

    def field_row(ty, off, width, taken, fn, mtype=None, fpop=False):
        c = struct_of(ty, known)
        if (ty, off) in fixes:
            path, val, ev = fixes[(ty, off)]
            if path == 'absent':
                return ('-', 'absent', fn + ' -', ev)
            for pth, o, mod, af, ex in geps.get(c, []):
                if pth == path and walk(tdefs[mod], ex, [int(x) for x in path.split('.')]) is not None:
                    return ('%s:%s' % (c, path), val, '%s %s:%s' % (fn, mod, af), 'layout_fixes: ' + ev)
            return None
        if not c:
            return None
        tm = TEMPL.match(ty)
        if tm and off == 0:  # GCRef<T> and friends: one pointer to T
            best = None
            for path, o, mod, af, ex in geps.get(c, []):
                if o == 0 and re.match(r'^0(\.0)*$', path) and (best is None or len(path) < len(best[0])):
                    best = (path, mod, af)
            if best:
                return (
                    '%s:%s' % (c, best[0]),
                    'ptr:' + tm.group(2),
                    '%s %s:%s' % (fn, best[1], best[2]),
                    'one pointer',
                )
            return None
        mo = map_off(c, off)
        if mo is None and (taken or width):
            mo = interp(c, off, width, fpop, mtype if taken else None, taken)
        if os.environ.get('FP35DBG') == '%s+0x%x' % (ty, off):
            print(
                'DBG',
                ty,
                hex(off),
                c,
                'mo',
                mo,
                'mtype',
                mtype,
                'taken',
                taken,
                'geps at mo',
                [g[:2] for g in geps.get(c, []) if g[1] == mo][:5],
            )
        if mo is None:
            return None
        best = None
        for path, o, mod, af, ex in geps.get(c, []):
            if o != mo:
                continue
            pth = [int(x) for x in path.split('.')]
            lt = walk(tdefs[mod], ex, pth)
            if lt is None:
                continue
            u = unwrap(tdefs[mod], lt)
            is_obj = u.startswith('%') and not u.endswith('*') or u.startswith('[')
            if taken:
                agg = lt.startswith('%') and not lt.endswith('*')
                if not agg:
                    continue
                an = cxx(canon(lt.lstrip('%').strip('"')))
                # FP35's name for it: AIR's names of template instances lack the arguments
                if mtype and mtype.split('<')[0] == an:
                    val = 'obj:' + mtype
                elif TEMPL.match(an + '<x>'):
                    # a GC wrapper member that FP35 passes as another wrapper of the same pointee
                    tm2 = TEMPL.match(mtype or '')
                    # the pointee from the wrapper's own pointer, in AIR's typed IR
                    pt = tm2.group(2) if tm2 else ptr_name(u) if u.endswith('*') else None
                    if not pt or pt in ('void', 'void*', 'char'):
                        continue
                    val = 'obj:%s<%s>' % (an, pt)
                else:
                    val = 'obj:' + an
            else:
                if is_obj:
                    continue
                if u.endswith('*'):
                    val = 'ptr:' + ptr_name(u)
                elif u in ('i32',) and width == 8:
                    val = 'word'
                else:
                    val = '-'
            wit = '%s %s:%s' % (fn, mod, af)
            if taken:
                while len(pth) > 1 and pth[-1] == 0:  # the member itself, not what it starts with
                    up = walk(tdefs[mod], ex, pth[:-1])
                    if not up or not up.startswith('%') or up.endswith('*'):
                        break
                    pth = pth[:-1]
                    wit = wit.rstrip('~') + '~'
                    upn = cxx(canon(up.lstrip('%').strip('"')))
                    if TEMPL.match(upn + '<x>') and val.startswith('obj:') and TEMPL.match(val[4:]):
                        val = 'obj:%s<%s>' % (upn, TEMPL.match(val[4:]).group(2))
                    elif not TEMPL.match(upn + '<x>'):
                        val = 'obj:' + upn
            cand = (len(pth), '%s:%s' % (c, '.'.join(map(str, pth))), val, wit)
            if best is None or cand[0] < best[0]:
                best = cand
        if not best:
            # no AIR code reaches that member: its path from the layout, witnessed by a function that uses the type
            pth = []
            sc = c
            rel = mo
            for _ in range(6):  # down through the members (base classes first) that hold it
                lay = v7.get(sc)
                if not lay:
                    pth = None
                    break
                hit = next(
                    (
                        (i, o, t.strip())
                        for i, (o, sz, t) in enumerate(lay['fields'])
                        if o <= rel < o + max(sz, 1)
                    ),
                    None,
                )
                if not hit:
                    pth = None
                    break
                pth.append(hit[0])
                if hit[1] == rel and (not taken or True):
                    if hit[1] == rel and (len(pth) > 0):
                        break
                if not hit[2].startswith('%'):
                    pth = None
                    break
                sc, rel = canon(hit[2].lstrip('%').strip('"')), rel - hit[1]
            if not pth:
                return None
            for path, o, mod, af, ex in geps.get(c, []):
                lt = walk(tdefs[mod], ex, pth)
                if lt is None:
                    continue
                if taken:
                    if not (lt.startswith('%') and not lt.endswith('*')):
                        return None
                    an = cxx(canon(lt.lstrip('%').strip('"')))
                    tm2 = TEMPL.match(mtype or '')
                    if mtype and mtype.split('<')[0] == an:
                        val = 'obj:' + mtype
                    elif TEMPL.match(an + '<x>'):
                        u2 = unwrap(tdefs[mod], lt)
                        pt = tm2.group(2) if tm2 else ptr_name(u2) if u2.endswith('*') else None
                        if not pt or pt in ('void', 'void*', 'char'):
                            return None
                        val = 'obj:%s<%s>' % (an, pt)
                    else:
                        val = 'obj:' + an
                else:
                    u = unwrap(tdefs[mod], lt)
                    if u.startswith('%') and not u.endswith('*'):
                        return None
                    val = (
                        'ptr:' + ptr_name(u)
                        if u.endswith('*')
                        else 'word'
                        if u == 'i32' and width == 8
                        else '-'
                    )
                return (
                    '%s:%s' % (c, '.'.join(map(str, pth))),
                    val,
                    '%s %s:%s~' % (fn, mod, af),
                    'between mapped members',
                )
            return None
        return (best[1], best[2], best[3], 'fieldmatch')

    vt_mods = {}
    for f in os.listdir(os.path.join(W, 'facts/vtables')):
        for l in open(os.path.join(W, 'facts/vtables', f), encoding='latin-1'):
            m = re.match(r'^@(_ZTV\S+) = ', l)
            if m:
                vt_mods.setdefault(m.group(1), f[:-4])

    def vtable_of(ty):
        parts = ty.split('::')
        sym = '_ZTV' + (
            '%d%s' % (len(ty), ty)
            if len(parts) == 1
            else 'N' + ''.join('%d%s' % (len(x), x) for x in parts) + 'E'
        )
        return '%s:%s' % (vt_mods[sym], sym) if sym in vt_mods else None

    def base_row(ty, want, fn):
        # ty is passed where its base class want is expected: in AIR's struct, element 0 is (or starts with) want
        c = struct_of(ty, known)
        if not c:
            return None
        for _mod, d in tdefs.items():
            e = walk(d, c, [0]) if c in d else None
            if not e or not e.startswith('%') or e.endswith('*'):
                continue
            t, ok = e, False
            for _ in range(8):
                if not t.startswith('%') or t.endswith('*'):
                    break
                if cxx(canon(t.lstrip('%').strip('"'))) in (want, want.split('<')[0]):
                    ok = True
                    break
                t = walk(d, t.lstrip('%').strip('"'), [0]) or ''
            if not ok:
                return None
            # every level down to want needs its row, each witnessed by an FP35 function that uses it as its base:
            # this one for the first, the constructor of each inner class (which calls its base's) for the rest
            lv, t = [], c
            while True:
                e2 = walk(d, t, [0]) or ''
                if not e2.startswith('%') or e2.endswith('*'):
                    break
                lv.append((t, e2.lstrip('%').strip('"')))
                if cxx(canon(e2.lstrip('%').strip('"'))) in (want, want.split('<')[0]):
                    break
                t = e2.lstrip('%').strip('"')
            out = []
            arg = TEMPL.match(ty)

            def fname(n):  # FP35's name of an AIR class: AIR's names of template instances lack the arguments
                return n + '<' + arg.group(2) + '>' if arg and TEMPL.match(n + '<x>') else n

            for i, (t, e2) in enumerate(lv):
                ct, ce = canon(t), canon(e2)
                if i == 0:
                    w = fn if ((ty + '+0x0000'), fn) not in tried_w else None
                elif arg and TEMPL.match(fname(cxx(ct))):
                    # a method of that wrapper instance that hands its this to the next wrapper's methods
                    pre = mangle_t(cxx(ct), arg.group(2))
                    nxt = mangle_t(cxx(ce), arg.group(2)) if TEMPL.match(cxx(ce) + '<x>') else None
                    key = fname(cxx(ct)) + '+0x0000'
                    w = next(
                        (
                            f
                            for f in sorted(fp.funcs)
                            if f.startswith(pre)
                            and nxt
                            and not re.match(r'[CD][0-2]E', f[len(pre) :])
                            and (key, f) not in tried_w
                            and any(
                                op == 'bl' and a.strip()[1:].startswith(nxt) and a.strip()[1:] in fp.funcs
                                for op, a in fp.funcs[f]
                            )
                        ),
                        None,
                    )
                    # the witness's own call must resolve, so lift what it calls
                    for op, a in fp.funcs.get(w, []) if w else []:
                        c2 = a.strip()[1:] if op == 'bl' else ''
                        if (
                            c2.startswith(nxt)
                            and c2 not in air_def
                            and ('lift', c2) not in rows
                            and ('call', c2) not in rows
                        ):
                            t2 = fn_type(c2, F.demangle_all([c2])[0], fp)
                            if t2:
                                add('lift', c2, t2[1], t2[0], '-', 'a witness calls it')
                else:
                    w = next((f for f in fp.funcs if re.match(re.escape(mangle(cxx(ct))) + r'C2E', f)), None)
                g = [x for x in geps.get(ct, []) if x[0] == '0'] or geps.get(ct, [])
                if not w and i > 0:
                    # no FP35 function shows the inner levels: the outer one holds what is wanted at its start
                    c0 = canon(lv[0][0])
                    full = '.'.join(['0'] * len(lv))
                    g0 = [x for x in geps.get(c0, []) if x[0] == full] or geps.get(c0, [])
                    if not g0 or i == 0:
                        return None
                    pth, o, gm, af, ex = g0[0]
                    return [
                        (
                            ty,
                            (
                                '%s:%s' % (c0, full),
                                'obj:' + want,
                                '%s %s:%s%s' % (fn, gm, af, '' if pth == full else '~'),
                                'base class ' + want,
                            ),
                        )
                    ]
                if not w:
                    return None
                if not g:  # no AIR code names this level: a base class at the same address
                    out.append(
                        (
                            ty if i == 0 else fname(cxx(ct)),
                            (
                                '-',
                                'base:' + (want if cxx(ce) == want.split('<')[0] else fname(cxx(ce))),
                                w + ' -',
                                'base class no AIR code names',
                            ),
                        )
                    )
                    continue
                pth, o, gm, af, ex = g[0]
                out.append(
                    (
                        ty if i == 0 else fname(cxx(ct)),
                        (
                            '%s:0' % ct,
                            'obj:' + (want if cxx(ce) == want.split('<')[0] else fname(cxx(ce))),
                            '%s %s:%s%s' % (w, gm, af, '' if pth == '0' else '~'),
                            'base class ' + cxx(ce),
                        ),
                    )
                )
            return out
        return None

    for (ty, off), fn in sorted(fixfn.items()):  # struct layouts that changed between AIR 32 and FP 35
        row = field_row(ty, off, 0, False, fn)
        if row:
            add('field', '%s+0x%04x' % (ty, off), *row)
        else:
            print('layout_fixes: no AIR witness for %s+0x%x' % (ty, off))
    for ty, (size, fn, ev) in sizefix.items():
        c = struct_of(ty, known)
        if c in allocs:
            mod, af, _ = allocs[c][0]
            add('sizeof', ty, c, size, '%s %s:%s' % (fn, mod, af), 'layout_fixes: ' + ev)
        else:
            print('layout_fixes: no AIR alloca of %s' % ty)
    fixtried = set()
    tried_w = set()
    deferred = {}
    for rnd in range(ROUNDS):
        write(rows, tsv)
        r = subprocess.run(
            [LIFT, MACHO, BITCODE, out, tsv, '--prefix', PREFIX], capture_output=True, text=True
        )
        log = r.stderr + r.stdout
        open(os.path.join(WORK, 'fp35lift.log'), 'w').write(log)
        if r.returncode == 0:
            print('round %d: lifted. %s' % (rnd, r.stdout.strip()[:200]))
            return
        probs = [l for l in log.split('\n') if l.startswith('fp35lift: ')]
        added = 0
        # a vtable row whose witness cannot type the call yet: held back until the rows it needs are in
        m = re.search(r'^fp35lift: \S+?: (\S+): FP35 witness \S+ does not read the vtable pointer', log, re.M)
        if m and ('vtable', m.group(1)) in rows:
            deferred[('vtable', m.group(1))] = rows.pop(('vtable', m.group(1)))
            print('round %d: holding back the vtable row of %s' % (rnd, m.group(1)))
            continue
        # a resolution failure (a sizeof or field row the witnesses do not bear out): drop that row, keep it out
        m = re.search(r'^fp35lift: \S+?: (\S+?): (?:FP35|AIR) witness', log, re.M) or re.search(
            r'^fp35lift: \S+?: (\S+?): (?:write the key|bad|an absent|.* is no member|.* is not one scalar|.* is no member object)',
            log,
            re.M,
        )
        if m:
            k = m.group(1)
            hit = [x for x in rows if x[1] == k and x[0] in ('sizeof', 'field')]
            for x in hit:
                if rows[x][3].startswith('base class'):  # try that row again with another witness
                    tried_w.add((x[1], rows[x][2].split(' ')[0]))
                    del rows[x]
                    continue
                del rows[x]
                ty, _, off = x[1].rpartition('+')
                if x[0] == 'field' and (ty, int(off[2:] or '0', 16)) in fixes:
                    fixtried.add(x[1])
                    continue  # retried with a later witness
                skip.add(x)
            print('round %d: dropped %s (%s)' % (rnd, k, log.strip().split('\n')[0][-120:]))
            continue
        for l in probs:
            m = re.search(r'calls (\S+), which AIR does not define and no lift or call row covers', l)
            if m:
                n = m.group(1)
                if n in fp.funcs:
                    t = fn_type(n, F.demangle_all([n])[0], fp)
                    if t:
                        added += add('lift', n, t[1], t[0], '-', 'called by lifted code')
                    if t and 'sret' in t[0]:
                        rt = sret_type(n, fp)
                        if rt:
                            add('result', n, '-', rt, '-', 'a class returned by value, in x8')
                        else:
                            print('no result type for', n)
                continue
            m = re.search(
                r'^fp35lift: (\S+): 0x([0-9a-f]+) (\S+) [^:]*: no field row for (.+)\+0x([0-9a-f]+)(, whose address is taken)?$',
                l,
            )
            if m:
                fn, at, op, ty, off, taken = (
                    m.group(1),
                    int(m.group(2), 16),
                    m.group(3),
                    m.group(4),
                    int(m.group(5), 16),
                    bool(m.group(6)),
                )
                if off == 0 and not taken and fp.loads_vptr(fn, at):
                    vt = vtable_of(ty)
                    if vt:
                        added += add(
                            'vtable',
                            ty,
                            vt,
                            '-',
                            fn,
                            'virtual calls go to the slot of the same function in AIR',
                        )
                    else:
                        unresolved[(ty, off)] += 1
                    continue
                row = field_row(
                    ty,
                    off,
                    op_width(op),
                    taken,
                    fn,
                    fp.member_type(fn, at) if taken else None,
                    op.startswith(('LDRD', 'STRD', 'LDURD', 'STURD', 'LDRS', 'STRS'))
                    and not op.startswith('LDRSW'),
                )
                if row:
                    added += add('field', '%s+0x%04x' % (ty, off), *row)
                else:
                    unresolved[(ty, off)] += 1
                continue
            m = re.search(
                r'^fp35lift: (\S+): \S+ \S+ [^:]*: passes a pointer to (.+?)\* to (\S+), whose parameter \d+ is a (.+)\*$',
                l,
            )
            if m and TEMPL.match(m.group(4)) and TEMPL.match(m.group(4)).group(2) == m.group(2):
                # the address of a T* slot passed for a GCMember<T>* or GCRef<T>*: the wrapper is one pointer to T,
                # as the wrapper's own method (the callee) shows
                # (a GCMember is its GCMemberBase, which is its GCRef: those rows come from the members' own methods)
                if m.group(4).startswith('MMgc::GCAPI::GCRef<'):
                    row = field_row(m.group(4), 0, 8, False, m.group(3))
                    if row:
                        added += add('field', '%s+0x0000' % m.group(4), *row)
                    else:
                        unresolved[(m.group(4), 0)] += 1
                continue
            m = re.search(
                r'^fp35lift: (\S+): \S+ \S+ [^:]*: passes a pointer to (.+?) to \S+, whose parameter \d+ is a (.+)\*$',
                l,
            )
            if m and (m.group(2), 0) not in fixes and not m.group(2).endswith('*'):
                for t, row in base_row(m.group(2), m.group(3), m.group(1)) or []:
                    if (t, 0) not in fixes:
                        added += add('field', '%s+0x0000' % t, *row)
                continue
            if m and (m.group(2), 0) in fixes:
                k = '%s+0x0000' % m.group(2)
                if (k, m.group(1)) not in fixtried and ('field', k) not in rows:
                    fixtried.add((k, m.group(1)))
                    fixfn[(m.group(2), 0)] = m.group(1)
                    row = field_row(m.group(2), 0, 0, False, m.group(1))
                    if row:
                        added += add('field', k, *row)
                continue
            m = re.search(
                r'^fp35lift: (\S+): 0x([0-9a-f]+) .*: x0 is read whole, but only its low 32 bits are defined',
                l,
            )
            if m:
                callee = fp.call_before(m.group(1), int(m.group(2), 16))
                t = callee and gcref_result(callee, fp, 0)
                if t:
                    added += add('result', callee, '-', t, '-', 'returns a one-pointer object by value')
                continue
            m = re.search(
                r'^fp35lift: (\S+): .*the frame object at -?\d+ is a (.+), which no sizeof row describes', l
            )
            if m and TEMPL.match(m.group(2)):
                fn, ty = m.group(1), m.group(2)
                c = struct_of(ty, known)
                if c and c in allocs:
                    mod, af, _ = allocs[c][0]
                    added += add('sizeof', ty, c, '8', '%s %s:%s' % (fn, mod, af), 'one pointer')
                continue
            m = re.search(
                r'^fp35lift: (\S+): .*the frame object at -?\d+ is a (.+), which no sizeof row describes', l
            )
            if m:
                fn, ty = m.group(1), m.group(2)
                for pre in ('class.', 'struct.'):
                    c = pre + ty
                    if c in allocs and c in a64:
                        mod, af, _ = allocs[c][0]
                        added += add(
                            'sizeof',
                            ty,
                            c,
                            str(a64[c]['size']),
                            '%s %s:%s' % (fn, mod, af),
                            "arm64 size from AIR's arm64 slice",
                        )
                        break
                continue
        if not added and deferred:  # nothing more to add: the held-back rows go in again
            for k, v in list(deferred.items()):
                rows[k] = v
                del deferred[k]
                added += 1
            if rnd > ROUNDS - 3:
                added = 0
        print(
            'round %d: %d problems, %d rows added (%d rows), %d field rows unresolved'
            % (rnd, len(probs), added, len(rows), len(unresolved))
        )
        if not added:
            break
    c = collections.Counter(
        re.sub(r'0x[0-9a-f]+|-?\d+|_Z\w+', 'N', l.split(': ', 3)[-1])
        for l in open(os.path.join(WORK, 'fp35lift.log'))
        if l.startswith('fp35lift: ')
    )
    for k, v in c.most_common(25):
        print('  %4d %s' % (v, k[:150]))
    for k, v in unresolved.most_common(30):
        print('  unresolved %s+0x%x' % k)


main()
