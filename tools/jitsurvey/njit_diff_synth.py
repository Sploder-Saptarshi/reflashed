"""synthetic mode of njit_diff.py: short instruction sequences with edge-case operands, compared unicorn vs web/jit.js"""
import random, struct, base64, collections, time
EDGE = [0, 1, 2, 0x7f, 0x80, 0xff, 0x100, 0x7fff, 0x8000, 0xffff, 0x10000, 0x7fffffff, 0x80000000, 0xffffffff, 0xfffffffe, 0xffffff80, 0xffff8000, 31, 32, 33, 63, 64]
def pk(f, v): return struct.pack(f, v)
def imm(r): return r.choice(EDGE) if r.random() < 0.7 else r.getrandbits(32)

def mem(reg, base, disp, idx=None, sc=0):
    sib = idx is not None or base == 4
    mod = 0 if (disp == 0 and base != 5) else (1 if -128 <= disp < 128 else 2)
    o = bytes([(mod << 6) | (reg << 3) | (4 if sib else base)])
    if sib: o += bytes([(sc << 6) | ((idx if idx is not None else 4) << 3) | base])
    return o + (b'' if mod == 0 else pk('<b', disp) if mod == 1 else pk('<i', disp))
def rmop(r, reg, size, allow_mem=True, regs=(0, 1, 2, 3), align=0):
    """returns (modrm bytes, is_mem). rm = reg or [esi/edi+disp] / [esi+edx*sc+disp] / [abs]"""
    if allow_mem and r.random() < 0.5:
        k = r.random()
        if k < 0.6: return mem(reg, r.choice([6, 7]), r.choice([0, 8, -16, 0x40, 0x120, 4, -4]) if not align else r.choice([0, 16, -32, 0x40])), 1
        if k < 0.9 and not align: return mem(reg, r.choice([6, 7]), r.choice([0, 4, -8, 0x100]), 2, r.randrange(4)), 2
        return bytes([(reg << 3) | 5]) + pk('<I', 0xfe0100 + 16 * r.randrange(8)), 1
    n = r.choice(regs if size != 8 else range(8)); return bytes([0xc0 | (reg << 3) | n]), 0
def rb(): return b''.join(bytes([0x0f, 0x90 + c, 0x45, c]) for c in range(16))   # setcc [ebp+cc]
def jccs(r): return b''.join(bytes([0x70 + c, 4, 0xc6, 0x45, 0x20 + i, 1]) for i, c in enumerate(r.sample(range(16), 1)))
def cmovs(r): return b''.join(bytes([0x0f, 0x40 + c, 0xc0 | (r.randrange(4) << 3) | r.randrange(4)]) for c in r.sample(range(16), 4))
def setter(r):
    k = r.randrange(4); a, b = r.randrange(4), r.randrange(4)
    return [bytes([0x39, 0xc0 | (a << 3) | b]), bytes([0x01, 0xc0 | (a << 3) | b]), bytes([0x85, 0xc0 | (a << 3) | b]), bytes([0x29, 0xc0 | (a << 3) | b])][k]
def sz_pre(sz): return b'\x66' if sz == 16 else b''
def immb(r, sz): return pk('<B', imm(r) & 255) if sz == 8 else pk('<H', imm(r) & 0xffff) if sz == 16 else pk('<I', imm(r))

def t_alu(r):
    op = r.randrange(8); sz = r.choice([8, 16, 32, 32]); form = r.choice(['rm', 'mr', 'rr', 'ri', 'mi', 'ai', 'i8']); w = 0 if sz == 8 else 1
    pre = setter(r) if (op in (2, 3) or r.random() < 0.3) else b''
    if form == 'ai': c = pre + sz_pre(sz) + bytes([(op << 3) | 4 | w]) + immb(r, sz)
    elif form in ('ri', 'mi'):
        m, ism = rmop(r, op, sz, form == 'mi')
        c = pre + sz_pre(sz) + bytes([0x80 if sz == 8 else 0x81]) + m + immb(r, sz)
    elif form == 'i8' and sz != 8:
        m, ism = rmop(r, op, sz); c = pre + sz_pre(sz) + b'\x83' + m + pk('<b', r.choice([0, 1, -1, 127, -128, 5, -5]))
    else:
        d = 2 if form == 'rm' else 0
        m, ism = rmop(r, r.randrange(4) if sz != 8 else r.randrange(8), sz, form != 'rr')
        if form == 'mr' and not ism: pass
        c = pre + sz_pre(sz) + bytes([(op << 3) | d | w]) + m
    tail = b'' if op in (2, 3) else rb() + (cmovs(r) if r.random() < .5 else jccs(r))
    return 'alu:%s:%d' % (['add', 'or', 'adc', 'sbb', 'and', 'sub', 'xor', 'cmp'][op], sz), c + tail, {}
