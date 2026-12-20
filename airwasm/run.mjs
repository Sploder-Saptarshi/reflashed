// run.mjs <air.wasm> <file.abc>...: runs ABC files in AIR's engine (node); prints results and timings
import fs from 'fs';
const [wasmPath, ...abcs] = process.argv.slice(2);
let mem;
const dec = new TextDecoder();
const t0 = performance.now();
const env = {
  host_write: (fd, p, n) => process.stdout.write(dec.decode(new Uint8Array(mem.buffer, p, n))),
  host_now: () => performance.now(),
  host_date: () => Date.now(),
  host_abort: (c) => { throw new Error('host_abort ' + c); },
  m_sin: Math.sin, m_cos: Math.cos, m_tan: Math.tan, m_asin: Math.asin, m_acos: Math.acos, m_atan: Math.atan,
  host_jit_compile: (p, n) => {   // one JIT-compiled method: instantiate it and put it in the table
    try {
      const bytes = new Uint8Array(mem.buffer, p, n).slice();
      const m = new WebAssembly.Module(bytes);
      const f = new WebAssembly.Instance(m, { e: { m: mem, t: x.__indirect_function_table, sp: x.__stack_pointer, lj: x.__c_longjmp } }).exports.f;
      const t = x.__indirect_function_table, i = t.grow(1); t.set(i, f);
      if (process.env.AIRJIT_SAVE) fs.writeFileSync(`${process.env.AIRJIT_SAVE}/${i}.wasm`, bytes);
      return i;
    } catch (e) {
      console.log('jit: wasm rejected:', e.message);
      if (process.env.AIRJIT_DUMP) fs.writeFileSync(process.env.AIRJIT_DUMP, new Uint8Array(mem.buffer, p, n));
      return 0;
    }
  },
  m_atan2: Math.atan2, m_exp: Math.exp, m_log: Math.log, m_pow: Math.pow, m_fmod: (a, b) => a % b,
};
let x;
const { instance } = await WebAssembly.instantiate(fs.readFileSync(wasmPath), { env });
x = instance.exports; mem = x.memory;
if (x._initialize) x._initialize();
const u32 = (g) => new Uint32Array(mem.buffer, g.value, 4);
if (x.airjit_enabled && process.env.AIRJIT === '0') u32(x.airjit_enabled)[0] = 0;
if (x.airjit_trace && process.env.AIRJIT_TRACE) u32(x.airjit_trace)[0] = +process.env.AIRJIT_TRACE;
if (process.env.AIR_GC_MODE) new Int32Array(mem.buffer, x.air_gc_mode.value, 1)[0] = +process.env.AIR_GC_MODE;
if (process.env.AIR_GC_DRC) new Int32Array(mem.buffer, x.air_gc_drc.value, 1)[0] = +process.env.AIR_GC_DRC;
const ti = performance.now();
const ok = x.air_init();
console.log(`init ${ok ? 'ok' : 'FAILED'} ${(performance.now() - ti).toFixed(1)} ms (load ${(ti - t0).toFixed(1)} ms)`);
if (!ok) process.exit(1);
if (process.env.AIRJIT_ALL) { const t = performance.now(); const n = x.air_jit_all();
  console.log(`jit all: ${n} builtin methods compiled in ${(performance.now() - t).toFixed(0)} ms [jit ${u32(x.airjit_stats).join(' ')} | wasm ${u32(x.airjit_wstats).join(' ')}]`); }
for (const f of abcs) {
  const b = fs.readFileSync(f);
  const p = x.air_alloc(b.length);
  new Uint8Array(mem.buffer, p, b.length).set(b);
  const t = performance.now();
  process.stdout.write(`${f.split('/').pop()}: `);
  x.air_run(p, b.length);
  console.log(`  ${(performance.now() - t).toFixed(1)} ms` + (x.airjit_stats ? `  [jit ${u32(x.airjit_stats).join(' ')} | wasm ${x.airjit_wstats ? u32(x.airjit_wstats).join(' ') : ''}]` : ''));
}
