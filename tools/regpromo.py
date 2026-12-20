#!/usr/bin/env python3
"""Session 34: register promotion for chosen lifted functions (lifted x86 regs are wasm linear-memory globals; every use is a load/store).
Within a function the eight GPRs are shadowed by C locals (r_eax..); they are flushed to the globals before every call/return and reloaded after calls.
Functions containing anything unrecognised (UNIMPL, setjmp, CPUID, unknown macros/calls) are skipped.
usage: regpromo.py <gen_dir> f_08475fee,f_0846f260,... | @listfile   [--report]   (idempotent: skips functions already promoted; only the chunks containing them change)"""
import sys, re, glob
g = sys.argv[1]; arg = sys.argv[2]; report = '--report' in sys.argv
names = open(arg[1:]).read().split() if arg.startswith('@') else arg.split(',')
R = ['eax', 'ecx', 'edx', 'ebx', 'esp', 'ebp', 'esi', 'edi']
FLUSH = ' '.join(f'{r}=r_{r};' for r in R); RELOAD = ' '.join(f'r_{r}={r};' for r in R)
SAFE = set('__typeof__ FPOP FPUSH u8 u16 u32 u64 s8 s16 s32 s64 LD8 LD16 LD32 LD64 ST8 ST16 ST32 ST64 F_ZF F_SF F_CF F_OF F_PF F_AF SETF SETX SETFL SETFLAGS VLD VST cvtt_d2i ldf32 ldf64 stf32 stf64 u32tof32 u64tof64 if switch for while sizeof ST SIGN SMASK SBIT FCOMI'.split())
CALL = re.compile(r'\b(f_[0-9a-f]{8}|call_ind|call_ind_miss\w*|imp_\w+)\(([^;{}]*)\);')
ID = re.compile(r'\b([A-Za-z_][A-Za-z_0-9]*)\(')
LRINTF = ('{ float f_; __builtin_memcpy(&f_, (void *)(unsigned long)(r_esp + 4), 4); f_ = __builtin_rintf(f_); '
          'r_eax = (f_ >= -2147483648.0f && f_ < 2147483648.0f) ? (u32)(int)f_ : 0x80000000u; }')   # Session 36: inline lrintf (f32.nearest = ties-even, x86 default), no flush/reload
OLD_LRINTF = '{ %s imp_lrintf(); %s }' % (FLUSH, RELOAD)
def call_sub(m):
    if m.group(1) == 'imp_lrintf': return LRINTF
    return '{ %s %s(%s); %s }' % (FLUSH, m.group(1), m.group(2), RELOAD)
def promote(body):
    code = re.sub(r'/\*.*?\*/', '', body)
    if 'UNIMPL' in code or 'setjmp' in code or 'tail_go' in code: return None
    stripped = CALL.sub('', code).replace('TRAP_DIV()', '')   # Session 56: divide traps (rt_trap, no return) are allowed; the registers are flushed first
    bad = {m for m in ID.findall(stripped) if m not in SAFE and not m.startswith(('__builtin', 'ST', 'LD', 'F_', 'RET', 'u', 's')) and m != body.split('(')[0].replace('void ', '')}
    bad -= {'RET'}
    if bad: return ('bad', sorted(bad))
    if re.search(r'\b(x87|ST0|fp_)', code): pass
    b = body
    b = re.sub(r'\b(eax|ecx|edx|ebx|esp|ebp|esi|edi)\b', r'r_\1', b)   # rename first: FLUSH/RELOAD below name both the global and the local
    b = re.sub(r'(?<![A-Za-z_0-9])return;', lambda m: '{ %s return; }' % FLUSH, b)
    b = re.sub(r'\bRET\((\d+)\);', lambda m: '{ r_esp+=%d; %s return; }' % (4 + int(m.group(1)), FLUSH), b)
    b = CALL.sub(call_sub, b)
    b = b.replace('TRAP_DIV();', '{ %s TRAP_DIV(); }' % FLUSH)
    b = b.replace('CCVARS;', 'CCVARS; u32 ' + ','.join(f'r_{r}={r}' for r in R) + ';', 1)
    b = b.rstrip()
    assert b.endswith('}')
    b = b[:-1] + FLUSH + '\n}\n'
    return b
done = 0
for p in sorted(glob.glob(g + '/chunk_*.c')):
    s = open(p).read(); ch = False
    for n in names:
        m = re.search(r'^void ' + n + r'\(void\)\{', s, re.M)
        if not m: continue
        e = re.search(r'^void f_[0-9a-f]{8}\(void\)\{', s[m.end():], re.M)
        end = m.end() + e.start() if e else len(s)
        body = s[m.start():end]
        if 'u32 r_eax=' in body:
            if OLD_LRINTF in body and not report: s = s[:m.start()] + body.replace(OLD_LRINTF, LRINTF) + s[end:]; ch = True; print(n, 'lrintf inlined'); end = m.start() + len(body.replace(OLD_LRINTF, LRINTF)) + 0
            else: print(n, 'already')
            continue
        r = promote(body)
        if r is None or isinstance(r, tuple): print(n, 'SKIP', r, p); continue
        if report: print(n, 'ok', len(body)); continue
        s = s[:m.start()] + r + s[end:]; ch = True; done += 1; print(n, 'promoted', p)
    if ch: open(p, 'w').write(s)
print('promoted', done)