def t_test(r):
    sz = r.choice([8, 16, 32]); w = 0 if sz == 8 else 1
    if r.random() < .5: m, _ = rmop(r, r.randrange(4) if sz != 8 else r.randrange(8), sz); c = sz_pre(sz) + bytes([0x84 | w]) + m
    elif r.random() < .5: c = sz_pre(sz) + bytes([0xa8 | w]) + immb(r, sz)
    else: m, _ = rmop(r, 0, sz); c = sz_pre(sz) + bytes([0xf6 | w]) + m + immb(r, sz)
    return 'test:%d' % sz, c + rb() + jccs(r), {}
def t_shift(r):
    sz = r.choice([32, 32, 32, 8, 16]); w = 0 if sz == 8 else 1; k = r.choice([0, 1, 4, 5, 6, 7]); m, _ = rmop(r, k, sz, True, (0, 2, 3))
    f = r.choice(['i', 'c', '1'])
    if f == 'i': c = sz_pre(sz) + bytes([0xc0 | w]) + m + bytes([r.choice([0, 1, 2, 5, 15, 16, 31, 32, 33, 255, r.randrange(256)])])
    elif f == '1': c = sz_pre(sz) + bytes([0xd0 | w]) + m
    else: c = sz_pre(sz) + bytes([0xd2 | w]) + m
    return 'shift:%s:%d%s' % (['rol', 'ror', 'rcl', 'rcr', 'shl', 'shr', 'sal', 'sar'][k], sz, f), c, {}
def t_unary(r):
    k = r.choice([2, 3, 4, 5, 6, 7]); sz = r.choice([32, 32, 32, 8, 16]); w = 0 if sz == 8 else 1; pre = b''
    if k in (6, 7) and r.random() < .7: pre = b'\x99' if k == 7 else b'\x31\xd2'
    m, _ = rmop(r, k, sz, True, (1, 3))
    c = pre + sz_pre(sz) + bytes([0xf6 | w]) + m
    return 'unary:%s:%d' % (['', '', 'not', 'neg', 'mul', 'imul1', 'div', 'idiv'][k], sz), c + (rb() if k == 3 else b''), {}
def t_incdec(r):   # inc/dec keep CF; the JIT refuses CF consumers after them, so only test non-CF conditions
    k = r.randrange(2); sz = r.choice([32, 32, 8, 16]); w = 0 if sz == 8 else 1
    if sz == 32 and r.random() < .4: c = bytes([0x40 + 8 * k + r.randrange(8)])
    else: c = sz_pre(sz) + bytes([0xfe | w]) + rmop(r, k, sz, True)[0]
    if r.random() < .5:   # preceded by a flag setter: CF must survive the inc/dec
        if r.random() < .3: c = c + c
        return 'incdec:%s:%d:cf' % (['inc', 'dec'][k], sz), setter(r) + c + rb() + jccs(r), {}
    cs = [x for x in range(16) if x not in (2, 3, 6, 7)]
    return 'incdec:%s:%d' % (['inc', 'dec'][k], sz), c + b''.join(bytes([0x0f, 0x90 + x, 0x45, x]) for x in cs), {}
def t_imul(r):
    sz = r.choice([32, 32, 16]); m, _ = rmop(r, r.randrange(4), sz, True, (0, 1, 2, 3))
    k = r.randrange(3)
    c = sz_pre(sz) + (b'\x0f\xaf' + m if k == 0 else b'\x6b' + m + pk('<b', r.choice([-1, 2, 3, 127, -128, 0])) if k == 1 else b'\x69' + m + (pk('<H', imm(r) & 0xffff) if sz == 16 else pk('<I', imm(r))))
    return 'imul:%d:%d' % (sz, k), c, {}
