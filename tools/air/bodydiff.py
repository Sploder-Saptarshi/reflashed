# bodydiff.py <ours: .abc, lcabc.py's avmglue_abc.c, or module .ll> <fp35 binary> <avmglue|builtin> [Class[.member] ...]: the ActionScript that differs.
# Compares the code of every method the player classes of AIR (after lcabc.py) and of Flash Player 35 both have, by class and
# member name; without names it lists the members, with them it prints both listings. apidiff.py compares only the names and
# signatures. Kinds of difference: code, native (AIR has code where Flash Player has C++), as3 (the other way round).
#   python3 -I tools/air/bodydiff.py $W/pl/lc/avmglue_abc.c <FP35 binary> avmglue flash.events.FocusEvent.toString
import difflib, os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import abcedit, apidiff
K = ['slot', 'method', 'getter', 'setter', 'class', 'function', 'const']
def members(a):
    out = {}
    for c in a.classes:
        n = (a.pkg(c.name) + '.' if a.pkg(c.name) else '') + a.local(c.name)
        out[n, 'constructor', ''] = c.iinit; out[n, 'static init', ''] = c.cinit
        for st, tt in (('', c.traits), ('static ', c.ctraits)):
            for t in tt:
                if t.kind in (1, 2, 3): out[n, a.local(t.name), st + K[t.kind]] = t.b
    for i, tt in a.scripts:
        for t in tt:
            if t.kind == 1: out['(script)', a.local(t.name), 'function'] = t.b
    return out
def listing(a, m):   # without offsets, debug information and namespaces
    out = [a.sig(m)]
    if m not in a.body_of: return out + ['native']
    lines = [l for l in a.dis(a.body_of[m].code)]; pos = {}
    keep = [l for l in lines if not re.match(r' *\d+ (debug|debugline|debugfile|nop)\b', l)]
    for i, l in enumerate(keep): pos[int(l.split()[0])] = i
    offs = [int(l.split()[0]) for l in keep]
    def tgt(m_):
        t = int(m_.group(1)); return '-> @%d' % next((i for i, o in enumerate(offs) if o >= t), len(offs))
    strip = lambda l: re.sub(r'(private |internal |protected |static_protected |[\w./:-]*::)', '', l)
    return out + [strip(re.sub(r'-> (\d+)', tgt, l.split(None, 1)[1])) for l in keep]
def norm(l):   # jump targets move when a line is added: not a difference of their own
    return re.sub(r'@\d+', '@', l)
def raw(f, nm):   # an ABC file, or lcabc.py's C file, or a module's IR
    if f.endswith('.ll'):
        import abcdump; return bytes(abcdump.ir_bytes(f, '_ZN7avmplus8NativeID16%s_abc_dataE' % nm))
    if f.endswith('.c'):
        s = open(f).read(); s = s[s.index('unsigned char'):]; return bytes(map(int, re.findall(r'\d+', s[s.index('{'):])))
    return open(f, 'rb').read()
if __name__ == '__main__':
    ours = abcedit.Abc(raw(sys.argv[1], sys.argv[3]))
    nm = sys.argv[3]; fp = abcedit.Abc(apidiff.macho_bytes(sys.argv[2], '__ZN7avmplus8NativeID16%s_abc_dataE' % nm, '__ZN7avmplus8NativeID18%s_abc_lengthE' % nm))
    A, B = members(ours), members(fp); want = sys.argv[4:]; n = 0
    for k in sorted(set(A) & set(B)):
        full = k[0] + '.' + k[1]
        if want and not any(full == w or k[0] == w for w in want): continue
        a, b = listing(ours, A[k]), listing(fp, B[k])
        if [norm(x) for x in a] == [norm(x) for x in b]: continue
        n += 1; kind = 'native' if b[-1] == 'native' and a[-1] != 'native' else 'as3' if a[-1] == 'native' and b[-1] != 'native' else 'code'
        d = [l for l in difflib.unified_diff(b, a, lineterm='', n=2 if want else 0)][2:]
        print('%-7s %s %s (%d lines)' % (kind, full, k[2], len(d)))
        if want: print('\n'.join('    ' + l for l in d))
    print(n, 'members differ')
