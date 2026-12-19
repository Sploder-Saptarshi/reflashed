#!/usr/bin/env python3
"""Rewrite gen/dispatch.c: the 70k-case `switch` in call_ind() becomes a sorted address table +
function-pointer table with binary search. The switch compiled to a single ~2.4 MB wasm function whose
Liftoff compile alone took ~4.2 s at startup; the table version is a tiny function (data lives in a segment).
Idempotent: a dispatch.c without the switch is left alone. Usage: tools/dispatch_table.py <gendir>  (gen.py calls rewrite())."""
import re, sys

CASE = re.compile(r'^case 0x([0-9a-f]+)u: (.*?) return;$')


def rewrite(path):
    lines = open(path).read().split('\n')
    try:
        s = lines.index('void call_ind(u32 t){ switch(t){')
    except ValueError:
        return False
    e = lines.index('default: call_ind_miss_r(t);} }', s)
    ents, wraps = [], []
    for ln in lines[s + 1:e]:
        m = CASE.match(ln)
        if not m: raise SystemExit('unexpected dispatch line: ' + ln)
        a, body = int(m.group(1), 16), m.group(2).strip()
        fm = re.fullmatch(r'(f_[0-9a-f]{8})\(\);', body)
        if fm:
            ents.append((a, fm.group(1)))
        else:  # PLT import: `imp_x(); esp+=4;` -> small wrapper
            w = f'ci_plt_{a:08x}'
            wraps.append(f'static void {w}(void){{ {body} }}')
            ents.append((a, w))
    ents.sort()
    assert all(ents[i][0] < ents[i + 1][0] for i in range(len(ents) - 1)), 'duplicate dispatch address'
    n = len(ents)
    out = wraps + [f'static const u32 ci_addr[{n}] = {{'] + [','.join(f'0x{a:x}u' for a, _ in ents[i:i + 16]) + ',' for i in range(0, n, 16)] + ['};']
    out += [f'static void (*const ci_fn[{n}])(void) = {{'] + [','.join(f for _, f in ents[i:i + 16]) + ',' for i in range(0, n, 16)] + ['};']
    out += ['void call_ind(u32 t){',
            f'  u32 lo = 0, hi = {n};',
            '  while (lo < hi) { u32 m = (lo + hi) >> 1; if (ci_addr[m] < t) lo = m + 1; else hi = m; }',
            f'  if (lo < {n}u && ci_addr[lo] == t) {{ ci_fn[lo](); return; }}',
            '  call_ind_miss_r(t);',
            '}']
    lines[s:e + 1] = out
    open(path, 'w').write('\n'.join(lines))
    return True


if __name__ == '__main__':
    print('rewritten' if rewrite(sys.argv[1].rstrip('/') + '/dispatch.c') else 'already table form')
