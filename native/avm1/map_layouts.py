# map_layouts.py <layout dir> <out.json>: the arm64 -> armv7 field offset map from AIR's two bitcode builds.
# <layout dir>/arm64/<module>.txt and armv7/<module>.txt are LayoutDump.so output for the same module from the arm64 and
# armv7 slices (same source, so each struct has the same fields in both). Struct names lose their per-module
# ".N" suffix; variants of one name that differ are kept apart by their field types.
# out.json: { name: { "s64": size, "s32": size, "leaves": [[off64, off32, size64, size32, kind], ...] } }
#   leaves are the scalar fields with nested structs and arrays expanded (kind: ptr, i8..i64, float, double, vector),
#   so an access at arm64 offset X in a struct maps to the leaf holding X.
import json
import os
import re
import sys


def load(path):
    structs = {}
    cur = None
    for l in open(path):
        l = l.rstrip('\n')
        if l.startswith('S '):
            p = l[2:].rsplit(' ', 4)
            cur = structs[p[0]] = {'size': int(p[1]), 'fields': []}
        elif l.startswith('F '):
            p = l.split(' ', 4)
            cur['fields'].append((int(p[2]), int(p[3]), p[4]))
    return structs


def canon(n):
    return re.sub(r'(\.\d+)+$', '', n)


def leaves(structs, name, base, out, depth=0):
    for off, sz, ty in structs[name]['fields']:
        expand(structs, ty, base + off, sz, out, depth)


def expand(structs, ty, off, sz, out, depth):
    if ty.startswith('%'):
        n = ty[1:]
        if n in structs and depth < 40:
            leaves(structs, n, off, out, depth + 1)
        else:
            out.append((off, sz, 'opaque'))
        return
    m = re.match(r'\[(\d+) x (.*)\]$', ty)
    if m:
        n, el = int(m.group(1)), m.group(2)
        if n == 0:
            return
        esz = sz // n
        if el == 'i8':
            out.append((off, sz, 'bytes'))
            return
        for i in range(min(n, 4096)):
            expand(structs, el, off + i * esz, esz, out, depth)
        return
    out.append((off, sz, ty))


def main():
    d, outp = sys.argv[1], sys.argv[2]
    res = {}
    bad = {}
    mods = sorted(set(os.listdir(os.path.join(d, 'arm64'))) & set(os.listdir(os.path.join(d, 'armv7'))))
    for m in mods:
        a = load(os.path.join(d, 'arm64', m))
        v = load(os.path.join(d, 'armv7', m))
        for n in a:
            if n not in v or len(a[n]['fields']) != len(v[n]['fields']):
                continue
            la, lv = [], []
            leaves(a, n, 0, la, 0)
            leaves(v, n, 0, lv, 0)
            if len(la) != len(lv):
                bad[canon(n)] = bad.get(canon(n), 0) + 1
                continue
            lf = [
                [x[0], y[0], x[1], y[1], x[2] if x[2] == y[2] or x[2] != 'ptr' else x[2]]
                for x, y in zip(la, lv)
            ]
            ent = {'s64': a[n]['size'], 's32': v[n]['size'], 'leaves': lf}
            c = canon(n)
            prev = res.get(c)
            if prev is None:
                res[c] = ent
            elif prev != ent:
                vs = res.setdefault(c + '#variants', [])
                if ent not in vs:
                    vs.append(ent)
    json.dump(res, open(outp, 'w'))
    nv = sum(1 for k in res if k.endswith('#variants'))
    same = sum(
        1 for k, e in res.items() if not k.endswith('#variants') and all(l[0] == l[1] for l in e['leaves'])
    )
    print(
        'structs %d (same offsets in both: %d), names with variants %d, leaf-count mismatches %d'
        % (len(res) - nv, same, nv, len(bad))
    )


main()