def t_mov(r):
    k = r.randrange(12); sz = r.choice([8, 16, 32]); w = 0 if sz == 8 else 1
    if k == 0: c = sz_pre(sz) + bytes([0x88 | w]) + rmop(r, r.randrange(4) if sz != 8 else r.randrange(8), sz)[0]
    elif k == 1: c = sz_pre(sz) + bytes([0x8a | w]) + rmop(r, r.randrange(4) if sz != 8 else r.randrange(8), sz)[0]
    elif k == 2: c = sz_pre(sz) + bytes([(0xb0 if sz == 8 else 0xb8) + r.randrange(8 if sz == 8 else 4)]) + immb(r, sz)
    elif k == 3: c = sz_pre(sz) + bytes([0xc6 | w]) + rmop(r, 0, sz, True)[0] + immb(r, sz)
    elif k == 4: c = b'\x0f' + bytes([r.choice([0xb6, 0xb7, 0xbe, 0xbf])]) + rmop(r, r.randrange(4), 32, True, (0, 1, 2, 3))[0]
    elif k == 5: c = sz_pre(sz) + bytes([0x86 | w]) + rmop(r, r.randrange(4) if sz != 8 else r.randrange(8), sz)[0]
    elif k == 6: c = bytes([0x91 + r.randrange(3)])
    elif k == 7: c = b'\x8d' + mem(r.randrange(8), r.choice([6, 7, 3]), r.choice([0, 5, -9, 0x1000]), r.choice([None, 0, 1, 2, 3]), r.randrange(4)) if r.random() < .8 else r.choice([b'\x98', b'\x99', b'\x66\x98', b'\x66\x99'])
    elif k == 8: c = r.choice([bytes([0x50 + r.randrange(8)]), b'\x6a' + pk('<b', r.choice([-1, 5])), b'\x68' + pk('<I', imm(r)), b'\xff' + rmop(r, 6, 32, True)[0]]) + r.choice([bytes([0x58 + r.randrange(4)]), b'\x8f' + rmop(r, 0, 32, True, (0, 1, 2, 3))[0]])
    elif k == 9: c = b'\x0f' + bytes([0x40 + r.randrange(16)]) + rmop(r, r.randrange(4), 32, True)[0]; c = setter(r) + c
    elif k == 11: c = r.choice([b'\x60\xb8' + pk('<I', imm(r)) + b'\x61', b'\x60\x8b\x44\x24\x0c\x89\x45\x20\x61', b'\x60\x8b\x44\x24\x1c\x89\x45\x24\x8b\x44\x24\x10\x89\x45\x28\x61', b'\x60\x68' + pk('<I', imm(r)) + b'\x8f\x44\x24\x04\x61'])   # pushad/popad (Session 30)
    else: c = setter(r) + b'\x0f' + bytes([0x90 + r.randrange(16)]) + rmop(r, 0, 8, True)[0]
    return 'mov:%d' % k + ('' if k in (7, 8, 9, 10, 11) else ':%d' % sz), c, {}
def xm(r, reg, mem_ok=True, align=False, regs=range(8)):
    if mem_ok and r.random() < .4: return mem(reg, r.choice([6, 7]), r.choice([0, 16, -32, 0x40]) if align else r.choice([0, 8, -16, 4, 0x20, 12])), 1
    return bytes([0xc0 | (reg << 3) | r.choice(list(regs))]), 0
