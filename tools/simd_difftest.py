#!/usr/bin/env python3
"""Session 37: differential test of tools/simd.py rewrites. Lifts a list of SIMD instructions with the OLD simd.py (git HEAD~N via --old FILE)
and the CURRENT one, compiles both to wasm (clang) and compares xmm/mm results on random + edge inputs in node.
usage: simd_difftest.py <pp.elf> <outdir> [--old old_simd.py]   (prints PASS/FAIL per instruction)"""
import sys, os, subprocess, importlib.util, json, shutil
T = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, T)
elf, out = sys.argv[1], sys.argv[2]; os.makedirs(out, exist_ok=True)
old = sys.argv[sys.argv.index('--old') + 1] if '--old' in sys.argv else None
import capstone
def hx(s): return bytes.fromhex(s.replace(' ', ''))
# (name, bytes) -- reg/reg forms, xmm1,xmm2 (66 0f ..) and mm1,mm2 (0f ..); modrm c8 = reg1,reg0?  use ca = 1,2
OPS = {}
for mn, op in [('paddb','fc'),('paddw','fd'),('paddd','fe'),('psubb','f8'),('psubw','f9'),('psubd','fa'),('paddsb','ec'),('paddsw','ed'),('paddusb','dc'),('paddusw','dd'),
  ('psubsb','e8'),('psubsw','e9'),('psubusb','d8'),('psubusw','d9'),('pmullw','d5'),('pmulhw','e5'),('pmulhuw','e4'),('pmaddwd','f5'),('pand','db'),('por','eb'),('pxor','ef'),('pandn','df'),
  ('pcmpeqb','74'),('pcmpeqw','75'),('pcmpeqd','76'),('pcmpgtb','64'),('pcmpgtw','65'),('pcmpgtd','66'),('pminub','da'),('pmaxub','de'),('pminsw','ea'),('pmaxsw','ee'),
  ('pavgb','e0'),('pavgw','e3'),('psadbw','f6'),('packsswb','63'),('packuswb','67'),('packssdw','6b'),('punpcklbw','60'),('punpcklwd','61'),('punpckldq','62'),
  ('punpckhbw','68'),('punpckhwd','69'),('punpckhdq','6a'),('pmuludq','f4'),('psllw','f1'),('pslld','f2'),('psllq','f3'),('psrlw','d1'),('psrld','d2'),('psrlq','d3'),('psraw','e1'),('psrad','e2')]:
    OPS[mn + ' mm1,mm2'] = hx('0f %s ca' % op); OPS[mn + ' xmm1,xmm2'] = hx('66 0f %s ca' % op)
for mn, mod, ext in [('psllw',0x71,6),('psrlw',0x71,2),('psraw',0x71,4),('pslld',0x72,6),('psrld',0x72,2),('psrad',0x72,4)]:
    for im in (1, 3, 15):
        OPS[f'{mn} mm1,{im}'] = hx('0f %02x %02x %02x' % (mod, 0xc0 | (ext << 3) | 1, im)); OPS[f'{mn} xmm1,{im}'] = hx('66 0f %02x %02x %02x' % (mod, 0xc0 | (ext << 3) | 1, im))
OPS['pshufw mm1,mm2,0x1b'] = hx('0f 70 ca 1b'); OPS['pshufd xmm1,xmm2,0x1b'] = hx('66 0f 70 ca 1b'); OPS['pshuflw xmm1,xmm2,0xb1'] = hx('f2 0f 70 ca b1')
OPS['movq mm1,mm2'] = hx('0f 6f ca'); OPS['movdqa xmm1,xmm2'] = hx('66 0f 6f ca')
OPS['pmovmskb eax,xmm2'] = hx('66 0f d7 c2'); OPS['pmovmskb eax,mm2'] = hx('0f d7 c2')
OPS['pshufb xmm1,xmm2'] = hx('66 0f 38 00 ca'); OPS['pshufb mm1,mm2'] = hx('0f 38 00 ca')
OPS['phaddw mm1,mm2'] = hx('0f 38 01 ca'); OPS['phaddw xmm1,xmm2'] = hx('66 0f 38 01 ca')
def lift_all(simd_path, tag):
    sys.modules.pop('simd', None); sys.modules.pop('lifter', None)
    d = os.path.join(out, 'mod_' + tag); os.makedirs(d, exist_ok=True)
    for f in os.listdir(T):
        if f.endswith('.py') and f != 'simd.py': shutil.copy(os.path.join(T, f), d)
    shutil.copy(simd_path, os.path.join(d, 'simd.py'))
    sys.path.insert(0, d)
    import lifter
    img = lifter.Image(elf); L = lifter.Lifter(img); res = {}
    for k, b in OPS.items():
        ins = next(lifter.md.disasm(b, 0x1000, 1), None)
        if ins is None: res[k] = None; continue
        try: res[k] = ' '.join(L.lift(ins, None))
        except Exception as e: res[k] = None
    sys.path.pop(0); return res
new = lift_all(os.path.join(T, 'simd.py'), 'new')
oldr = lift_all(old, 'old') if old else new
def emit(res, path):
    ks = list(OPS)
    with open(path, 'w') as f:
        f.write('#include "rt.h"\n')
        for n, k in enumerate(ks):
            f.write(f'void t_{n}(void){{ {res[k] if res[k] else ""} }}\n')
    return ks
ks = emit(new, out + '/new.c'); emit(oldr, out + '/old.c')
rt = '/home/user/work/gen_simd'
for tag in ('old', 'new'):
    subprocess.check_call(f'clang --target=wasm32 -O1 -msimd128 -w -I{rt} -c {out}/{tag}.c -o {out}/{tag}.o', shell=True)
    open(out + '/defs.c', 'w').write('#include "rt.h"\nu64x2 xmm[8]; u64x1 mm[8]; u32 eax,ecx,edx,ebx,esp,ebp,esi,edi,fs_base,gs_base,df;\nvoid*p_xmm(void){return xmm;} void*p_mm(void){return mm;} void*p_eax(void){return &eax;}\n'
        'u64x2 psadbw16(u8x16 a,u8x16 b){u64x2 r={0,0}; for(int h=0;h<2;h++){u64 s=0; for(int i=0;i<8;i++){int x=a[h*8+i],y=b[h*8+i]; s+=x>y?x-y:y-x;} r[h]=s;} return r;}\n'
        'u64x1 psadbw8(u8x8 a,u8x8 b){u64 s=0; for(int i=0;i<8;i++){int x=a[i],y=b[i]; s+=x>y?x-y:y-x;} return (u64x1){s};}\n'
        'u8x16 pshufb16(u8x16 a,u8x16 m){u8x16 r; for(int i=0;i<16;i++) r[i]=(m[i]&0x80)?0:a[m[i]&15]; return r;}\n'
        'u8x8 pshufb8(u8x8 a,u8x8 m){u8x8 r; for(int i=0;i<8;i++) r[i]=(m[i]&0x80)?0:a[m[i]&7]; return r;}\n')
    subprocess.check_call(f'clang --target=wasm32 -O1 -msimd128 -w -I{rt} -c {out}/defs.c -o {out}/defs.o', shell=True)
    subprocess.check_call(f'wasm-ld --no-entry --export-all --allow-undefined {out}/{tag}.o {out}/defs.o -o {out}/{tag}.wasm', shell=True)
json.dump(ks, open(out + '/names.json', 'w'))
