# ir_layout.py: armv7 (iOS apcs-gnu) struct layouts from LLVM IR type definitions.
# lib use: T=IRTypes(); T.load(ll_text); T.layout('%"class.avmplus::AvmCore"') -> (size, leaves)
# leaves = sorted list of (offset, kind) for scalar leaves (i8 arrays/padding skipped).
import re


class IRTypes:
    def __init__(s):
        s.defs = {}

    def load(s, txt):
        for m in re.finditer(r'^(%"[^"]+"|%[\w.:$]+) = type (.*)$', txt, re.M):
            s.defs.setdefault(m.group(1), m.group(2).strip())

    def parse(s, t):
        t = t.strip()
        if t in ('opaque',):
            return ('opaque',)
        if t.startswith('<{'):
            return ('struct', True, s.split(t[2:-2]))
        if t.startswith('{'):
            return ('struct', False, s.split(t[1:-1]))
        if t.startswith('['):
            m = re.match(r'\[(\d+) x (.*)\]$', t)
            return ('array', int(m.group(1)), m.group(2))
        if t.startswith('<'):
            m = re.match(r'<(\d+) x (.*)>$', t)
            return ('vec', int(m.group(1)), m.group(2))
        return ('named', t)

    def split(s, body):
        out = []
        d = 0
        cur = ''
        for ch in body:
            if ch in '{[<(':
                d += 1
            if ch in '}]>)':
                d -= 1
            if ch == ',' and d == 0:
                out.append(cur.strip())
                cur = ''
            else:
                cur += ch
        if cur.strip():
            out.append(cur.strip())
        return out

    SC = {
        'i1': (1, 1),
        'i8': (1, 1),
        'i16': (2, 2),
        'i32': (4, 4),
        'i64': (8, 4),
        'float': (4, 4),
        'double': (8, 4),
        'ptr': (4, 4),
        'half': (2, 2),
    }

    def sa(s, t):  # size, align
        p = s.parse(t) if t not in s.SC else None
        if t in s.SC:
            return s.SC[t]
        if p[0] == 'named':
            return s.sa(s.defs[p[1]]) if p[1] in s.defs else (0, 1)
        if p[0] == 'array':
            sz, al = s.sa(p[2])
            return (sz * p[1], al)
        if p[0] == 'vec':
            sz, al = s.sa(p[2])
            return (sz * p[1], min(sz * p[1], 8) if sz * p[1] <= 8 else 4)
        if p[0] == 'struct':
            off = 0
            al = 1
            for f in p[2]:
                fs, fa = s.sa(f)
                if not p[1]:
                    off = (off + fa - 1) // fa * fa
                    al = max(al, fa)
                off += fs
            if not p[1]:
                off = (off + al - 1) // al * al
            return (off, al if not p[1] else 1)
        return (0, 1)

    def leaves(s, t, base=0, out=None):
        if out is None:
            out = []
        if t in s.SC:
            if t != 'i8' and t != 'i1':
                out.append((base, t))
            return out
        p = s.parse(t)
        if p[0] == 'named':
            if p[1] in s.defs:
                s.leaves(s.defs[p[1]], base, out)
            return out
        if p[0] == 'array':
            sz, _ = s.sa(p[2])
            if p[2] in ('i8', 'i1') or p[1] == 0:
                return out
            out.append((base, 'array'))  # clang dumps an array as one line
            return out
        if p[0] == 'struct':
            off = 0
            for f in p[2]:
                fs, fa = s.sa(f)
                if not p[1]:
                    off = (off + fa - 1) // fa * fa
                s.leaves(f, base + off, out)
                off += fs
        return out

    def layout(s, name):
        return s.sa(name)[0], sorted(set(o for o, k in s.leaves(name)))
