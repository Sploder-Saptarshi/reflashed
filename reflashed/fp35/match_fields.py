# match_fields.py <AIR fielduse dir> <find_fields.json> <out.json> [closure.txt]
# Matches Flash Player 35's arm64 field offsets to AIR's armv7 offsets, class by class, using the functions both
# builds have. AIR side: FieldUse.so output per module (offsets of every struct field a function addresses, armv7).
# FP35 side: find_fields.py (offsets used on typed registers in the unoptimized Debugger build); a callee that AIR
# does not have as a function was inlined there, so its accesses are added to the caller's (up to 3 levels).
# For a function and a class, both builds' offsets sorted ascending pair up when the counts are equal (fields keep
# declaration order in both layouts). Pairs vote; each class then gets the heaviest chain of pairs increasing in
# both offsets. out.json: { class: { fp35 offset: [armv7 offset, votes, votes for this fp35 offset] } }
# With closure.txt (functions to transplant), prints how many of their (class, offset) uses are mapped.
import collections
import json
import os
import re
import sys


def canon(n):
    return re.sub(r'(\.\d+)+$', '', n)


def load_air(d):
    air = {}
    for f in os.listdir(d):
        cur = None
        for l in open(os.path.join(d, f)):
            if l.startswith('D '):
                cur = air.setdefault(l[2:].strip(), collections.defaultdict(set))
                continue
            if l.startswith('A ') and cur is not None:
                p = l[2:].rsplit(' ', 2)
                cur[canon(p[0])].add(int(p[1]))
    return air


def main():
    air = load_air(sys.argv[1])
    fp = json.load(open(sys.argv[2]))

    def merged(n, depth, seen):
        acc = collections.defaultdict(set)
        e = fp.get(n)
        if not e:
            return acc
        for c, offs in e['acc'].items():
            acc[c].update(offs)
        if depth < 3:
            for t in set(e['calls']):
                if t in air or t in seen:
                    continue
                seen.add(t)
                for c, offs in merged(t, depth + 1, seen).items():
                    acc[c].update(offs)
        return acc

    votes = collections.defaultdict(collections.Counter)
    funcs = 0
    for n, _e in fp.items():
        if n not in air:
            continue
        a = air[n]
        f = merged(n, 0, {n})
        funcs += 1
        for c, offs in f.items():
            if c not in a:
                continue
            A, B = sorted(a[c]), sorted(offs)
            if len(A) == len(B):
                for b, x in zip(B, A):
                    votes[c][(b, x)] += 1
    res = {}
    for c, cnt in votes.items():
        pairs = sorted(cnt.items())  # by fp35 offset, then armv7 offset
        best = []  # heaviest chain strictly increasing in both offsets
        for i, ((b, x), w) in enumerate(pairs):
            sc, prev = w, -1
            for j in range(i):
                (b2, x2), _ = pairs[j]
                if b2 < b and x2 < x and best[j][0] + w > sc:
                    sc, prev = best[j][0] + w, j
            best.append((sc, prev))
        if not best:
            continue
        i = max(range(len(best)), key=lambda k: best[k][0])
        chain = []
        while i >= 0:
            chain.append(i)
            i = best[i][1]
        tot = collections.Counter()
        for (b, x), w in pairs:
            tot[b] += w
        res[c] = {
            str(pairs[i][0][0]): [pairs[i][0][1], pairs[i][1], tot[pairs[i][0][0]]] for i in reversed(chain)
        }
    json.dump(res, open(sys.argv[3], 'w'), indent=0)
    print(
        'shared functions %d, classes mapped %d, fields mapped %d'
        % (funcs, len(res), sum(len(v) for v in res.values()))
    )
    if len(sys.argv) > 4:
        clo = set(open(sys.argv[4]).read().split())
        need = collections.Counter()
        have = collections.Counter()
        miss = collections.Counter()
        for n in clo:
            for c, offs in fp.get(n, {}).get('acc', {}).items():
                for o in offs:
                    need[c] += 1
                    if str(o) in res.get(c, {}):
                        have[c] += 1
                    else:
                        miss[(c, o)] += 1
        print(
            'transplant uses: %d (class, offset) uses, %d mapped' % (sum(need.values()), sum(have.values()))
        )
        for c, k in need.most_common(25):
            print('  %-45s uses %4d mapped %4d' % (c, k, have[c]))


main()
