#!/usr/bin/env python3
"""Session 37: promote xmm[]/mm[] (linear-memory globals) to C locals (wasm v128 / i64 locals) in chosen lifted functions.
Per function: every `xmm[N]` -> `X_N` (u64x2), `mm[N]` -> `M_N` (u64x1); locals are loaded from the globals at entry, written back
before every call / return / tail jump and reloaded after calls. Calls inside a regpromo'd `{ FLUSH f(); RELOAD }` block are handled too.
Skips functions with UNIMPL/setjmp/tail_go or unrecognised calls (same policy as regpromo.py). Idempotent.
usage: simdpromo.py <gen_dir> f_0847...,f_...|@listfile|--auto=MINREFS [--report]"""
import sys, re, glob
g = sys.argv[1]; arg = sys.argv[2]; report = '--report' in sys.argv
auto = int(arg.split('=')[1]) if arg.startswith('--auto=') else 0
names = [] if auto else (open(arg[1:]).read().split() if arg.startswith('@') else arg.split(','))
SAFE = set('__typeof__ FPOP FPUSH u8 u16 u32 u64 s8 s16 s32 s64 LD8 LD16 LD32 LD64 ST8 ST16 ST32 ST64 F_ZF F_SF F_CF F_OF F_PF F_AF SETF SETX SETFL SETFLAGS VLD VST cvtt_d2i ldf32 ldf64 stf32 stf64 u32tof32 u64tof64 if switch for while sizeof ST SIGN SMASK SBIT FCOMI RET psadbw16 psadbw8 pshufb16 pshufb8 ldf64v'.split())
CALL = re.compile(r'\b(f_[0-9a-f]{8}|call_ind|call_ind_miss\w*|imp_\w+)\(([^;{}]*)\);')
ID = re.compile(r'\b([A-Za-z_][A-Za-z_0-9]*)\(')
REG = re.compile(r'\b(xmm|mm)\[(\d)\]')
def promote(name, body):
    code = re.sub(r'/\*.*?\*/', '', body)
    if 'UNIMPL' in code or 'setjmp' in code or 'tail_go' in code: return None
    stripped = CALL.sub('', code)
    bad = {m for m in ID.findall(stripped) if m not in SAFE and not m.startswith(('__builtin', 'ST', 'LD', 'F_', 'u', 's', 'TRAP')) and m != name}
    if bad: return ('bad', sorted(bad))
    regs = sorted(set(REG.findall(code)))
    if not regs: return ('noregs',)
    ty = lambda k: 'u64x2' if k == 'xmm' else 'u64x1'
    var = lambda k, n: ('X_' if k == 'xmm' else 'M_') + n
    wr = set(re.findall(r'\b(xmm|mm)\[(\d)\]\s*(?:\[\d\])?\s*(?:=[^=]|\+=|-=|\|=|&=|\^=)', code))   # written regs (flush only these)
    FL = ' '.join(f'{k}[{n}]={var(k, n)};' for k, n in regs if (k, n) in wr)
    RL = ' '.join(f'{var(k, n)}={k}[{n}];' for k, n in regs)
    b = REG.sub(lambda m: var(m.group(1), m.group(2)), body)
    b = re.sub(r'(?<![A-Za-z_0-9])return;', lambda m: '{ %s return; }' % FL, b)
    b = re.sub(r'(?<![A-Za-z_0-9])RET\((\d+)\);', lambda m: '{ %s RET(%s); }' % (FL, m.group(1)), b)
    b = CALL.sub(lambda m: '{ %s %s(%s); %s }' % (FL, m.group(1), m.group(2), RL), b)
    decl = ' '.join(f'{ty(k)} {var(k, n)}={k}[{n}];' for k, n in regs)
    if 'CCVARS;' in b: b = b.replace('CCVARS;', 'CCVARS; ' + decl, 1)
    else:
        i = b.index('{') + 1; b = b[:i] + ' ' + decl + b[i:]
    b = b.rstrip(); assert b.endswith('}')
    return b[:-1] + FL + '\n}\n'
done = 0
for p in sorted(glob.glob(g + '/chunk_*.c')):
    s = open(p).read(); ch = False
    if 'mm[' not in s: continue
    spots = [(m.group(1), m.start()) for m in re.finditer(r'^void (f_[0-9a-f]{8})\(void\)\{', s, re.M)]
    out = []; last = 0
    for k, (n, st) in enumerate(spots):
        if not auto and n not in names: continue
        en = spots[k + 1][1] if k + 1 < len(spots) else len(s)
        body = s[st:en]
        if 'u64x2 X_' in body or 'u64x1 M_' in body: print(n, 'already'); continue
        if auto and len(REG.findall(body)) < auto: continue
        r = promote(n, body)
        if r is None or isinstance(r, tuple):
            if r != ('noregs',): print(n, 'SKIP', r, p)
            continue
        if report: print(n, 'ok', len(body)); continue
        out.append((st, en, r)); done += 1; print(n, 'promoted', p)
    if out:
        for st, en, r in reversed(out): s = s[:st] + r + s[en:]
        open(p, 'w').write(s)
print('promoted', done)
