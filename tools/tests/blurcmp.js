// run by blurcmp.sh
const m = new WebAssembly.Module(require('fs').readFileSync(process.argv[2]));
let x, brk; const alloc = (n) => { const p = brk; brk = (brk + (n >>> 0) + 31) & ~15; return p; };
const env = {}, imports = { env };
for (const i of WebAssembly.Module.imports(m)) (imports[i.module] ||= {})[i.name] = i.kind === 'function' ? (() => { throw new Error('called ' + i.name); })
  : i.kind === 'global' ? new WebAssembly.Global({ value: 'i32', mutable: true }, 0) : i.kind === 'tag' ? new WebAssembly.Tag({ parameters: ['i32'] }) : undefined;
env.malloc = alloc; env.free = env._ZN4MMgc12SystemDeleteEPv = () => {}; env._ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE = alloc;
env.floor = Math.floor;
x = new WebAssembly.Instance(m, imports).exports;
const orig = x.air_orig_BoxBlurPass, ours = x._ZL11BoxBlurPassPhiS_ijjdi, base = (x.__heap_base.value + 15) & ~15, u8 = new Uint8Array(x.memory.buffer);
let seed = 12345; const rnd = (n) => { seed = (Math.imul(seed, 1103515245) + 12345) >>> 0; return (seed >>> 8) % n; };
const run = (f, w, h, ss, ds, blur, q, src, dst) => { brk = dst + ds * w + 64; f(src, ss, dst, ds, w, h, blur, q); };
let bad = 0, cases = 6000;
for (let c = 0; c < cases && !bad; c++) {
  const w = 1 + rnd(c % 7 ? 90 : 600), h = 1 + rnd(9), ss = 4 * (w + rnd(4)), ds = 4 * (h + rnd(4)), q = 1 + rnd(4), blur = rnd(3) ? rnd(26000) / 100 : rnd(3) ? 1 + rnd(255) : 2 ** rnd(8), kind = rnd(4);
  const src = base, d1 = src + ss * h + 64, flat = rnd(256);
  for (let i = 0; i < ss * h; i += 4) {   // premultiplied pixels: random, opaque, flat runs, or mostly transparent
    const a = kind === 1 ? 255 : kind === 2 ? flat : kind === 3 && rnd(8) ? 0 : rnd(256);
    for (let k = 0; k < 3; k++) u8[src + i + k] = kind === 2 ? flat : rnd(a + 1); u8[src + i + 3] = a;
  }
  const out = [orig, ours].map((f) => { u8.fill(0x5a, d1, d1 + ds * w + 64); run(f, w, h, ss, ds, blur, q, src, d1); return u8.slice(d1, d1 + ds * w + 64); });
  for (let i = 0; i < out[0].length; i++) if (out[0][i] !== out[1][i]) { console.log('DIFF', { c, w, h, ss, ds, q, blur, kind, i, orig: out[0][i], ours: out[1][i] }); bad = 1; break; }
}
console.log(bad ? 'FAIL' : `${cases} cases identical`);
const w = 720, h = 1280, src = base, dst = src + w * h * 4 + 64; for (let i = 0; i < w * h * 4; i++) u8[src + i] = i % 4 === 3 ? 255 : rnd(256);
for (const [n, f] of [['AIR', orig], ['ours', ours]]) { let best = 1e9; for (let k = 0; k < 8; k++) { const t = performance.now(); run(f, w, h, w * 4, h * 4, 40.5, 2, src, dst); best = Math.min(best, performance.now() - t); } console.log(n, best.toFixed(1) + ' ms (720x1280, blur 40.5, quality 2, one pass)'); }
process.exit(bad);
