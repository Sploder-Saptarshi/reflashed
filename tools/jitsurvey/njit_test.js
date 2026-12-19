// offline test of web/jit.js: node tools/jitsurvey/njit_test.js <dir with native NanoJIT dumps (*.bin)> [lens.json]
// translates every function (55 8b ec ...) of the last snapshot of each buffer, validates the wasm, prints unsupported stats;
// with a 2nd arg dumps linear-decode instruction lengths for comparison with capstone (tools/jitsurvey/njit_lens.py).
const fs = require('fs'), path = require('path'), { decode, translate, Unsup } = require('../../web/jit.js');
const dir = process.argv[2], last = {};
for (const f of fs.readdirSync(dir).filter((f) => f.endsWith('.bin')).sort()) { const m = /^(\w+?)_(\d+)_([0-9a-f]+)_/.exec(f); if (m) last[m[1] + m[3]] = f; }
const BASE = 0x200000, cfg = { reg: [0x100, 0x104, 0x108, 0x10c, 0x110, 0x114, 0x118, 0x11c], xmm: 0x200, fpuTop: 0x300, fpuSt: 0x310, robust: process.env.NJIT_ROBUST ? 1 : 0, force: process.env.NJIT_ROBUST === 'force' ? 1 : 0 };  // NJIT_ROBUST=1|force: Session 30 host-stepper translation mode
let ok = 0, fail = 0, valid = 0, bytes = 0, wb = 0; const why = {}, lens = [];
for (const f of Object.values(last)) {
  const b = fs.readFileSync(path.join(dir, f)), mem = new Uint8Array(BASE + b.length + 0x1000); mem.set(b, BASE);
  for (let i = 0; i + 3 <= b.length; i++) if (b[i] === 0x55 && b[i + 1] === 0x8b && b[i + 2] === 0xec) {
    const e = BASE + i;
    if (process.argv[3]) { let a = e; const l = []; for (let n = 0; n < 3000; n++) { const d = decode(mem, a); if (!d || d.unsup) { l.push([a - BASE, 0, d && d.unsup]); break; } l.push([a - BASE, d.len, d.mn]); a += d.len; if (d.mn === 'ret') break; } lens.push({ f, off: i, l }); }
    try { const r = translate(mem, e, BASE, BASE + b.length, cfg); ok++; bytes += r.hi - r.lo; wb += r.bytes.length; if (WebAssembly.validate(r.bytes)) valid++; else { console.log('INVALID', f, i.toString(16)); fs.writeFileSync('/tmp/jt/bad_' + i + '.wasm', r.bytes); } }
    catch (x) { fail++; if (process.env.V && x instanceof Unsup) console.log(f, 'entry', i.toString(16), x.why, 'at', ((x.a>>>0)-BASE).toString(16), [...mem.slice(x.a, x.a+8)].map(v=>v.toString(16).padStart(2,'0')).join(' '));
    const w = x instanceof Unsup ? x.why : 'EXC ' + x.stack.split('\n').slice(0, 2).join(' '); why[w] = (why[w] || 0) + 1; if (!(x instanceof Unsup)) console.log(f, i.toString(16), w); }
  }
}
console.log({ ok, fail, valid, x86Bytes: bytes, wasmBytes: wb }, why);
if (process.argv[3]) fs.writeFileSync(process.argv[3], JSON.stringify(lens));
