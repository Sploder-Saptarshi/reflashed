#!/usr/bin/env python3
"""Differential fuzzer: web/jit.js (x86->wasm, run in node) vs unicorn, on NanoJIT function dumps and synthetic instruction sequences.
usage: njit_diff.py corpus [DIR] [--seeds N] [--fn SUBSTR] [--bisect]   |   njit_diff.py synth [--seeds N] [--only SUBSTR]
Needs: pip install unicorn capstone numpy (venv: /home/user/work/venv).  See docs/HOWTO.md 'JIT differential fuzzing'."""
import sys, os, re, json, glob, base64, random, subprocess, select, struct, argparse, collections, time
import numpy as np
from unicorn import *
from unicorn.x86_const import *
from capstone import *
from capstone.x86 import *

HERE = os.path.dirname(os.path.abspath(__file__))
M = 0xffffffff
ARENA, AS = 0x100000, 0x80000      # random-filled arena (stack at its top)
GLOB, GS = 0xfe0000, 0x10000       # absolute-address globals page(s)
CODE, CS = 0x800000, 0x20000
SENT = 0x7ff0000                   # return sentinel
ESP0 = ARENA + AS - 0x1000 + 12
IMG = os.environ.get('NJIT_IMG', '/home/user/work/njit_img.bin')
NIMG = 6
EDGE = [0, 1, 0xffffffff, 0x80000000, 0x7fffffff, 0xff, 0x80, 0x7f, 0xffff, 0x8000, 31, 32, 33]
GPR = ['eax', 'ecx', 'edx', 'ebx', 'esp', 'ebp', 'esi', 'edi']
UCR = [getattr(sys.modules['unicorn.x86_const'], 'UC_X86_REG_' + n.upper()) for n in GPR]
cs = Cs(CS_ARCH_X86, CS_MODE_32); cs.detail = True

def hs(t, a):
    h = t & M
    for x in a: h = ((((h ^ x) * 0x9E3779B1) & M) ^ (h >> 15)) & M
    return h

