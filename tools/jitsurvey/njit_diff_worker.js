// worker for njit_diff.py: line-delimited JSON over stdin/stdout. Runs web/jit.js translations in node with jit_call stubbed.
// requests: {op:'init', img:path, aw, as, gw, gs} | {op:'load', id, code(b64), at, entry, lo, hi} | {op:'run', id, img, patches, regs, xmm, esp}
const fs = require('fs'), path = require('path'), readline = require('readline');
const { translate, Unsup, Stepper } = require(path.join(__dirname, '../../web/jit.js'));
const REG = 0x100, XMM = 0x200, FT = 0x300, FS = 0x310, PAGES = 272;
const cfg = { reg: [0, 1, 2, 3, 4, 5, 6, 7].map((i) => REG + 4 * i), xmm: XMM, fpuTop: FT, fpuSt: FS, robust: process.env.NJIT_ROBUST ? 1 : 0, force: process.env.NJIT_ROBUST === 'force' ? 1 : 0 };  // NJIT_ROBUST=1|force: Session 30 host-stepper mode (force = every steppable insn goes through the stepper)
const memory = new WebAssembly.Memory({ initial: PAGES }), u8 = new Uint8Array(memory.buffer), u32 = new Uint32Array(memory.buffer), f64 = new Float64Array(memory.buffer);
const stepper = new Stepper(() => memory, cfg);
let imgs, W, fns = new Map(), calls = [];
const M = 0xffffffff;
function hs(t, a) { let h = t >>> 0; for (const x of a) h = (Math.imul(h ^ x, 0x9E3779B1) ^ (h >>> 15)) >>> 0; return h; }
function jit_call(t) {
  t >>>= 0; const esp = u32[(REG + 16) >> 2], args = [0, 1, 2, 3].map((i) => u32[((esp + 4 + 4 * i) >>> 0) >> 2]);
  calls.push([t, ...args]); let h = hs(t, args); const e = h;
  const ptr = (v) => (v & 1) ? (W.aw0 + (((v >>> 1) % (W.as - 0x4000)) & ~3)) >>> 0 : v;
  u32[REG >> 2] = ptr(e); u32[(REG + 4) >> 2] = hs(e, [1]); u32[(REG + 8) >> 2] = hs(e, [2]); u32[(REG + 16) >> 2] = (esp + 4) >>> 0;
}
const send = (o) => process.stdout.write(JSON.stringify(o) + '\n');
function handle(r) {
  if (r.op === 'init') { W = { aw0: r.aw, as: r.as, gw0: r.gw, gs: r.gs, cw: r.cw }; const b = fs.readFileSync(r.img); imgs = []; const sz = r.as + r.gs; for (let i = 0; i * sz < b.length; i++) imgs.push(b.subarray(i * sz, (i + 1) * sz)); return { ok: 1, n: imgs.length }; }
  if (r.op === 'load') {
    const code = Buffer.from(r.code, 'base64'); u8.fill(0, W.cw, W.cw + 0x20000); u8.set(code, r.at);
    try {
      const t = translate(u8, r.entry, r.lo, r.hi, cfg);
      if (!WebAssembly.validate(t.bytes)) return { err: 'invalid-wasm' };
      const inst = new WebAssembly.Instance(new WebAssembly.Module(t.bytes), { env: { memory, jit_call, xs: (a) => stepper.step(a), gf: () => stepper.ef } });
      fns.set(r.id, inst.exports.f); if (fns.size > 400) fns.delete(fns.keys().next().value);
      return { ok: 1, n: t.n, blocks: t.blocks, wasm: t.bytes.length, wasmb64: r.dump ? Buffer.from(t.bytes).toString('base64') : undefined };
    } catch (x) { return x instanceof Unsup ? { unsup: x.why, at: (x.a >>> 0) } : { err: 'EXC ' + x.stack.split('\n').slice(0, 3).join(' | ') }; }
  }
  if (r.op === 'run') {
    const f = fns.get(r.id); if (!f) return { err: 'nofn' };
    u8.fill(0, 0x100, 0x400); const img = imgs[r.img];
    u8.set(img.subarray(0, W.as), W.aw0); u8.set(img.subarray(W.as), W.gw0);
    if (r.code) { u8.fill(0, W.cw, W.cw + 0x20000); u8.set(Buffer.from(r.code, 'base64'), r.at); }
    for (const [a, v] of r.patches) u32[a >> 2] = v;
    const ini = u8.slice(W.aw0, W.aw0 + W.as), ing = u8.slice(W.gw0, W.gw0 + W.gs);
    r.regs.forEach((v, i) => { u32[(REG + 4 * i) >> 2] = v; });
    for (let i = 0; i < 8; i++) { const h = Buffer.from(r.xmm[i], 'hex'); u8.set(h, XMM + 16 * i); }
    calls = []; let err = null;
    try { f(); } catch (x) { err = String(x.message || x); }
    const regs = [0, 1, 2, 3, 4, 5, 6, 7].map((i) => u32[(REG + 4 * i) >> 2]), xmm = []; for (let i = 0; i < 8; i++) xmm.push(Buffer.from(u8.subarray(XMM + 16 * i, XMM + 16 * i + 16)).toString('hex'));
    const diffs = [];
    const scan = (base, ini2, n) => { for (let i = 0; i < n; i++) if (u8[base + i] !== ini2[i]) { let j = i; while (j < n && u8[base + j] !== ini2[j]) j++; diffs.push([base + i, Buffer.from(u8.subarray(base + i, base + j)).toString('hex')]); i = j; } };
    scan(W.aw0, ini, W.as); scan(W.gw0, ing, W.gs);
    return { regs, xmm, diffs, calls, err };
  }
  return { err: 'badop' };
}
readline.createInterface({ input: process.stdin }).on('line', (l) => { let o; try { o = handle(JSON.parse(l)); } catch (x) { o = { err: 'WORKER ' + x.stack }; } send(o); });
