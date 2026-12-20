// Node host: loads ELF PT_LOAD segments into wasm memory and runs the lifted entry point.
/* FP32 >= .371 blocks all content after 2021-01-12 (EOL time bomb, 'EnableWhitelist blocks'); report a pre-EOL wall clock. FAKE_DATE=0 disables. */
const CLK_OFF = process.env.FAKE_DATE === '0' ? 0 : Date.UTC(2020, 11, 1) - Date.now();
globalThis.tStart = Date.now(); globalThis.waiters = new Map(); const fs = require('fs'); const path = require('path');
globalThis.dumpAudio = () => {
    if (globalThis.audio) { const A = globalThis.audio, pcm = Buffer.concat(A.chunks), h = Buffer.alloc(44);
      h.write('RIFF', 0); h.writeUInt32LE(36 + pcm.length, 4); h.write('WAVEfmt ', 8); h.writeUInt32LE(16, 16); h.writeUInt16LE(1, 20); h.writeUInt16LE(A.ch, 22); h.writeUInt32LE(A.rate, 24);
      h.writeUInt32LE(A.rate * A.ch * A.bytes, 28); h.writeUInt16LE(A.ch * A.bytes, 32); h.writeUInt16LE(A.bytes * 8, 34); h.write('data', 36); h.writeUInt32LE(pcm.length, 40);
      const wp = process.env.AUDIO_WAV || '/tmp/audio.wav'; fs.writeFileSync(wp, Buffer.concat([h, pcm])); console.error(`[audio] ${A.frames} frames ${A.rate} Hz ${A.ch} ch -> ${wp}`); }
};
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


const FS = new Map(); let nextFd = 4;               // fd -> {h, path, pos, dir}
const VFILES = { '/etc/adobe/mms.cfg': path.join(__dirname, 'mms.cfg') };   // virtual config: AS3JIT=0 (no x86 JIT output can run)
const rstr = (p, n) => { const t = Buffer.from(u8().subarray(p, p + n)).toString(); const r = t.startsWith('/') ? t : '/' + t; return VFILES[r] || r; };  // preopen fd 3 is '/'
const errno = (e) => ({ ENOENT: 44, EACCES: 2, EEXIST: 20, EISDIR: 31, ENOTDIR: 54 }[e.code] || 29);
const wasi = new Proxy({
  fd_write: (fd, iovs, n, nw) => { let t = 0; const m = u8(), d = dv(); for (let i = 0; i < n; i++) { const p = d.getUint32(iovs + 8*i, true), l = d.getUint32(iovs + 8*i + 4, true);
      const buf = Buffer.from(m.subarray(p, p + l));
      if (fd <= 2) (fd === 2 ? process.stderr : process.stdout).write(buf); else { const f = FS.get(fd); if (!f) return 8; fs.writeSync(f.h, buf, 0, l, f.pos); f.pos += l; }
      t += l; } d.setUint32(nw, t, true); return 0; },
  fd_read: (fd, iovs, n, nr) => { const f = FS.get(fd); if (process.env.RT_DBG && f) console.error("[read]", fd, f.path); if (!f) return fd === 0 ? (dv().setUint32(nr, 0, true), 0) : 8; if (f.h === null) return 31; let t = 0; const d = dv();
    for (let i = 0; i < n; i++) { const p = d.getUint32(iovs + 8*i, true), l = d.getUint32(iovs + 8*i + 4, true);
      const got = fs.readSync(f.h, u8(), p, l, f.pos); f.pos += got; t += got; if (got < l) break; }
    d.setUint32(nr, t, true); return 0; },
  fd_close: (fd) => { const f = FS.get(fd); if (f) { if (f.h !== null) fs.closeSync(f.h); FS.delete(fd); } return 0; },
  fd_seek: (fd, off, wh, np) => { const f = FS.get(fd); if (!f) return 70; off = Number(off);
    f.pos = wh === 0 ? off : wh === 1 ? f.pos + off : fs.fstatSync(f.h).size + off; dv().setBigUint64(np, BigInt(f.pos), true); return 0; },
  fd_tell: (fd, p) => { const f = FS.get(fd); if (!f) return 8; dv().setBigUint64(p, BigInt(f.pos), true); return 0; },
  fd_sync: () => 0,
  fd_fdstat_get: (fd, p) => { const d = dv(); const f = FS.get(fd);
    d.setUint8(p, fd < 3 ? 2 : f && f.dir ? 3 : 4); d.setUint16(p + 2, 0, true); d.setBigUint64(p + 8, 0x1fffffffn, true); d.setBigUint64(p + 16, 0x1fffffffn, true); return 0; },
  fd_prestat_get: (fd, p) => { if (fd !== 3) return 8; dv().setUint8(p, 0); dv().setUint32(p + 4, 1, true); return 0; },
  fd_prestat_dir_name: (fd, p, n) => { u8()[p] = 47; return 0; },
  fd_filestat_get: (fd, p) => { const f = FS.get(fd); if (!f) return 8; return fillStat(fs.fstatSync(f.h), p); },
  path_filestat_get: (dfd, flags, pp, pl, p) => { try { if (process.env.RT_DBG) console.error("[pfg]", dfd, rstr(pp, pl)); if (process.env.RT_RING && rstr(pp,pl).endsWith(".swf")) dumpRing(); return fillStat(fs.statSync(rstr(pp, pl)), p); } catch (e) { return errno(e); } },
  path_open: (dfd, dflags, pp, pl, oflags, rb, ri, fdflags, outp) => {
    const path = rstr(pp, pl); if (process.env.RT_DBG) console.error("[open]", path); let fl = "r"; const wr = (rb & 0x40n) || (rb & 0x2n);
    try { let h; const st = fs.existsSync(path) ? fs.statSync(path) : null;
      if (st && st.isDirectory()) { const fd = nextFd++; FS.set(fd, { h: null, path, pos: 0, dir: true }); dv().setUint32(outp, fd, true); return 0; }
      if (oflags & 1) fl = (oflags & 4) || (st === null) ? (oflags & 8 ? 'w+' : 'a+') : 'r+'; else fl = wr ? 'r+' : 'r';
      if ((oflags & 1) && st && (oflags & 4)) return 20;
      h = fs.openSync(path, (oflags & 8) ? 'w+' : (oflags & 1) ? (st ? 'r+' : 'w+') : wr ? 'r+' : 'r');
      const fd = nextFd++; FS.set(fd, { h, path, pos: 0 }); dv().setUint32(outp, fd, true); return 0;
    } catch (e) { return errno(e); } },
  path_unlink_file: (d, pp, pl) => { try { fs.unlinkSync(rstr(pp, pl)); return 0; } catch (e) { return errno(e); } },
  path_create_directory: (d, pp, pl) => { try { fs.mkdirSync(rstr(pp, pl)); return 0; } catch (e) { return errno(e); } },
  environ_sizes_get: (c, s) => { dv().setUint32(c, 0, true); dv().setUint32(s, 0, true); return 0; }, environ_get: () => 0,
  args_sizes_get: (c, s) => { dv().setUint32(c, 0, true); dv().setUint32(s, 0, true); return 0; }, args_get: () => 0,
  clock_time_get: (id, prec, p) => { dv().setBigUint64(p, id === 0 ? BigInt(Date.now() + CLK_OFF) * 1000000n : process.hrtime.bigint(), true); return 0; },
  clock_res_get: (id, p) => { dv().setBigUint64(p, 1000n, true); return 0; },
  random_get: (p, n) => { require('crypto').randomFillSync(u8().subarray(p, p + n)); return 0; },
  proc_exit: (c) => process.exit(c),
  sched_yield: () => 0, poll_oneoff: () => 58,
}, { get: (t, k) => process.env.WASI_TRACE ? (...a) => { console.error('[wasi]', k, ...a.slice(0,5)); return (t[k] || (() => 52))(...a); } : (t[k] || (() => 52)) });
function fillStat(st, p) { const d = dv();
  d.setBigUint64(p, BigInt(st.dev), true); d.setBigUint64(p + 8, BigInt(st.ino), true);
  d.setUint8(p + 16, st.isDirectory() ? 3 : st.isSymbolicLink() ? 7 : 4); d.setBigUint64(p + 24, BigInt(st.nlink), true);
  d.setBigUint64(p + 32, BigInt(st.size), true); d.setBigUint64(p + 40, BigInt(Math.floor(st.atimeMs * 1e6)), true);
  d.setBigUint64(p + 48, BigInt(Math.floor(st.mtimeMs * 1e6)), true); d.setBigUint64(p + 56, BigInt(Math.floor(st.ctimeMs * 1e6)), true); return 0; }
