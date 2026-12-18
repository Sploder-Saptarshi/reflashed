// Node host: loads ELF PT_LOAD segments into wasm memory and runs the lifted entry point.
const fs = require('fs');
const [,, wasmPath, elfPath, ...args] = process.argv;
const elf = fs.readFileSync(elfPath);
const memory = new WebAssembly.Memory({ initial: 4096, maximum: 32768 }); // 256MB start
const u8 = () => new Uint8Array(memory.buffer);
const dv = () => new DataView(memory.buffer);
const cstr = (p) => { const m = u8(); let e = p; while (m[e]) e++; return Buffer.from(m.subarray(p, e)).toString(); };

// ---- load ELF ----
const phoff = elf.readUInt32LE(28), phentsize = elf.readUInt16LE(42), phnum = elf.readUInt16LE(44);
const entry = elf.readUInt32LE(24);
for (let i = 0; i < phnum; i++) {
  const o = phoff + i * phentsize;
  if (elf.readUInt32LE(o) !== 1) continue;
  const off = elf.readUInt32LE(o + 4), va = elf.readUInt32LE(o + 8), fsz = elf.readUInt32LE(o + 16);
  u8().set(elf.subarray(off, off + fsz), va);
}

const enc = new TextEncoder();
const wasi = new Proxy({
  fd_write: (fd, iovs, n, nw) => { let t = 0; const m = u8(), d = dv(); for (let i = 0; i < n; i++) { const p = d.getUint32(iovs + 8*i, true), l = d.getUint32(iovs + 8*i + 4, true);
      (fd === 2 ? process.stderr : process.stdout).write(Buffer.from(m.subarray(p, p + l))); t += l; } d.setUint32(nw, t, true); return 0; },
  fd_read: () => 8, fd_close: () => 0, fd_seek: () => 70, fd_sync: () => 0,
  fd_fdstat_get: (fd, p) => { dv().setUint8(p, fd < 3 ? 2 : 4); return 0; },
  fd_prestat_get: () => 8, fd_prestat_dir_name: () => 8,
  environ_sizes_get: (c, s) => { dv().setUint32(c, 0, true); dv().setUint32(s, 0, true); return 0; }, environ_get: () => 0,
  args_sizes_get: (c, s) => { dv().setUint32(c, 0, true); dv().setUint32(s, 0, true); return 0; }, args_get: () => 0,
  clock_time_get: (id, prec, p) => { dv().setBigUint64(p, id === 0 ? BigInt(Date.now()) * 1000000n : process.hrtime.bigint(), true); return 0; },
  clock_res_get: (id, p) => { dv().setBigUint64(p, 1000n, true); return 0; },
  random_get: (p, n) => { require('crypto').randomFillSync(u8().subarray(p, p + n)); return 0; },
  proc_exit: (c) => process.exit(c),
  path_open: () => 44, path_filestat_get: () => 44, path_unlink_file: () => 44, path_create_directory: () => 44,
  sched_yield: () => 0, poll_oneoff: () => 58,
}, { get: (t, k) => t[k] || (() => 52) });
const imports = { wasi_snapshot_preview1: wasi, env: {
  memory,
  host_exit: (c) => { console.error('exit', c); process.exit(c); },
  host_log: (p) => { console.error('import call:', cstr(p)); },
  host_trap: (w, a) => { console.error(`TRAP: ${cstr(w)} @0x${a.toString(16)}`); },
  fmod: (a, b) => a % b, fminf: Math.min, fmaxf: Math.max,
  ldexp: (x, e) => x * Math.pow(2, e),
  frexp: (x, p) => { if (x === 0 || !isFinite(x)) { dv().setInt32(p, 0, true); return x; }
    let e = Math.max(-1023, Math.floor(Math.log2(Math.abs(x))) + 1); let f = x * Math.pow(2, -e);
    while (Math.abs(f) < 0.5) { f *= 2; e--; } while (Math.abs(f) >= 1) { f /= 2; e++; }
    dv().setInt32(p, e, true); return f; },
}};
WebAssembly.instantiate(fs.readFileSync(wasmPath), imports).then(({ instance }) => {
  const ex = instance.exports;
  const sym = (n) => ex[n] instanceof WebAssembly.Global ? ex[n].value : undefined;
  const w32 = (name, v) => dv().setUint32(sym(name), v >>> 0, true);
  // stack + TLS
  const STACK_TOP = 0x0f000000; const TLS = 0x0e000000;
  let sp = STACK_TOP;
  const strs = [elfPath, ...args]; const ptrs = [];
  for (const s of strs) { sp -= s.length + 1; u8().set(Buffer.from(s + '\0'), sp); ptrs.push(sp); }
  sp &= ~15; sp -= 4 * (ptrs.length + 3);
  dv().setUint32(sp, ptrs.length, true);
  ptrs.forEach((p, i) => dv().setUint32(sp + 4 + 4 * i, p, true));
  w32('esp', sp); w32('gs_base', TLS); w32('fs_base', TLS);
  dv().setUint32(TLS, TLS, true);         // %gs:0 self pointer
  const fn = ex['f_' + entry.toString(16).padStart(8, '0')];
  console.error('running entry', entry.toString(16));
  try { fn(); } catch (e) { console.error('wasm exception:', e.message); process.exitCode = 1; }
});