def gen_images():
    rng = np.random.default_rng(12345); out = bytearray()
    for _ in range(NIMG):
        for base, size in ((ARENA, AS), (GLOB, GS)):
            n = size // 4; k = rng.integers(0, 10, n)
            ptr = (ARENA + 0x2000 + (rng.integers(0, (AS - 0x8000) // 4, n) * 4)).astype(np.uint64)
            small = rng.integers(0, 300, n).astype(np.uint64); full = rng.integers(0, 1 << 32, n, dtype=np.uint64)
            spec = np.array([0, 0xffffffff, 0x80000000, 0x7fffffff, 1, 0xff, 0x8000, 0xffff, 0x7f, 0x80], dtype=np.uint64)[rng.integers(0, 10, n)]
            v = np.where(k < 7, ptr, np.where(k < 8, small, np.where(k < 9, full, spec))).astype(np.uint32)
            out += v.tobytes()
    open(IMG, 'wb').write(out)

class Worker:
    def __init__(s):
        s.p = subprocess.Popen(['node', os.path.join(HERE, 'njit_diff_worker.js')], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        s.call({'op': 'init', 'img': IMG, 'aw': ARENA, 'as': AS, 'gw': GLOB, 'gs': GS, 'cw': CODE})
    def call(s, o, tmo=20):
        s.p.stdin.write(json.dumps(o) + '\n'); s.p.stdin.flush()
        r, _, _ = select.select([s.p.stdout], [], [], tmo)
        if not r:
            s.p.kill(); s.__init__(); return {'err': 'HANG'}
        return json.loads(s.p.stdout.readline())

class UC:
    def __init__(s):
        s.uc = uc = Uc(UC_ARCH_X86, UC_MODE_32)
        uc.mem_map(ARENA, AS); uc.mem_map(GLOB, GS); uc.mem_map(CODE, CS)
        s.imgs = open(IMG, 'rb').read(); s.writes = []; s.calls = []; s.trace = []; s.seen = set(); s.lo = s.hi = 0
        uc.hook_add(UC_HOOK_CODE, s.code_cb, begin=CODE, end=CODE + CS - 1)
        uc.hook_add(UC_HOOK_MEM_WRITE, lambda u, t, a, sz, v, d: s.writes.append((a, sz)))
        # enable SSE/FPU
        uc.reg_write(UC_X86_REG_CR0, 0x60000012 & ~0x4 & ~0x8); uc.reg_write(UC_X86_REG_CR4, 0x600)
    def r32(s, a): return struct.unpack('<I', bytes(s.uc.mem_read(a & M, 4)))[0]
    def stub(s, tgt, tail, nxt):
        uc = s.uc; esp = uc.reg_read(UC_X86_REG_ESP)
        args = [s.r32(esp + (4 if tail else 0) + 4 * i) for i in range(4)]
        s.calls.append([tgt] + args); e = hs(tgt, args)
        eax = (ARENA + (((e >> 1) % (AS - 0x4000)) & ~3)) if e & 1 else e
        uc.reg_write(UC_X86_REG_EAX, eax); uc.reg_write(UC_X86_REG_ECX, hs(e, [1])); uc.reg_write(UC_X86_REG_EDX, hs(e, [2]))
        if tail: uc.reg_write(UC_X86_REG_EIP, s.r32(esp)); uc.reg_write(UC_X86_REG_ESP, (esp + 4) & M)
        else:
            uc.mem_write((esp - 4) & M, struct.pack('<I', nxt)); s.writes.append(((esp - 4) & M, 4)); uc.reg_write(UC_X86_REG_EIP, nxt)
    def code_cb(s, uc, addr, size, ud):
        if addr not in s.seen: s.seen.add(addr); s.trace.append(addr)
        b = bytes(uc.mem_read(addr, size)); op = b[0]
        if op == 0xe8: s.stub((addr + size + struct.unpack('<i', b[1:5])[0]) & M, 0, addr + size)
        elif op == 0xe9 or op == 0xeb:
            d = struct.unpack('<i', b[size - 4:size])[0] if op == 0xe9 else struct.unpack('<b', b[1:2])[0]; t = (addr + size + d) & M
            if not (s.lo <= t < s.hi): s.stub(t, 1, 0)
        elif op == 0xff and ((b[1] >> 3) & 7) in (2, 4):
            ins = next(cs.disasm(b, addr)); o = ins.operands[0]
            if o.type == X86_OP_REG: t = uc.reg_read(getattr(sys.modules['unicorn.x86_const'], 'UC_X86_REG_' + ins.reg_name(o.reg).upper()))
            else:
                m = o.mem; ea = m.disp
                if m.base: ea += uc.reg_read(getattr(sys.modules['unicorn.x86_const'], 'UC_X86_REG_' + ins.reg_name(m.base).upper()))
                if m.index: ea += m.scale * uc.reg_read(getattr(sys.modules['unicorn.x86_const'], 'UC_X86_REG_' + ins.reg_name(m.index).upper()))
                t = s.r32(ea & M)
            if ((b[1] >> 3) & 7) == 2: s.stub(t & M, 0, addr + size)
            elif not (s.lo <= (t & M) < s.hi): s.stub(t & M, 1, 0)
    def run(s, case, code, at, entry, lo, hi, count=60000):
        uc = s.uc; s.lo, s.hi = lo, hi; s.writes = []; s.calls = []; s.trace = []; s.seen = set()
        i = case['img'] * (AS + GS); ia = bytearray(s.imgs[i:i + AS]); ig = bytearray(s.imgs[i + AS:i + AS + GS])
        for a, v in case['patches']:
            if a < ARENA + AS: ia[a - ARENA:a - ARENA + 4] = struct.pack('<I', v)
            else: ig[a - GLOB:a - GLOB + 4] = struct.pack('<I', v)
        uc.mem_write(ARENA, bytes(ia)); uc.mem_write(GLOB, bytes(ig)); uc.mem_write(CODE, b'\0' * CS); uc.mem_write(at, code); uc.ctl_flush_tb()
        for r, v in zip(UCR, case['regs']): uc.reg_write(r, v)
        for k in range(8): uc.reg_write(UC_X86_REG_XMM0 + k, int.from_bytes(bytes.fromhex(case['xmm'][k]), 'little'))
        uc.reg_write(UC_X86_REG_EFLAGS, 0x202 | (case.get('flags', 0) & 0x8d5))
        try: uc.emu_start(entry, SENT, count=count)
        except UcError as e: return {'skip': 'fault:' + str(e)}
        if uc.reg_read(UC_X86_REG_EIP) != SENT: return {'skip': 'timeout'}
        regs = [uc.reg_read(r) for r in UCR]; xmm = [uc.reg_read(UC_X86_REG_XMM0 + k).to_bytes(16, 'little').hex() for k in range(8)]
        ch = {}
        for a, sz in s.writes:
            cur = bytes(uc.mem_read(a, sz))
            for j in range(sz):
                a2 = a + j; o = (ia[a2 - ARENA] if a2 < ARENA + AS else ig[a2 - GLOB])
                if cur[j] != o: ch[a2] = cur[j]
                else: ch.pop(a2, None)
        return {'regs': regs, 'xmm': xmm, 'ch': ch, 'calls': s.calls, 'img': (ia, ig)}

def isnan64(b): v = struct.unpack('<Q', b)[0]; return (v >> 52) & 0x7ff == 0x7ff and (v & ((1 << 52) - 1)) != 0
def isnan32(b): v = struct.unpack('<I', b)[0]; return (v >> 23) & 0xff == 0xff and (v & 0x7fffff) != 0

def compare(u, w, case, skip_esp=False):
    """returns list of difference strings (empty = same)"""
    d = []
    if w.get('err'): return ['wasm: ' + w['err']]
    for i in range(8):
        if skip_esp and i == 4: continue
        if u['regs'][i] != w['regs'][i]: d.append('%s uc=%08x wasm=%08x' % (GPR[i], u['regs'][i], w['regs'][i]))
    for k in range(8):
        a, b = bytes.fromhex(u['xmm'][k]), bytes.fromhex(w['xmm'][k])
        if a == b: continue
        ok = all(a[j:j + 8] == b[j:j + 8] or (isnan64(a[j:j + 8]) and isnan64(b[j:j + 8])) or all(a[j + q:j + q + 4] == b[j + q:j + q + 4] or (isnan32(a[j + q:j + q + 4]) and isnan32(b[j + q:j + q + 4])) for q in (0, 4)) and False for j in (0, 8))
        if not ok: d.append('xmm%d uc=%s wasm=%s' % (k, u['xmm'][k], w['xmm'][k]))
    wch = {}
    for a, h in w['diffs']:
        for j, x in enumerate(bytes.fromhex(h)): wch[a + j] = x
    ia, ig = u['img']
    def orig(a, tbl): return tbl[a - ARENA] if a < ARENA + AS else ig[a - GLOB]
    bad = sorted(a for a in set(u['ch']) | set(wch) if u['ch'].get(a, orig(a, ia) if a < ARENA + AS else orig(a, ig)) != wch.get(a, orig(a, ia) if a < ARENA + AS else orig(a, ig)))
    def fin(a, ch): return ch.get(a, ia[a - ARENA] if a < ARENA + AS else ig[a - GLOB])
    seen = set(); nb = 0
    for a in bad:
        g = a & ~7
        if g in seen: continue
        seen.add(g)
        ub = bytes(fin(g + j, u['ch']) for j in range(8)); wb = bytes(fin(g + j, wch) for j in range(8))
        if ub != wb and not (isnan64(ub) and isnan64(wb)) and not (all(ub[q:q + 4] == wb[q:q + 4] or (isnan32(ub[q:q + 4]) and isnan32(wb[q:q + 4])) for q in (0, 4))):
            nb += 1
            if nb <= 3: d.append('mem[%08x] uc=%s wasm=%s' % (g, ub.hex(), wb.hex()))
    if nb > 3: d.append('... %d more mem granules' % (nb - 3))
    if u['calls'] != w['calls']: d.append('calls uc=%s wasm=%s' % (json.dumps(u['calls'][:3]), json.dumps(w['calls'][:3])))
    return d

# ---------------------------------------------------------------- random state
def rv(r, ptrp=0.45):
    k = r.random()
    if k < ptrp: return (ARENA + 0x2000 + r.randrange(0, (AS - 0x8000) // 4) * 4) & M
    if k < 0.70 + (ptrp - 0.45): return r.randrange(0, 65)
    if k < 0.85 + (ptrp - 0.45): return r.choice([0, 1, 0xffffffff, 0x80000000, 0x7fffffff, 0xff, 0x100, 0x7f, 0x80, 0xffff, 0x8000, 0x7fff, 0xfffffffe, 31, 32, 33])
    return r.getrandbits(32)
def dv(r, nan=False):
    k = r.random()
    if k < 0.2: v = float(r.randrange(-100, 100))
    elif k < 0.4: v = r.uniform(-1e3, 1e3)
    elif k < 0.55: v = r.choice([0.0, -0.0, 0.5, -0.5, 2147483647.0, 2147483648.0, -2147483648.0, -2147483649.0, 2147483647.5, 4294967296.0, 1e300, -1e300, float('inf'), float('-inf'), 1.5, 2.5, -1.5, -2.5, 0.49999999999999994, 1e-310])
    elif k < 0.75: v = r.uniform(-1, 1) * 2.0 ** r.randrange(-60, 60)
    else: v = float(r.randrange(-(1 << 31) - 5, (1 << 31) + 5))
    if nan and r.random() < 0.15: return struct.pack('<Q', 0x7ff8000000000000 | r.getrandbits(8))
    return struct.pack('<d', v)
def xv(r, nan=False):
    k = r.random()
    if k < 0.6: return (dv(r, nan) + dv(r, nan)).hex()
    if k < 0.8: return (struct.pack('<f', r.uniform(-1e4, 1e4)) + struct.pack('<fff', *[r.uniform(-1e4, 1e4) for _ in range(3)])).hex()
    return b''.join(struct.pack('<I', rv(r)) for _ in range(4)).hex()
def gen_case(r, nan=False, ptrs=()):
    regs = [rv(r, 0.6) for _ in range(8)]; regs[4] = ESP0
    for i in ptrs: regs[i] = (ARENA + 0x4000 + r.randrange(0, (AS - 0xc000) // 16) * 16) & M
    patches = [(ARENA + r.randrange(0, AS // 4) * 4, rv(r, 0.8)) for _ in range(32)]
    patches += [(ESP0 - 0x100 + 4 * j, rv(r, 0.8)) for j in range(48)]
    patches += [(ESP0, SENT), (ESP0 + 4, rv(r, 1.0)), (ESP0 + 8, r.randrange(0, 6)), (ESP0 + 12, rv(r, 1.0))]
    return {'img': r.randrange(NIMG), 'patches': patches, 'regs': regs, 'xmm': [xv(r, nan) for _ in range(8)], 'flags': r.getrandbits(12)}

def dis(code, at, n=40):
    return '; '.join('%s %s' % (i.mnemonic, i.op_str) for i in list(cs.disasm(code, at))[:n])

# ---------------------------------------------------------------- corpus
def patch_abs(code, at):
    c = bytearray(code); off = 0
    while off < len(c):
        got = False
        for ins in cs.disasm(bytes(c[off:off + 15]), at + off):
            got = True
            for o in ins.operands:
                if o.type == X86_OP_MEM and not o.mem.base and ins.disp_size == 4 and (o.mem.disp & M) >= 0x10000:
                    nd = GLOB + (o.mem.disp & 0xfff8) ; c[off + ins.disp_offset:off + ins.disp_offset + 4] = struct.pack('<I', nd)
            off += ins.size; break
        if not got: off += 1
    return bytes(c)

def corpus_funcs(d, only):
    if d.endswith('.log') or d.endswith('.json'):   # browser dump: pptest 'eval: [[entry,lo,hex],..]' (QS='&jit=1&jitdump=1' EVAL='window.player.jit.dumps')
        txt = open(d).read(); g = collections.OrderedDict()
        if '] JITD ' in txt:   # &jitdump=2: console chunks 'JITD entry lo off hex'
            parts = collections.OrderedDict()
            for l in txt.split('\n'):
                m = re.search(r'JITD ([0-9a-f]+) ([0-9a-f]+) ([0-9a-f]+) ([0-9a-f]+)\s*$', l)
                if m: parts.setdefault((int(m[1], 16), int(m[2], 16)), []).append(m[4])
            arr = [[t, lo, ''.join(v)] for (t, lo), v in parts.items()]
        else: arr = json.loads(next(l for l in txt.split('\n') if l.startswith('eval: '))[6:])
        for t, lo, h in arr: g.setdefault(t, []).append((lo, bytes.fromhex(h)))
        for t, segs in g.items():
            mn = min(l for l, _ in segs); mx = max(l + len(b) for l, b in segs)
            if mx - mn > CS - 16 or (only and only not in '%x' % t): continue
            img = bytearray(mx - mn)
            for l, b in segs: img[l - mn:l - mn + len(b)] = b
            yield 'dump_%x' % t, patch_abs(bytes(img), CODE), t - mn
        return
    last = {}
    for f in sorted(glob.glob(os.path.join(d, '*.bin'))):
        m = re.match(r'(\w+?)_(\d+)_([0-9a-f]+)_', os.path.basename(f))
        if m: last[m[1] + m[3]] = f
    for f in last.values():
        b = open(f, 'rb').read(); code = patch_abs(b, CODE)
        for i in range(len(b) - 2):
            if b[i:i + 3] == b'\x55\x8b\xec' and (not only or only in os.path.basename(f) + ':%x' % i): yield os.path.basename(f) + ':%x' % i, code, i

def bisect(U, W, name, code, entry_off, case, fid):
    u0 = U.run(case, code, CODE, CODE + entry_off, CODE, CODE + len(code)); tr = list(U.trace)
    def probe(n):
        c2 = bytearray(code); S = len(code) + 16; c2 += b'\xcc' * 16 + b'\xbc' + struct.pack('<I', ESP0) + b'\xc3'; pc = tr[n] - CODE   # cut: jmp to 'mov esp,ESP0; ret' stub
        c2[pc:pc + 5] = b'\xe9' + struct.pack('<i', S - (pc + 5))
        u = U.run(case, bytes(c2), CODE, CODE + entry_off, CODE, CODE + len(c2))
        if 'skip' in u: return None
        w = W.call({'op': 'load', 'id': 'bis', 'code': base64.b64encode(bytes(c2)).decode(), 'at': CODE, 'entry': CODE + entry_off, 'lo': CODE, 'hi': CODE + len(c2)})
        if 'ok' not in w: return None
        wr = W.call({'op': 'run', 'id': 'bis', 'img': case['img'], 'patches': case['patches'], 'regs': case['regs'], 'xmm': case['xmm']})
        return compare(u, wr, case, skip_esp=True)
    lo, hi = 0, len(tr) - 1
    while lo < hi:
        mid = (lo + hi) // 2; r = probe(mid)
        if r is None: break
        if r: hi = mid
        else: lo = mid + 1
    def at(n):
        if n < 0 or n >= len(tr): return '?'
        return '%x: %s' % (tr[n] - CODE, dis(bytes(code[tr[n] - CODE:tr[n] - CODE + 15]), tr[n], 1))
    r = probe(lo) if lo < len(tr) else None
    print('   first divergence when cut at #%d/%d  (insn before cut in trace: [%s] ; cut at: [%s])\n   diff at cut: %s' % (lo, len(tr), at(lo - 1), at(lo), r))

def do_corpus(a):
    W, U = Worker(), UC(); stats = collections.Counter(); bad = []; n = 0; t0 = time.time()
    for fi, (name, code, ent) in enumerate(corpus_funcs(a.dir, a.fn)):
        r = W.call({'op': 'load', 'id': name, 'code': base64.b64encode(code).decode(), 'at': CODE, 'entry': CODE + ent, 'lo': CODE, 'hi': CODE + len(code)})
        if 'ok' not in r: stats['unsup:' + str(r.get('unsup') or r.get('err'))] += 1; continue
        rng = random.Random(a.seed * 1000003 + fi); nd = 0
        for s in range(a.seeds):
            case = gen_case(rng, nan=False)
            u = U.run(case, code, CODE, CODE + ent, CODE, CODE + len(code))
            if 'skip' in u: stats[u['skip'].split(':')[0] + ('' if not u['skip'].startswith('fault') else ':' + u['skip'].split(':')[1][:30])] += 1; continue
            w = W.call({'op': 'run', 'id': name, 'img': case['img'], 'patches': case['patches'], 'regs': case['regs'], 'xmm': case['xmm']})
            n += 1; df = compare(u, w, case)
            if df:
                nd += 1; stats['DIVERGE'] += 1
                if nd == 1:
                    print('DIVERGE %s seed=%d: %s' % (name, s, '; '.join(df[:4]))); bad.append(name)
                    if a.bisect: bisect(U, W, name, code, ent, case, name)
            else: stats['same'] += 1
        if nd > 1: print('   (%d/%d seeds diverge in %s)' % (nd, a.seeds, name))
    print('corpus: %d runs compared, %d functions diverge, %.0fs' % (n, len(set(bad)), time.time() - t0), dict(stats))

if __name__ == '__main__':
    ap = argparse.ArgumentParser(); ap.add_argument('mode', choices=['corpus', 'synth']); ap.add_argument('dir', nargs='?', default='/home/user/work/jitdump/nat/d')
    ap.add_argument('--seeds', type=int, default=50); ap.add_argument('--seed', type=int, default=1); ap.add_argument('--fn', default=''); ap.add_argument('--only', default=''); ap.add_argument('--bisect', action='store_true')
    a = ap.parse_args()
    if not os.path.exists(IMG): gen_images()
    if a.mode == 'corpus': do_corpus(a)
    else:
        import njit_diff_synth; njit_diff_synth.main(a, sys.modules[__name__])