const imports = { wasi_snapshot_preview1: wasi, env: {
  memory,
  host_exit: (c) => { if (process.env.RT_RING && ex.rt_ring) { const n=dv().getUint32(ex.rt_ring_n.value,true); const r=[]; for (let i=Math.max(0,n-60000); i<n; i++) {const v=dv().getUint32(ex.rt_ring.value+4*(i&65535),true).toString(16); if(v!=='8059a93'&&v!=='8059a8f') r.push(v);} require('fs').writeFileSync('/tmp/ring.txt', r.join('\n')); } console.error('exit', c); process.exit(c); },
  host_npn: () => 0,
  host_font: () => -1, host_fetch: () => -2, host_jit: () => 0, host_jit_prot: () => 0, host_vfs: () => -1,
  host_gl: (np, argp) => { const n = cstr(np); if (!globalThis.glc) globalThis.glc = {}; globalThis.glc[n] = (globalThis.glc[n] || 0) + 1; if (process.env.GL_TRACE) console.error('[gl]', n, Array.from({length: 6}, (_, i) => dv().getUint32(argp + 4 * i, true).toString(16)).join(' '));
    if (n[0] === '#') return 0; if (!globalThis.gles) { const sigs = JSON.parse(fs.readFileSync(path.join(__dirname, 'gles2_sigs.json'))); let id = 0x1000; const mock = new Proxy({}, { get: (t, k) => k === 'getError' ? () => 0 : k === 'getParameter' ? (e) => ({0x1f00: 'WebKit', 0x1f01: 'WebKit WebGL', 0x1f02: 'OpenGL ES 2.0 (WebGL 1.0)', 0x1f03: 'GL_OES_texture_float GL_OES_standard_derivatives GL_OES_element_index_uint GL_EXT_texture_filter_anisotropic', 0x8b8c: 'OpenGL ES GLSL ES 1.00'}[e] ?? (e === 0x84e8 || e === 0xd33 ? 8192 : e === 0x8869 || e === 0x8dfb ? 16 : e === 0x8dfd ? 221 : 0)) : k === 'getShaderParameter' || k === 'getProgramParameter' ? () => 1 : (...a) => (/^(create|getUniformLocation)/.test(k) ? { id: id++ } : 0) });
      globalThis.gles = require('../web/gles2.js')(mock, () => memory.buffer, sigs, (n) => EX.malloc(n)); }
    try { return globalThis.gles.call(n, argp); } catch (e) { console.error('[gl] ' + n + ' failed: ' + e.message); return 0; } },
  host_audio_write: (p, frames, rate, ch, bytes) => { const A = globalThis.audio = globalThis.audio || { rate, ch, bytes, chunks: [], frames: 0 }; A.chunks.push(Buffer.from(new Uint8Array(memory.buffer, p, frames * ch * bytes))); A.frames += frames; if (process.env.AUDIO_DBG) { const i16 = new Int16Array(memory.buffer.slice(p, p + frames * ch * bytes)); let m = 0; for (const v of i16) m = Math.max(m, Math.abs(v)); console.error(`[audio] write ${frames} fr max ${m} t=${Date.now() - globalThis.tStart}`); } },
  host_present: (p, w, h) => { if (process.env.PERF) { globalThis.frames = (globalThis.frames || 0) + 1; if (globalThis.frames === 1) globalThis.tFirst = Date.now(); globalThis.tLast = Date.now(); return; } const px = new Uint32Array(memory.buffer, p, 1024 * 768); const out = Buffer.alloc(w * h * 3); for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) { const v = px[y * 1024 + x]; const o = (y * w + x) * 3; out[o] = (v >> 16) & 255; out[o + 1] = (v >> 8) & 255; out[o + 2] = v & 255; }
    globalThis.frames = (globalThis.frames || 0) + 1; fs.writeFileSync('/tmp/frame.ppm', Buffer.concat([Buffer.from(`P6\n${w} ${h}\n255\n`), out])); console.error('[present] frame', globalThis.frames, w, h); },
  host_block: (WebAssembly.Suspending ? (f) => new WebAssembly.Suspending(f) : (f) => f)((key, ms) => new Promise((res) => { if (process.env.JDBG) console.error('[block] key', key.toString(16), 'ms', ms); let t, w = null; const fin = (v) => { if (w === null) return; w = null; clearTimeout(t); res(v); };
    const rec = { fin: (v) => fin(v) }; w = rec; if (key) { let l = globalThis.waiters.get(key); if (!l) globalThis.waiters.set(key, l = []); l.push(rec); rec.key = key; }
    if (ms >= 0) t = setTimeout(() => { if (key) { const l = globalThis.waiters.get(key); const i = l.indexOf(rec); if (i >= 0) l.splice(i, 1); } fin(110); }, ms); })),
  host_wake: (key, n) => { if (process.env.JDBG) console.error('[wake] key', key.toString(16), 'n', n, 'waiters', (globalThis.waiters.get(key) || []).length); const l = globalThis.waiters.get(key); if (!l) return; const k = n < 0 ? l.length : Math.min(n, l.length); for (const r of l.splice(0, k)) r.fin(0); },
  host_spawn: (idx) => { globalThis.promisingThread(idx).catch((e) => console.error('[thread ' + idx + '] failed: ' + e.message + '\n' + (e.stack || '').split('\n').slice(0, 6).join('\n'))); },
  host_try: () => { const sp = EX.__stack_pointer.value; try { EX.rt_thread_entry(); return 0; } catch (e) { if (e instanceof WebAssembly.RuntimeError) { EX.__stack_pointer.value = sp; return 1; } throw e; } },
  host_log: (p) => { const m = cstr(p); console.error('import call:', m); if (process.env.RT_RING && (m === 'gtk_main enter' || m.startsWith('fired map-event'))) dumpRing(); },
  host_trap: (w, a) => { console.error(`TRAP: ${cstr(w)} @0x${a.toString(16)}`); },
  fmod: (a, b) => a % b, fminf: Math.min, fmaxf: Math.max,
  ldexp: (x, e) => x * Math.pow(2, e),
  frexp: (x, p) => { if (x === 0 || !isFinite(x)) { dv().setInt32(p, 0, true); return x; }
    let e = Math.max(-1023, Math.floor(Math.log2(Math.abs(x))) + 1); let f = x * Math.pow(2, -e);
    while (Math.abs(f) < 0.5) { f *= 2; e--; } while (Math.abs(f) >= 1) { f /= 2; e++; }
    dv().setInt32(p, e, true); return f; },
}};
WebAssembly.instantiate(fs.readFileSync(wasmPath), imports).then(({ instance }) => {
  const ex = instance.exports; globalThis.EX = ex;
  globalThis.ringN = () => dv().getUint32(ex.rt_ring_n.value,true);
  globalThis.dumpFrom = (from, name) => { if (!ex.rt_ring) return; const n=globalThis.ringN(); const r=[]; for (let i=Math.max(from,n-65536); i<n; i++) r.push(dv().getUint32(ex.rt_ring.value+4*(i&65535),true).toString(16)); require('fs').writeFileSync(name, r.join('\n')); };
  globalThis.dumpRing = () => { if (!ex.rt_ring) return; const n=dv().getUint32(ex.rt_ring_n.value,true); const r=[]; for (let i=Math.max(0,n-20000); i<n; i++) { const v=dv().getUint32(ex.rt_ring.value+4*(i&65535),true).toString(16); if (v!=="8059a93"&&v!=="8059a8f") r.push(v); } require("fs").writeFileSync("/tmp/ringswf"+(globalThis.rn=(globalThis.rn||0)+1)+".txt", r.join("\n")); };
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
  // GOT fixups (R_386_GLOB_DAT): defined symbols -> own address; imported data/functions -> host-provided
  {
    const gotPath = path.join(path.dirname(wasmPath), 'got.json');
    if (fs.existsSync(gotPath)) {
      let bump = 0x0d000000; const alloc = (n) => { const a = bump; bump = (bump + n + 15) & ~15; return a; };
      const FAKE = ['memcpy', 'alphasort', 'pthread_cancel', 'gdk_threads_lock', 'gdk_threads_unlock', 'g_cclosure_marshal_VOID__VOID', '__gmon_start__'];
      const fake = (n) => { const k = FAKE.indexOf(n); return k < 0 ? 0 : 0xf0000000 + 4 * k; };
      const cell = (v) => { const a = alloc(4); dv().setUint32(a, v >>> 0, true); return a; };
      const skip = Buffer.alloc(256, 1); for (let i = 0xc0; i < 0xe0; i++) skip[i] = 2; for (let i = 0xe0; i < 0xf0; i++) skip[i] = 3; for (let i = 0xf0; i < 0xf8; i++) skip[i] = 4; for (let i = 0xf8; i < 0xfc; i++) skip[i] = 5; skip[0xfc] = skip[0xfd] = 6;
      const asc = Buffer.alloc(512); for (let c = 0; c < 128; c++) { const al = /[A-Za-z]/.test(String.fromCharCode(c)), dg = c >= 48 && c <= 57, lo = c >= 97 && c <= 122, up = c >= 65 && c <= 90, sp_ = c === 32 || (c >= 9 && c <= 13), pr = c >= 32 && c < 127, gr = c > 32 && c < 127, pu = gr && !al && !dg, xd = dg || /[a-fA-F]/.test(String.fromCharCode(c)), ct = c < 32 || c === 127;
        asc.writeUInt16LE((al || dg ? 1 : 0) | (al ? 2 : 0) | (ct ? 4 : 0) | (dg ? 8 : 0) | (gr ? 0x10 : 0) | (lo ? 0x20 : 0) | (pr ? 0x40 : 0) | (pu ? 0x80 : 0) | (sp_ ? 0x100 : 0) | (up ? 0x200 : 0) | (xd ? 0x400 : 0), c * 2); }
      const bytes = (b) => { const a = alloc(b.length); u8().set(b, a); return a; };
      const primeList = () => { const isP = (n) => { if (n < 2) return false; for (let i = 2; i * i <= n; i++) if (n % i === 0) return false; return true; }; const build = (r) => { const a = [2]; while (a.length < 256 && a[a.length - 1] < 4294967291) { let n = Math.max(a[a.length - 1] + 1, Math.ceil(a[a.length - 1] * r)); while (!isP(n)) n++; a.push(n); } return a; }; let lo = 1.0, hi = 1.5; for (let i = 0; i < 30; i++) { const m = (lo + hi) / 2; if (build(m).length >= 256) lo = m; else hi = m; } const a = build(hi); while (a.length < 256) a.push(4294967291); a[255] = 4294967291; return new Uint8Array(new Uint32Array(a).buffer); };  // libstdc++ std::tr1::__detail::__prime_list (256 increasing primes; exact values do not matter, only that bucket counts are non-zero primes)
      for (const g of JSON.parse(fs.readFileSync(gotPath))) {
        let v;
        if (g.addr !== undefined) v = g.addr;
        else if (/^(__gmon_start__|_ITM_|_Jv_)/.test(g.name)) v = 0;
        else if (g.kind === 'func') v = fake(g.name);
        else switch (g.name) {
          case 'stdout': v = cell(ex.rt_stdout_ptr()); break;
          case 'stderr': v = cell(ex.rt_stderr_ptr()); break;
          case 'stdin': v = cell(ex.rt_stdin_ptr()); break;
          case 'gtk_major_version': v = cell(2); break;
          case 'gtk_minor_version': v = cell(20); break;
          case 'gdk_display': v = cell(0x300000); break;
          case '_ZNSt3tr18__detail12__prime_listE': v = bytes(primeList()); break;
          case 'g_utf8_skip': v = bytes(skip); break;
          case 'g_ascii_table': v = bytes(asc); break;
          case 'gdk_threads_lock': case 'gdk_threads_unlock': v = cell(fake(g.name)); break;
          default: v = alloc(Math.max(16, g.size || 16));
        }
        dv().setUint32(g.off, v >>> 0, true);
      }
    }
  }
  w32('esp', sp); w32('gs_base', TLS); w32('fs_base', TLS);
  dv().setUint32(TLS, TLS, true);         // %gs:0 self pointer
  const sidecar = elfPath.replace(/\.[^.]*$/, '') + '.json';
  if (fs.existsSync(sidecar)) { pluginMode(ex, JSON.parse(fs.readFileSync(sidecar)), sp, args); return; }
  const fn = ex['f_' + entry.toString(16).padStart(8, '0')];
  console.error('running entry', entry.toString(16));
  try { fn(); } catch (e) { console.error('wasm exception:', e.message); console.error((e.stack||'').split('\n').slice(0,8).join('\n')); const g=(n)=>ex[n]&&dv().getUint32(ex[n].value,true); console.error('eip-ish regs eax=%s esp=%s ebp=%s esi=%s edi=%s', g('eax')?.toString(16), g('esp')?.toString(16), g('ebp')?.toString(16), g('esi')?.toString(16), g('edi')?.toString(16)); const hx=(a,n)=>{try{return Array.from({length:n},(_, i)=>dv().getUint32(a+4*i,true).toString(16).padStart(8,'0')).join(' ')}catch(e){return '?'}}; const eb=g('ebp'); const ec=dv().getUint32(eb+8,true); console.error('ecx=%s obj: %s', ec?.toString(16), hx(ec,8)); console.error('master [ecx+c]: %s', hx(dv().getUint32(ec+12,true),8)); if (ex.rt_ring) { const n=dv().getUint32(ex.rt_ring_n.value,true); const r=[]; for (let i=Math.max(0,n-65000); i<n; i++) { const v=dv().getUint32(ex.rt_ring.value+4*(i&65535),true).toString(16); if(v!=='8059a93'&&v!=='8059a8f') r.push(v);} require('fs').writeFileSync('/tmp/ring.txt', r.join('\n')); } process.exitCode = 1; }
});