def t_sse(r, nan=False):
    fam = r.choice(['arith', 'arith', 'logic', 'mov', 'cvt', 'cmp', 'cvt2', 'cmp'])
    d = r.randrange(8)
    if fam == 'arith':
        mn, op = r.choice([('sqrt', 0x51), ('add', 0x58), ('mul', 0x59), ('sub', 0x5c), ('min', 0x5d), ('div', 0x5e), ('max', 0x5f)]); pf = r.choice([b'\xf2', b'\xf3'])
        c = pf + b'\x0f' + bytes([op]) + xm(r, d)[0]; name = '%s%s' % (mn, 'sd' if pf == b'\xf2' else 'ss')
    elif fam == 'logic':
        op = r.choice([0x54, 0x55, 0x56, 0x57]); pf = r.choice([b'', b'\x66']); m, ism = xm(r, d, align=True); c = pf + b'\x0f' + bytes([op]) + m; name = 'logic%x' % op
    elif fam == 'mov':
        k = r.randrange(9); m, ism = xm(r, d, align=True)
        c = [b'\xf2\x0f\x10', b'\xf3\x0f\x10', b'\xf2\x0f\x11', b'\xf3\x0f\x11', b'\x0f\x28', b'\x66\x0f\x29', b'\xf3\x0f\x7e', b'\x66\x0f\xd6', b'\x66\x0f\x6f'][k] + (m if k != 5 and k != 7 or True else m)
        name = ['movsd_ld', 'movss_ld', 'movsd_st', 'movss_st', 'movaps_ld', 'movapd_st', 'movq_ld', 'movq_st', 'movdqa_ld'][k]
        if k in (2, 3, 5, 7) and not ism: pass
    elif fam == 'cvt':
        k = r.randrange(6); pf = r.choice([b'\xf2', b'\xf3']); m, ism = rmop(r, d, 32, True, (0, 1, 2, 3))
        if k < 2: c = pf + b'\x0f\x2a' + m; name = 'cvtsi2s' + ('d' if pf == b'\xf2' else 's')
        else:
            m2, _ = xm(r, r.randrange(4)); c = pf + b'\x0f' + bytes([0x2c if k < 4 else 0x2d]) + m2; name = ('cvtt' if k < 4 else 'cvt') + ('sd' if pf == b'\xf2' else 'ss') + '2si'
    elif fam == 'cvt2':
        pf = r.choice([b'\xf2', b'\xf3']); c = pf + b'\x0f\x5a' + xm(r, d)[0]; name = 'cvtsd2ss' if pf == b'\xf2' else 'cvtss2sd'
        c2 = r.choice([b'\x66\x0f\x6e' + rmop(r, d, 32, True, (0, 1, 2, 3))[0], b'\x66\x0f\x7e' + rmop(r, d, 32, True, (0, 1, 2, 3))[0]])
        if r.random() < .4: c, name = c2, 'movd'
    else:
        pf = r.choice([b'\x66', b'']); op = r.choice([0x2e, 0x2f]); c = pf + b'\x0f' + bytes([op]) + xm(r, d)[0] + rb() + (jccs(r) if r.random() < .5 else cmovs(r)); name = 'ucomis%s' % ('d' if pf else 's')
    return 'sse:' + name, c, {'nan': nan}
FAMS = {'alu': t_alu, 'test': t_test, 'shift': t_shift, 'unary': t_unary, 'incdec': t_incdec, 'imul': t_imul, 'mov': t_mov, 'sse': t_sse, 'ssenan': lambda r: t_sse(r, True)}

def main(a, D):
    W, U = D.Worker(), D.UC(); t0 = time.time(); stats = collections.Counter(); unsup = collections.Counter(); bad = collections.defaultdict(list); tot = collections.Counter()
    for fam, gen in FAMS.items():
        if a.only and a.only not in fam: continue
        r = random.Random(a.seed * 7919 + hash(fam) % 1000)
        for s in range(a.seeds * 20):
            name, code, fl = gen(r); code = code + b'\xc3'
            case = D.gen_case(r, nan=fl.get('nan', False), ptrs=(5, 6, 7)); case['regs'][2] = r.randrange(0, 6) if r.random() < .6 else case['regs'][2]
            for k in range(1, 4):
                if r.random() < .4 and case['regs'][k] >= D.ARENA: case['regs'][k] = r.choice(D.EDGE) if hasattr(D, 'EDGE') else r.choice(EDGE)
            case['regs'][2] = case['regs'][2] if r.random() < .5 else r.choice([0, 1, 2, 3, 0xffffffff, 0x80000000])
            if name.startswith('mov:6') or name.startswith('mov:7'): pass
            w = W.call({'op': 'load', 'id': 's', 'code': base64.b64encode(code).decode(), 'at': D.CODE, 'entry': D.CODE, 'lo': D.CODE, 'hi': D.CODE + len(code)})
            tot[fam] += 1
            if 'ok' not in w: unsup[name + ' ' + str(w.get('unsup') or w.get('err'))[:60]] += 1; continue
            u = U.run(case, code, D.CODE, D.CODE, D.CODE, D.CODE + len(code))
            if 'skip' in u: stats['skip:' + u['skip'][:22]] += 1; continue
            wr = W.call({'op': 'run', 'id': 's', 'img': case['img'], 'patches': case['patches'], 'regs': case['regs'], 'xmm': case['xmm']})
            df = D.compare(u, wr, case)
            if df: stats['DIVERGE'] += 1; bad[name].append((code, df, case))
            else: stats['same'] += 1
    for name, l in sorted(bad.items()):
        print('DIVERGE %s x%d: %s\n   code=%s\n   %s\n   regs0=%s' % (name, len(l), '; '.join(l[0][1][:3]), l[0][0].hex(), D.dis(l[0][0], D.CODE, 12), [hex(x) for x in l[0][2]['regs']]))
    print('UNSUP (not translated):'); [print('  ', v, k) for k, v in unsup.most_common(40)]
    print('synth: %.0fs' % (time.time() - t0), dict(stats), dict(tot), 'diverging kinds:', len(bad))
