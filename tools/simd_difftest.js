// node tools/simd_difftest.js <outdir> : runs old.wasm/new.wasm from simd_difftest.py on random inputs, compares xmm/mm/eax
const fs = require('fs'); const d = process.argv[2]; const names = JSON.parse(fs.readFileSync(d + '/names.json'));
const load = (t) => { const m = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(`${d}/${t}.wasm`)), { env: {}, wasi_snapshot_preview1: {} }); const e = m.exports; return { memory: e.memory, xmm: e.p_xmm(), mm: e.p_mm(), eax: e.p_eax(), ...Object.fromEntries(Object.entries(e).filter(([k]) => k.startsWith('t_'))) }; };
const A = load('old'), B = load('new');
let seed = 12345; const rnd = () => { seed ^= seed << 13; seed ^= seed >>> 17; seed ^= seed << 5; return seed >>> 0; };
const edge = [0, 0xff, 0x7f, 0x80, 0x7fff, 0x8000, 0xffff, 0x7fffffff, 0x80000000, 0xffffffff, 1, 0xfffe, 0x7ffe];
function fill(e) { const m = new Uint8Array(e.memory.buffer); const x = e.xmm; const mode = rnd() % 3;
  for (let i = 0; i < 128 + 64; i++) { let v = rnd() & 255; if (mode == 1 && rnd() % 2) v = [0, 255, 127, 128][rnd() & 3]; if (mode == 2) v = (rnd() & 1) ? 0x7f + (rnd() & 3) : 0x80 + (rnd() & 1); m[x + i] = v; } }
let fail = 0;
for (let n = 0; n < names.length; n++) {
  let bad = 0, tot = 0;
  for (let it = 0; it < 3000; it++) {
    seed = (it * 2654435761 + n * 97 + 1) >>> 0; fill(A); seed = (it * 2654435761 + n * 97 + 1) >>> 0; fill(B);
    // shift counts for reg forms: xmm2 low qword small sometimes
    const ma = new Uint8Array(A.memory.buffer), mb = new Uint8Array(B.memory.buffer);
    if (it % 2) { const cv = rnd() % 70 === 0 ? 200 : (it >> 1) % 20; for (const [mm, e] of [[ma, A], [mb, B]]) { mm[e.xmm + 32] = cv; for (let k = 1; k < 8; k++) mm[e.xmm + 32 + k] = 0; mm[e.mm + 16] = cv; for (let k = 1; k < 8; k++) mm[e.mm + 16 + k] = 0; } }
    ma.set(ma.subarray(A.xmm, A.xmm + 128), A.xmm); // no-op
    A['t_' + n](); B['t_' + n]();
    // compare xmm (128 B) + mm (64 B); mm array follows xmm in memory? use symbol addresses
    const ca = Buffer.from(A.memory.buffer, A.xmm, 128), cb = Buffer.from(B.memory.buffer, B.xmm, 128);
    const ma2 = Buffer.from(A.memory.buffer, A.mm, 64), mb2 = Buffer.from(B.memory.buffer, B.mm, 64);
    const ea = new Uint32Array(A.memory.buffer, A.eax, 1)[0], eb = new Uint32Array(B.memory.buffer, B.eax, 1)[0];
    tot++; if (Buffer.compare(ca, cb) || Buffer.compare(ma2, mb2) || ea !== eb) { bad++; if (bad == 1 && process.env.V) console.log('  diff', names[n], it, ca.toString('hex').slice(0, 64), cb.toString('hex').slice(0, 64), ma2.toString('hex').slice(0,48), mb2.toString('hex').slice(0,48)); }
  }
  if (bad) fail++; console.log(bad ? 'FAIL' : 'PASS', names[n], bad ? `${bad}/${tot}` : '');
}
console.log('failed ops:', fail, 'of', names.length);