// ---- NPAPI plugin driver (FP25+ i386 npapi .so, rebased) ----
function pluginMode(ex, J, sp0, args) {
  const g = (n) => dv().getUint32(ex[n].value, true), w = (n, v) => dv().setUint32(ex[n].value, v >>> 0, true);
  w('gs_base', 0x0e000000); w('fs_base', 0x0e000000); dv().setUint32(0x0e000000, 0x0e000000, true);
  w('esp', sp0 - 0x1000);
  if (ex.rt_libc_init) ex.rt_libc_init();
  if (J.exports.PPP_InitializeModule && ex.rt_set_jspi) return ppMode(ex, J, args);
  let heap = 0x0c000000; const alloc = (n) => { const a = heap; heap = (heap + n + 15) & ~15; return a; };
  const str = (t) => { const a = alloc(t.length + 1); u8().set(Buffer.from(t + '\0'), a); return a; };
  const callx = (addr, ...a) => {
    let e = g('esp'); for (let i = a.length - 1; i >= 0; i--) { e -= 4; dv().setUint32(e, a[i] >>> 0, true); }
    e -= 4; dv().setUint32(e, 0, true); w('esp', e);
    ex.call_ind(addr); w('esp', g('esp') + 4 * a.length); return g('eax');
  };
  const step = (name, f) => { try { const r = f(); console.error(`[np] ${name} -> ${r}`); return r; } catch (e) { console.error(`[np] ${name} FAILED: ${e.message}`); try { const g=(n)=>ex[n]&&dv().getUint32(ex[n].value,true).toString(16); console.error('regs eax=%s ecx=%s edx=%s ebx=%s esp=%s ebp=%s esi=%s edi=%s', g('eax'),g('ecx'),g('edx'),g('ebx'),g('esp'),g('ebp'),g('esi'),g('edi')); } catch(_){} console.error((e.stack || '').split('\n').slice(0, 6).join('\n')); process.exitCode = 1; throw e; } };
  const ex_ = J.exports;
  try {
    console.error('[esp before init]', g('esp').toString(16)); step('init', () => callx(J.init)); console.error('[esp after init]', g('esp').toString(16));
    for (const f of J.init_array) if (f && f !== 0xffffffff) step('init_array ' + f.toString(16), () => callx(f));
    if (ex_.PPP_InitializeModule) { if (process.env.PPB_TRACE && ex.rt_ppb_trace) ex.rt_ppb_trace(1); // PPAPI plugin (libpepflashplayer.so): PPP_InitializeModule + PPP_GetInterface
      step('PPP_InitializeModule', () => callx(ex_.PPP_InitializeModule, 0x1234, ex.rt_ppb_get_fn()));
      for (const n of ['PPP_Instance;1.1', 'PPP_Messaging;1.0', 'PPP_InputEvent;0.1', 'PPP_Instance_Private;0.1', 'PPP_Graphics3D;1.0']) step('PPP_GetInterface ' + n, () => callx(ex_.PPP_GetInterface, str(n)).toString(16));
      { const ppp = callx(ex_.PPP_GetInterface, str('PPP_Instance;1.1')), swf0 = args[0] || '';
        const an = alloc(16), av = alloc(16); [['src', process.env.NODOC ? 'http://localhost/' + require('path').basename(swf0) : swf0], ['width', '320'], ['height', '240'], ['wmode', process.env.WMODE || 'direct']].forEach(([k, v], i) => { dv().setUint32(an + 4 * i, str(k), true); dv().setUint32(av + 4 * i, str(v), true); });
        step('PPP_Instance.DidCreate', () => callx(dv().getUint32(ppp, true), 1, 4, an, av));
        step('PPP_Instance.DidChangeView', () => callx(dv().getUint32(ppp + 8, true), 1, ex.rt_ppb_view()));
        step('PPP_Instance.DidChangeFocus', () => callx(dv().getUint32(ppp + 12, true), 1, 1));
        if (swf0 && !process.env.NODOC) { const ld = ex.rt_ppb_doc_loader(str(swf0)); const rn0 = ex.rt_ring && globalThis.ringN ? globalThis.ringN() : 0; step('PPP_Instance.HandleDocumentLoad', () => callx(dv().getUint32(ppp + 16, true), 1, ld)); if (ex.rt_ring && globalThis.dumpFrom) globalThis.dumpFrom(rn0, '/tmp/ring_hdl.txt'); }
        const t0 = Date.now(), secs = +(process.env.RUN_SECS || 5); let ran = 0;
        while (Date.now() - t0 < secs * 1000) { try { ran += ex.rt_ppb_pump(); if (ex.rt_pump) ex.rt_pump(); } catch (e) { console.error('[pp] pump FAILED: ' + e.message); console.error((e.stack || '').split('\n').slice(0, 6).join('\n')); process.exitCode = 1; break; }
          if (!ex.rt_ppb_pending()) Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 10); }
        if (memT) { clearInterval(memT); memlog(); }
  console.error('[pp] callbacks run', ran, 'gl calls', JSON.stringify(globalThis.glc || {})); }
      return;
    }
    step('NP_GetMIMEDescription', () => cstr(callx(ex_.NP_GetMIMEDescription)));
    const ns = alloc(512), pf = alloc(512);
    if (process.env.WMODE === 'window') ex.rt_np_set_wl(0);
    ex.rt_np_fill_netscape(ns); dv().setUint16(pf, 4 + 14 * 4, true);
    step('NP_Initialize', () => callx(ex_.NP_Initialize, ns, pf));
    const pfn = (k) => dv().getUint32(pf + 4 + 4 * k, true);
    const [NEWP, DESTROY, SETWIN, NEWSTREAM, DESTROYSTREAM, ASFILE, WRITEREADY, WRITE, PRINT, EVENT, URLNOTIFY, JAVA, GETVALUE, SETVALUE] = [...Array(14).keys()];
    console.error('[np] plugin funcs: newp=%s setwin=%s newstream=%s write=%s event=%s', pfn(NEWP).toString(16), pfn(SETWIN).toString(16), pfn(NEWSTREAM).toString(16), pfn(WRITE).toString(16), pfn(EVENT).toString(16));
    const npp = alloc(16);
    const swf = args[0] || '';
    const argn = alloc(16), argv = alloc(16);
    dv().setUint32(argn, str('src'), true); dv().setUint32(argv, str(swf), true);
    dv().setUint32(argn + 4, str('width'), true); dv().setUint32(argv + 4, str('320'), true);
    dv().setUint32(argn + 8, str('height'), true); dv().setUint32(argv + 8, str('240'), true);
    dv().setUint32(argn + 12, str('wmode'), true); dv().setUint32(argv + 12, str(process.env.WMODE || 'transparent'), true);
    step('NPP_New', () => callx(pfn(NEWP), str('application/x-shockwave-flash'), npp, 1, 4, argn, argv, 0));
    const win = alloc(64), cb = alloc(32), disp = 0x300000;
    dv().setUint32(cb + 4, disp, true); dv().setUint32(cb + 8, 0x310000, true); dv().setUint32(cb + 12, 0x320000, true); dv().setUint32(cb + 16, 24, true);
    dv().setInt32(win + 4, 0, true); dv().setUint32(win + 12, 320, true); dv().setUint32(win + 16, 240, true);
    dv().setUint16(win + 24, 240, true); dv().setUint16(win + 26, 320, true); dv().setUint32(win + 28, cb, true); dv().setUint32(win, 0x400001, true); dv().setUint32(win + 32, 2, true);
    const rn0 = ex.rt_ring ? globalThis.ringN() : 0;
    globalThis.covMark = (n) => { if (ex.rt_cov_count) { (globalThis.covM = globalThis.covM || []).push([n, ex.rt_cov_count()]); } };
    globalThis.covMark('before SetWindow');
    step('NPP_SetWindow', () => callx(pfn(SETWIN), npp, win));
    if (ex.rt_ring) globalThis.dumpFrom(rn0, '/tmp/ring_setwin.txt');
    if (process.env.GOTQ) for (const a of process.env.GOTQ.split(',')) { const v = dv().getUint32(parseInt(a,16), true); const nm = Object.entries(J.imports||{}).find(([k,x])=>x===v); console.error('[got] %s = %s %s', a, v.toString(16), nm?nm[0]:''); }
    // serve URL requests the plugin makes (NPN_GetURL / GetURLNotify) as NPAPI streams
    const PAGE = 'file://' + require('path').dirname(swf || '/x') + '/page.html';
    const serve = (url, notify) => {
      let data, mime = 'application/x-shockwave-flash';
      if (url.startsWith('javascript:')) { data = Buffer.from(PAGE + '__flashplugin_unique__'); mime = 'text/plain'; }
      else { const f = /^[a-z]+:/i.test(url) ? url.replace(/^file:\/\//, '') : require('path').resolve(require('path').dirname(swf || '/x'), url); data = fs.existsSync(f) ? fs.readFileSync(f) : null; }
      const strm = alloc(64); dv().setUint32(strm + 4, str(url), true); dv().setUint32(strm + 8, str(url), true); dv().setUint32(strm + 12, data ? data.length : 0, true); dv().setUint32(strm + 20, notify, true);
      if (!data) { console.error('[np] request failed: ' + url); step('NPP_URLNotify', () => callx(pfn(URLNOTIFY), npp, str(url), 1, notify)); return; }
      const stype = alloc(4); dv().setUint32(stype, 1, true);
      const rns = globalThis.ringN && ex.rt_ring ? globalThis.ringN() : 0;
      step('NPP_NewStream '+url.slice(0,40), () => callx(pfn(NEWSTREAM), npp, str(mime), strm, 0, stype));
      if (ex.rt_ring && !globalThis.nDumped) { globalThis.nDumped = 1; globalThis.dumpFrom(rns, '/tmp/ring_newstream.txt'); }
      const rnw = globalThis.ringN && ex.rt_ring ? globalThis.ringN() : 0;
      let off = 0; const buf = alloc(data.length + 16); u8().set(data, buf);
      while (off < data.length) { const n = Math.min(16384, data.length - off); const r = step('NPP_Write '+n, () => callx(pfn(WRITE), npp, strm, off, n, buf + off)); if (r === 0 || (r | 0) < 0) break; off += Math.min(n, r); }
      if (ex.rt_ring && !globalThis.wDumped && mime[0]=='a') { globalThis.wDumped = 1; globalThis.dumpFrom(rnw, '/tmp/ring_write.txt'); }
      step('NPP_DestroyStream', () => callx(pfn(DESTROYSTREAM), npp, strm, 0));
      step('NPP_URLNotify', () => callx(pfn(URLNOTIFY), npp, str(url), 0, notify));
    };
    const serveAll = () => { let guard = 0; while (ex.rt_np_nreq() && guard++ < 16) { const n = ex.rt_np_nreq(); const reqs = []; for (let i = 0; i < n; i++) reqs.push([cstr(ex.rt_np_req_url(i)), ex.rt_np_req_notify(i)]); ex.rt_np_req_clear(); for (const [u, nf] of reqs) serve(u, nf); } };
    globalThis.covMark && globalThis.covMark('after SetWindow');
    serveAll();
    if (swf) serve('file://' + swf, 0);   // the browser opens the src stream by itself
    serveAll();
    globalThis.covMark && globalThis.covMark('after streams');
    if (process.env.WMODE === 'window') ex.rt_gtk_activate(320, 240);
    if (process.env.RESET) step('NPP_SetWindow#2', () => callx(pfn(SETWIN), npp, win));
    { const c = dv().getUint32(0x8e8f520, true); console.error('[np] core=%s state=%s', c.toString(16), c ? dv().getUint32(c + 0x5818, true) : -1); }
    if (process.env.FORCE_STATE) { const c = dv().getUint32(0x8e8f520, true); dv().setUint32(c + 0x5818, +process.env.FORCE_STATE, true); }
    if (process.env.DUMPAT) { const [a,n]=process.env.DUMPAT.split(':').map(x=>parseInt(x,16)); const r=[]; for(let i=0;i<n;i+=4) r.push(dv().getUint32(a+i,true).toString(16)); console.error('[dump] %s: %s', a.toString(16), r.join(' ')); const p=dv().getUint32(a+0x20,true); if (p) { console.error('[dump] [+20]=%s -> %s', p.toString(16), Array.from({length:8},(_,i)=>dv().getUint32(p+4*i,true).toString(16)).join(' ')); } console.error('[dump] [+26c]=%s [+11d]=%s', dv().getUint32(a+0x26c,true).toString(16), dv().getUint8(a+0x11d)); }
    // event loop: pump timers/sources, send expose events to the windowless plugin
    const ev = alloc(96);
    if (process.env.EVTS) for (const t of process.env.EVTS.split(',').map(Number)) { dv().setUint32(ev, t, true); dv().setUint32(ev + 12, disp, true); dv().setUint32(ev + 16, 0x400001, true); globalThis.covMark && globalThis.covMark('event ' + t); try { callx(pfn(EVENT), npp, ev); } catch (e) { console.error('evt fail', t, e.message); } } let fired = 0; const t0 = Date.now(); globalThis.tStart = globalThis.tStart || t0; let lastExp = 0;
    const secs = +(process.env.RUN_SECS || 5);
    while (Date.now() - t0 < secs * 1000) {
      serveAll();
      if (process.env.EVS) { const evs = globalThis.evs = globalThis.evs || process.env.EVS.split(',').map((x) => x.split(':').map(Number)); // "ms:type:detail:state"
        while (evs.length && Date.now() - t0 >= evs[0][0]) { const [, t, dt, stt] = evs.shift(); const e2 = ev + 0; const D = dv(); for (let o = 0; o < 96; o += 4) D.setUint32(e2 + o, 0, true);
          D.setUint32(e2, t, true); D.setUint32(e2 + 12, disp, true); D.setUint32(e2 + 16, 0x400001, true); D.setUint32(e2 + 28, Date.now() & 0xffffff, true);
          for (const o of [32, 36, 40, 44]) D.setInt32(e2 + o, 5, true); D.setUint32(e2 + 48, stt, true); D.setUint32(e2 + 52, dt, true); D.setUint32(e2 + 56, 1, true);
          try { console.error('[ev] type', t, 'detail', dt, '->', callx(pfn(EVENT), npp, e2)); } catch (e) { console.error('[ev] FAILED', e.message); } } }
      try { fired += ex.rt_pump(); } catch (e) { console.error('[np] pump FAILED: ' + e.message); try { const g=(n)=>ex[n]&&dv().getUint32(ex[n].value,true).toString(16); console.error('regs eax=%s esp=%s esi=%s edi=%s', g('eax'),g('esp'),g('esi'),g('edi')); } catch(_){} console.error((e.stack||'').split('\n').slice(0,6).join('\n')); break; }
      const inval = ex.rt_np_inval ? ex.rt_np_inval() : 0;
      if (inval || Date.now() - lastExp > (ex.rt_np_inval ? 1000 : 100)) { lastExp = Date.now();
        dv().setUint32(ev, 13, true); dv().setUint32(ev + 12, disp, true); dv().setUint32(ev + 16, 0x400001, true);
        dv().setInt32(ev + 20, 0, true); dv().setInt32(ev + 24, 0, true); dv().setInt32(ev + 28, 320, true); dv().setInt32(ev + 32, 240, true);
        const rne = ex.rt_ring ? globalThis.ringN() : 0;
        try { callx(pfn(EVENT), npp, ev); if (ex.rt_ring && !globalThis.evDumped) { globalThis.evDumped = 1; globalThis.dumpFrom(rne, '/tmp/ring_event.txt'); } } catch (e) { console.error('[np] HandleEvent FAILED: ' + e.message); console.error((e.stack||'').split('\n').slice(0,6).join('\n')); break; } }
      if (process.env.WMODE === 'window' && Date.now() - lastExp < 5 && ex.rt_gtk_expose) ex.rt_gtk_expose(320, 240);
      if (ex.rt_present) ex.rt_present();
      if (ex.rt_wake_ms && !process.env.SPIN) { const w = ex.rt_wake_ms(); if (w > 1) Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, Math.min(w, 20)); }
    }
    if (ex.rt_cov_count) { globalThis.covMark('end'); const n = ex.rt_cov_count(); const L = []; const M = globalThis.covM || []; let mi = 0; for (let i = 0; i < n; i++) { while (mi < M.length && M[mi][1] <= i) L.push('## ' + M[mi++][0]); L.push(ex.rt_cov_at(i).toString(16)); } while (mi < M.length) L.push('## ' + M[mi++][0]); fs.writeFileSync('/tmp/cov.txt', L.join('\n')); console.error('[cov] %d functions', n); }
    if (process.env.PERF) { const f = globalThis.frames || 0; console.error(`[perf] frames=${f} first_frame_ms=${globalThis.tFirst ? globalThis.tFirst - globalThis.tStart : -1} fps=${f > 1 ? ((f - 1) * 1000 / (globalThis.tLast - globalThis.tFirst)).toFixed(1) : 0}`); }
    globalThis.dumpAudio();
    console.error('[np] timers fired', fired);
    if (process.env.TRACE_RING && ex.rt_ring) { const n = dv().getUint32(ex.rt_ring_n.value, true); const r = []; for (let i = Math.max(0, n - 65536); i < n; i++) r.push(dv().getUint32(ex.rt_ring.value + 4 * (i & 65535), true).toString(16)); require('fs').writeFileSync('/tmp/ring.txt', r.join('\n')); console.error('[np] ring entries', n); }
    console.error('[np] done');
  } catch (e) { process.exitCode = 1; }
}

