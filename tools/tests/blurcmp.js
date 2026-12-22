// run by blurcmp.sh
const m = new WebAssembly.Module(require('fs').readFileSync(process.argv[2]));
let x, brk; const alloc = (n) => { const p = brk; brk = (brk + (n >>> 0) + 31) & ~15; return p; };
const env = {}, imports = { env };
for (const i of WebAssembly.Module.imports(m)) (imports[i.module] ||= {})[i.name] = i.kind === 'function' ? (() => { throw new Error('called ' + i.name); })
  : i.kind === 'global' ? new WebAssembly.Global({ value: 'i32', mutable: true }, 0) : i.kind === 'tag' ? new WebAssembly.Tag({ parameters: ['i32'] }) : undefined;
env.malloc = alloc; env.free = env._ZN4MMgc12SystemDeleteEPv = () => {}; env._ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE = alloc;
env.floor = Math.floor;
env.memset = (p, c, n) => { new Uint8Array(x.memory.buffer).fill(c, p, p + n); return p; };
x = new WebAssembly.Instance(m, imports).exports;
const orig = x.air_orig_BoxBlurPass, ours = x._ZL11BoxBlurPassPhiS_ijjdi, base = (x.__heap_base.value + 15) & ~15, u8 = new Uint8Array(x.memory.buffer);
let seed = 12345; const rnd = (n) => { seed = (Math.imul(seed, 1103515245) + 12345) >>> 0; return (seed >>> 8) % n; };
const run = (f, w, h, ss, ds, blur, q, src, dst) => { brk = dst + ds * w + 64; f(src, ss, dst, ds, w, h, blur, q); };
let bad = 0, cases = 6000;
for (let c = 0; c < cases && !bad; c++) {
  const w = 1 + rnd(c % 7 ? 90 : 600), h = 1 + rnd(c % 3 ? 9 : 40), ss = 4 * (w + rnd(4)), ds = 4 * (h + rnd(4)), q = 1 + rnd(4), blur = rnd(3) ? rnd(26000) / 100 : rnd(3) ? 1 + rnd(255) : 2 ** rnd(8), kind = rnd(5);
  const src = base, d1 = src + ss * h + 64, flat = rnd(256);
  const bx = rnd(w), bw = rnd(20), by = rnd(h), bh = rnd(12);
  for (let i = 0; i < ss * h; i += 4) {   // premultiplied pixels: random, opaque, flat runs, mostly transparent, or one block in a transparent image
    if (kind === 4) { const X = (i % ss) >> 2, Y = (i / ss) | 0; if (X < bx || X >= bx + bw || Y < by || Y >= by + bh) { u8.fill(0, src + i, src + i + 4); continue; } }
    const a = kind === 1 ? 255 : kind === 2 ? flat : kind === 3 && rnd(8) ? 0 : rnd(256);
    for (let k = 0; k < 3; k++) u8[src + i + k] = kind === 2 ? flat : rnd(a + 1); u8[src + i + 3] = a;
  }
  const out = [orig, ours].map((f) => { u8.fill(0x5a, d1, d1 + ds * w + 64); run(f, w, h, ss, ds, blur, q, src, d1); return u8.slice(d1, d1 + ds * w + 64); });
  for (let i = 0; i < out[0].length; i++) if (out[0][i] !== out[1][i]) { console.log('DIFF', { c, w, h, ss, ds, q, blur, kind, i, orig: out[0][i], ours: out[1][i] }); bad = 1; break; }
}
console.log(bad ? 'FAIL' : `${cases} cases identical`);
const w = 720, h = 1280, src = base, dst = src + w * h * 4 + 64; for (let i = 0; i < w * h * 4; i++) u8[src + i] = i % 4 === 3 ? 255 : rnd(256);
for (const [n, f] of [['AIR', orig], ['ours', ours]]) { let best = 1e9; for (let k = 0; k < 8; k++) { const t = performance.now(); run(f, w, h, w * 4, h * 4, 40.5, 2, src, dst); best = Math.min(best, performance.now() - t); } console.log(n, best.toFixed(1) + ' ms (720x1280, blur 40.5, quality 2, one pass)'); }
// a layer as RECOVER_zook has: big, a fifth of it covered
{ const w = 3600, h = 2600, src = base, dst = src + w * h * 4 + 64, need = dst + w * h * 4 + (1 << 20); if (need > x.memory.buffer.byteLength) x.memory.grow((need - x.memory.buffer.byteLength + 65535) >> 16);
  const v = new Uint32Array(x.memory.buffer); for (let y = 0; y < h; y++) for (let i = 0; i < w; i++) v[(src >> 2) + y * w + i] = (y % 650) < 300 && (i % 1800) < 700 ? 0xff804020 : 0;
  for (const [n, f] of [['AIR', orig], ['ours', ours]]) { let best = 1e9; for (let k = 0; k < 4; k++) { const t = performance.now(); run(f, w, h, w * 4, h * 4, 60, 3, src, dst); best = Math.min(best, performance.now() - t); } console.log(n, 'sparse 3600x2600', best.toFixed(1) + ' ms'); } }
process.exit(bad);