// ---- PPAPI driver with JSPI coroutine threads (see runtime/libc_shim.c) ----
async function ppMode(ex, J, args) {
  ex.rt_set_jspi(1);
  const rhc = WebAssembly.promising(ex.rt_host_call); globalThis.promisingThread = WebAssembly.promising(ex.rt_thread_main);
  let heap = 0x0c000000; const alloc = (n) => { const a = heap; heap = (heap + n + 15) & ~15; return a; };
  const str = (t) => { const a = alloc(t.length + 1); u8().set(Buffer.from(t + '\0'), a); return a; };
  const callx = async (addr, ...a) => (await rhc(0, addr, a.length, a[0] >>> 0, a[1] >>> 0, a[2] >>> 0, a[3] >>> 0)) >>> 0;
  const step = async (name, f) => { try { const r = await f(); console.error(`[pp] ${name} -> ${r}`); return r; } catch (e) { console.error(`[pp] ${name} FAILED: ${e.message}`); console.error((e.stack || '').split('\n').slice(0, 6).join('\n')); process.exitCode = 1; } };
  const ex_ = J.exports, sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  await step('init', () => callx(J.init));
  for (const f of J.init_array) if (f && f !== 0xffffffff) await step('init_array ' + f.toString(16), () => callx(f));
  if (process.env.PPB_TRACE && ex.rt_ppb_trace) ex.rt_ppb_trace(1);
  await step('PPP_InitializeModule', () => callx(ex_.PPP_InitializeModule, 0x1234, ex.rt_ppb_get_fn()));
  for (const n of ['PPP_Instance;1.1', 'PPP_Messaging;1.0', 'PPP_InputEvent;0.1']) await step('PPP_GetInterface ' + n, async () => (await callx(ex_.PPP_GetInterface, str(n))).toString(16));
  const ppp = await callx(ex_.PPP_GetInterface, str('PPP_Instance;1.1')), swf0 = args[0] || '';
  const an = alloc(16), av = alloc(16); [['src', process.env.NODOC ? 'http://localhost/' + require('path').basename(swf0) : swf0], ['width', '320'], ['height', '240'], ['wmode', process.env.WMODE || 'direct']].forEach(([k, v], i) => { dv().setUint32(an + 4 * i, str(k), true); dv().setUint32(av + 4 * i, str(v), true); });
  const fnp = (o) => dv().getUint32(ppp + o, true); console.error('[pp] PPP_Instance fns', [0,4,8,12,16].map((o) => fnp(o).toString(16)).join(' '));
  const ld = swf0 ? ex.rt_ppb_doc_loader(str(swf0)) : 0;
  if (process.env.PPURL || process.env.PPPAGE) ex.rt_ppb_set_url(str(process.env.PPURL || ''), str(process.env.PPPAGE || ''));
  await step('PPP_Instance.DidCreate', () => callx(fnp(0), 1, 4, an, av));
  await step('PPP_Instance.DidChangeView', () => callx(fnp(8), 1, ex.rt_ppb_view()));
  await step('PPP_Instance.DidChangeFocus', () => callx(fnp(12), 1, 1));
  if (swf0) { if (!process.env.NODOC) await step('PPP_Instance.HandleDocumentLoad', () => callx(fnp(16), 1, ld)); }
  const t0 = Date.now(), secs = +(process.env.RUN_SECS || 5); let ran = 0, busy = false;
  // MEMLOG=ms (Session 56): every ms print process RSS, the wasm memory size and the anonymous-mmap counters of runtime/libc_shim.c (rt_mm_stat: live, peak, freed, regions, failed hinted reservations, mmap calls, munmap calls), in MB
  const memlog = () => { const mu = process.memoryUsage(), M = (v) => +(v / 1048576).toFixed(1), st = ex.rt_mm_stat ? [0, 1, 2, 3, 4, 5, 6].map((k) => ex.rt_mm_stat(k) >>> 0) : []; let sm = ''; try { sm = fs.readFileSync('/proc/self/status', 'utf8').match(/VmHWM:\s+(\d+)/)[1]; } catch (e) {}
    console.error('[mem] t=' + ((Date.now() - tStart) / 1000).toFixed(1) + ' rss=' + M(mu.rss) + ' hwm=' + (+sm / 1024).toFixed(1) + ' wasmmem=' + M(memory.buffer.byteLength) + ' heapUsed=' + M(mu.heapUsed) + ' ext=' + M(mu.external) + (st.length ? ' mmLive=' + M(st[0]) + ' mmPeak=' + M(st[1]) + ' mmFreed=' + M(st[2]) + ' regions=' + st[3] + ' hintFail=' + st[4] + ' mmaps=' + st[5] + ' munmaps=' + st[6] : '')); };
  const memT = process.env.MEMLOG ? setInterval(memlog, +process.env.MEMLOG) : null; if (memT) memlog();
  while (Date.now() - t0 < secs * 1000) { if (!busy) { busy = true; rhc(1, 0, 0, 0, 0, 0, 0).then((n) => { ran += n; busy = false; }, (e) => { console.error('[pp] pump FAILED: ' + e.message); busy = false; process.exitCode = 1; }); } await sleep(5); }
  if (process.env.DUMPAT) for (const a of process.env.DUMPAT.split(',')) { const ad = parseInt(a, 16); const w = Array.from({length: 12}, (_, i) => dv().getUint32(ad + 4 * i, true).toString(16).padStart(8, '0')).join(' '); console.error('[dump]', a, w); }
  if (process.env.TRACE_RING && ex.rt_ring) { const n = dv().getUint32(ex.rt_ring_n.value, true); const r = []; for (let i = Math.max(0, n - 65536); i < n; i++) r.push(dv().getUint32(ex.rt_ring.value + 4 * (i & 65535), true).toString(16)); fs.writeFileSync('/tmp/ring.txt', r.join('\n')); console.error('[pp] ring entries', n); }
  console.error('[pp] callbacks run', ran, 'gl calls', JSON.stringify(globalThis.glc || {}));
  globalThis.dumpAudio();
  process.exit(process.exitCode || 0);
}
