// Browser host for the recompiled Flash Player 32 (wasm). Mirrors host/run.js pluginMode: loads flash.wasm + the rebased ELF image,
// drives the NPAPI sequence, draws frames onto a <canvas> and forwards mouse/keyboard as GDK/X events.
'use strict';
// Base URL of this script (page) or of the worker script: the bundled Liberation fonts live in <base>vendor/fonts/ (Session 48).
const FW_BASE = (typeof document !== 'undefined' && document.currentScript && document.currentScript.src) ? new URL('.', document.currentScript.src).href : (typeof self !== 'undefined' && self.location ? new URL('.', self.location.href).href : '');
class FlashPlayer {
  constructor(canvas, opts = {}) {
    this.canvas = canvas; this.elfName = opts.elfName || 'fp32.elf'; this.jsonName = opts.jsonName || 'fp32.json';
    this.base = opts.base || 'assets/'; this.gz = opts.gz; this.W = opts.width || 320; this.H = opts.height || 240;
    this.wmode = opts.wmode || 'opaque'; this.frames = 0; this.log = opts.log || (() => {});
    this.memory = new WebAssembly.Memory({ initial: 4096, maximum: 32768 });
    this.timer = null; this.running = false;
  }
  get ctx() { return this._ctx || (this._ctx = this.canvas.getContext('2d')); }
  u8() { return new Uint8Array(this.memory.buffer); }
  dv() { let b = this._dvb; if (b === undefined || b.byteLength === 0 || this._dvsh) { b = this.memory.buffer; if (b !== this._dvb) { this._dvb = b; this._dv = new DataView(b); this._dvsh = typeof SharedArrayBuffer !== 'undefined' && b instanceof SharedArrayBuffer; } } return this._dv; }   // perf: one DataView per buffer; a detached (grown) ArrayBuffer has byteLength 0 so the slow memory.buffer getter is only read then (SAB: always)
  // Bundled metric-compatible fonts (Liberation Sans/Serif/Mono = Arial/Times New Roman/Courier New metrics, SIL OFL) registered as the
  // families FWSans/FWSerif/FWMono, so device-font layout is identical on every OS (ppb_shim.c font_css maps Arial/_sans/... to them).
  async loadFonts() {
    const set = typeof document !== 'undefined' ? document.fonts : (typeof self !== 'undefined' ? self.fonts : null);
    if (!set || typeof FontFace === 'undefined') return;
    const base = this.fontBase || FW_BASE + 'vendor/fonts/', jobs = [];
    for (const [fam, file] of [['FWSans', 'LiberationSans'], ['FWSerif', 'LiberationSerif'], ['FWMono', 'LiberationMono']])
      for (const [suf, w, st] of [['Regular', '400', 'normal'], ['Bold', '700', 'normal'], ['Italic', '400', 'italic'], ['BoldItalic', '700', 'italic']])
        jobs.push((async () => { try { const f = new FontFace(fam, `url(${base}${file}-${suf}.woff2)`, { weight: w, style: st }); await f.load(); set.add(f); } catch (e) { this.log('[font] ' + file + '-' + suf + ' failed: ' + e.message + '\n'); } })());
    await Promise.all(jobs);
  }
  hostFont(op, css, txt, a, b) {   // device fonts for PPB_BrowserFont_Trusted: canvas 2D measure/draw. op 0 width, 1 metrics(out int32[5] at a), 2 draw white text as RGBA into a (w=b&65535,h=b>>16)
    if (typeof OffscreenCanvas === 'undefined') return -1;
    let ls = 0, ws = 0; if (css.charCodeAt(0) === 1) { const e = css.indexOf('\u0001', 1), q = css.slice(1, e).split(','); ls = +q[0]; ws = +q[1]; css = css.slice(e + 1); }   // "\x01letter,word\x01" prefix: PP_BrowserFont description letter_spacing/word_spacing (px)
    const c = this._fc || (this._fc = new OffscreenCanvas(8, 8).getContext('2d')); c.font = css;
    const wid = (cc, t) => { if (!ls && !ws) return cc.measureText(t).width; let x = 0; for (const ch of t) x += cc.measureText(ch).width + ls + (ch === ' ' ? ws : 0); return x; };
    const asc = () => { const m = c.measureText('Hxg|'); return [Math.round(m.fontBoundingBoxAscent || m.actualBoundingBoxAscent), Math.round(m.fontBoundingBoxDescent || m.actualBoundingBoxDescent)]; };
    if (op === 0) return Math.round(wid(c, txt));
    if (op === 1) { const [as, de] = asc(), d = new Int32Array(this.memory.buffer, a, 5); d[0] = as + de; d[1] = as; d[2] = de; d[3] = as + de; d[4] = Math.round(c.measureText('x').actualBoundingBoxAscent); return 0; }
    const w = b & 65535, h = b >>> 16; let g = this._dc;   // one CPU-backed canvas reused for every draw (Session 56): a new GPU canvas per call made getImageData a GPU readback, ~10 % of a text-heavy frame
    if (!g) g = this._dc = new OffscreenCanvas(w, h).getContext('2d', { willReadFrequently: true }); if (g.canvas.width !== w || g.canvas.height !== h) { g.canvas.width = w; g.canvas.height = h; } else g.clearRect(0, 0, w, h); g.font = css; g.fillStyle = '#fff'; g.textBaseline = 'alphabetic'; if (!ls && !ws) g.fillText(txt, 0, asc()[0]); else { let x = 0; const y = asc()[0]; for (const ch of txt) { g.fillText(ch, x, y); x += g.measureText(ch).width + ls + (ch === ' ' ? ws : 0); } }
    this.u8().set(new Uint8Array(g.getImageData(0, 0, w, h).data.buffer), a); return 0;
  }
  cstr(p) { const m = this.u8(); let e = p; while (m[e]) e++; return new TextDecoder().decode(m.subarray(p, e)); }
  mark(n) { (this.marks = this.marks || {})[n] = Math.round(performance.now()); }
  async load() {
    this.mark('load_start'); this.fontsReady = this.loadFonts();   // overlaps the wasm download; awaited in startPP
    const get = async (n) => (await fetch(this.base + n)).arrayBuffer();
    // flash.wasm.gz is inflated with DecompressionStream; otherwise flash.wasm (a server may add Content-Encoding: br/gzip itself)
    const getWasm = async () => {
      if (this.wasmModule) { this.wasmSource = 'given'; return this.wasmModule; }   // pp_worker.js (threads variant): the page compiled it once and shares it with every worker
      if (!/[?&]nostream/.test(location.search) && typeof WebAssembly.compileStreaming === 'function' && !this.gz) { // streaming compile overlaps download/decode/compile
        const r = await fetch(this.base + 'flash.wasm'); if (r.ok) { this.wasmSource = 'stream'; this.mark('fetch_resp'); const m = await WebAssembly.compileStreaming(r); this.mark('compile_done'); this.module = m; return m; } }
      if (typeof DecompressionStream !== 'undefined' && this.gz !== false) {
        const r = await fetch(this.base + 'flash.wasm.gz').catch(() => null);
        if (r && r.ok && r.body) { this.wasmSource = 'gz'; return new Response(r.body.pipeThrough(new DecompressionStream('gzip'))).arrayBuffer(); }
      }
      this.wasmSource = 'plain'; return get('flash.wasm');
    };
    const [wasm, elf, side, got] = await Promise.all([getWasm(), this.noInit ? null : get(this.elfName), get(this.jsonName), get('got.json')]);   // noInit (threads pool workers): the image is already in the shared memory, so the 16 MB ELF is not fetched (Session 56) this.mark('fetch_all_done');
    this.J = JSON.parse(new TextDecoder().decode(side)); this.got = JSON.parse(new TextDecoder().decode(got));
    this.elf = elf ? new Uint8Array(elf) : null;
    const self = this, memory = this.memory;
    this.nextFd = 10; this.fds = new Map(); this.vfs = { '/etc/adobe/mms.cfg': new TextEncoder().encode('AS3JIT=0\nAS3OSR=0\nAS3Inline=0\n') };
    const wasi = new Proxy({
      fd_write: (fd, iovs, n, nw) => { let t = 0; const m = self.u8(), d = self.dv(); let s = '';
        for (let i = 0; i < n; i++) { const p = d.getUint32(iovs + 8 * i, true), l = d.getUint32(iovs + 8 * i + 4, true); if (fd <= 2) s += new TextDecoder().decode(m.subarray(p, p + l)); t += l; const sk = self.fds.get(fd); if (sk && sk.sink) { const tx = new TextDecoder().decode(m.subarray(p, p + l)); if (self.onTrace) self.onTrace(tx); else self.log('[trace] ' + tx); } }
        if (s) self.log(s); d.setUint32(nw, t, true); return 0; },
      fd_fdstat_get: (fd, p) => { const d = self.dv(); d.setUint8(p, fd < 3 ? 2 : 4); d.setUint16(p + 2, 0, true); d.setBigUint64(p + 8, 0x1fffffffn, true); d.setBigUint64(p + 16, 0x1fffffffn, true); return 0; },
      path_open: (dfd, dfl, pp, pl, ofl, rb, ri, ff, outp) => { const t = new TextDecoder().decode(self.u8().subarray(pp, pp + pl)); let f = self.vfs['/' + t.replace(/^\//, '')]; if (!f && /flashlog\.txt$/.test(t)) { const fd = self.nextFd++; self.fds.set(fd, { d: new Uint8Array(0), pos: 0, sink: 1 }); self.dv().setUint32(outp, fd, true); return 0; } if (!f) { if (self.dbgOpen) self.log('[open?] ' + t + '\n'); return 44; }
        const fd = self.nextFd++; self.fds.set(fd, { d: f, pos: 0 }); self.dv().setUint32(outp, fd, true); return 0; },
      fd_read: (fd, iovs, n, nr) => { const f = self.fds.get(fd); if (!f) return 8; let t = 0; const d = self.dv();
        for (let i = 0; i < n; i++) { const p = d.getUint32(iovs + 8 * i, true), l = d.getUint32(iovs + 8 * i + 4, true); const c = Math.min(l, f.d.length - f.pos); self.u8().set(f.d.subarray(f.pos, f.pos + c), p); f.pos += c; t += c; if (c < l) break; }
        d.setUint32(nr, t, true); return 0; },
      fd_close: (fd) => { self.fds.delete(fd); return 0; },
      fd_seek: (fd, off, wh, np) => { const f = self.fds.get(fd); if (!f) return 70; off = Number(off); f.pos = wh === 0 ? off : wh === 1 ? f.pos + off : f.d.length + off; self.dv().setBigUint64(np, BigInt(f.pos), true); return 0; },
      fd_filestat_get: (fd, p) => { const f = self.fds.get(fd); if (!f) return 8; self.u8().fill(0, p, p + 64); self.dv().setUint8(p + 16, 4); self.dv().setBigUint64(p + 32, BigInt(f.d.length), true); return 0; },
      path_filestat_get: (dfd, fl, pp, pl, p) => { const t = new TextDecoder().decode(self.u8().subarray(pp, pp + pl)); const f = self.vfs['/' + t.replace(/^\//, '')]; if (!f) return 44; self.u8().fill(0, p, p + 64); self.dv().setUint8(p + 16, 4); self.dv().setBigUint64(p + 32, BigInt(f.length), true); return 0; },
      fd_prestat_get: (fd, p) => { if (fd !== 3) return 8; self.dv().setUint8(p, 0); self.dv().setUint32(p + 4, 1, true); return 0; },
      fd_prestat_dir_name: (fd, p) => { self.u8()[p] = 47; return 0; },
      environ_sizes_get: (c, s) => { self.dv().setUint32(c, 0, true); self.dv().setUint32(s, 0, true); return 0; }, environ_get: () => 0,
      args_sizes_get: (c, s) => { self.dv().setUint32(c, 0, true); self.dv().setUint32(s, 0, true); return 0; }, args_get: () => 0,
      clock_time_get: (id, prec, p) => {   // perf: no BigInt / Date alloc; 64-bit ns written as two exact 32-bit limbs (Flash calls this ~70k times per frame; the remaining cost is the wasm->js transition itself, see NOTES Session 38)
        let ms, fn; if (id === 0) { ms = Date.now() + (self.clkOff ?? (self.clkOff = Date.UTC(2020, 11, 1) - Date.now())); fn = 0; } else { const t = performance.now(); ms = Math.floor(t); fn = Math.floor((t - ms) * 1e6); }
        const ml = ms % 1048576, B = (ms - ml) / 1048576 * 1e6, Bl = B % 4096, lt = Bl * 1048576 + ml * 1e6 + fn, c = Math.floor(lt / 4294967296), d = self.dv(); d.setUint32(p, lt - c * 4294967296, true); d.setUint32(p + 4, (B - Bl) / 4096 + c, true); return 0; },
      clock_res_get: (id, p) => { self.dv().setBigUint64(p, 1000n, true); return 0; },
      random_get: (p, n) => { const b = self.u8().subarray(p, p + n); for (let o = 0; o < n; o += 65536) crypto.getRandomValues(b.subarray(o, Math.min(n, o + 65536))); return 0; },
      proc_exit: (c) => { throw new Error('exit ' + c); }, sched_yield: () => 0, poll_oneoff: () => 58,
    }, { get: (t, k) => t[k] || (() => 52) });
    const imports = { wasi_snapshot_preview1: wasi, env: {
      memory, host_exit: (c) => { self.log('exit ' + c); }, host_npn: () => 0,
      host_present: (p, w, h) => self.present(p, w, h), host_gl: (n, a) => (self.hostGL ? self.hostGL(self.cstr(n), a) : 0),
      host_font: (op, cp, tp, a, b) => self.hostFont(op, self.cstr(cp), self.cstr(tp), a, b),
      host_audio_write: (p, frames, rate, ch, bytes) => self.audioWrite(p, frames, rate, ch, bytes),
      host_fetch: () => -2, host_jit: () => 0, host_jit_prot: () => 0, host_vfs: () => -1, host_block: () => 0, host_wake: () => {}, host_spawn: () => {},
      host_try: () => { const sp = self.EX.__stack_pointer.value; try { self.EX.rt_thread_entry(); return 0; } catch (e) { if (e instanceof WebAssembly.RuntimeError) { self.EX.__stack_pointer.value = sp; return 1; } throw e; } },
      host_log: (p) => self.log('import call: ' + self.cstr(p)),
      host_trap: (w, a) => self.log(`TRAP: ${self.cstr(w)} @0x${a.toString(16)}`),
      fmod: (a, b) => a % b, fminf: Math.min, fmaxf: Math.max, ldexp: (x, e) => x * Math.pow(2, e),
      frexp: (x, p) => { if (x === 0 || !isFinite(x)) { self.dv().setInt32(p, 0, true); return x; }
        let e = Math.max(-1023, Math.floor(Math.log2(Math.abs(x))) + 1); let f = x * Math.pow(2, -e);
        while (Math.abs(f) < 0.5) { f *= 2; e--; } while (Math.abs(f) >= 1) { f /= 2; e++; }
        self.dv().setInt32(p, e, true); return f; },
    } };
    if (self.envOverrides) Object.assign(imports.env, self.envOverrides());
    this.module = wasm instanceof WebAssembly.Module ? wasm : null; const inst = await WebAssembly.instantiate(wasm, imports); const instance = inst.instance || inst; this.mark('instantiate_done');
    this.EX = instance.exports; if (this.jit && this.jit.reserve) this.jit.reserve(); if (!this.noInit) { this.loadElf(); this.setupGot(); } this.elf = null;   // the ELF bytes are copied into wasm memory; keeping the 16 MB buffer alive served nothing (Session 56) this.mark('mem_setup_done');
  }
  loadElf() {
    const elf = this.elf, dv = new DataView(elf.buffer, elf.byteOffset, elf.byteLength);
    const phoff = dv.getUint32(28, true), phentsize = dv.getUint16(42, true), phnum = dv.getUint16(44, true);
    for (let i = 0; i < phnum; i++) { const o = phoff + i * phentsize; if (dv.getUint32(o, true) !== 1) continue;
      const off = dv.getUint32(o + 4, true), va = dv.getUint32(o + 8, true), fsz = dv.getUint32(o + 16, true); this.u8().set(elf.subarray(off, off + fsz), va); }
  }
  setupGot() {   // same R_386_GLOB_DAT fixups as host/run.js
    const ex = this.EX, d = () => this.dv(), m = () => this.u8();
    let bump = 0x0d000000; const alloc = (n) => { const a = bump; bump = (bump + n + 15) & ~15; return a; };
    const FAKE = ['memcpy', 'alphasort', 'pthread_cancel', 'gdk_threads_lock', 'gdk_threads_unlock', 'g_cclosure_marshal_VOID__VOID', '__gmon_start__'];
    const fake = (n) => { const k = FAKE.indexOf(n); return k < 0 ? 0 : 0xf0000000 + 4 * k; };
    const cell = (v) => { const a = alloc(4); d().setUint32(a, v >>> 0, true); return a; };
    const skip = new Uint8Array(256).fill(1); for (let i = 0xc0; i < 0xe0; i++) skip[i] = 2; for (let i = 0xe0; i < 0xf0; i++) skip[i] = 3; for (let i = 0xf0; i < 0xf8; i++) skip[i] = 4; for (let i = 0xf8; i < 0xfc; i++) skip[i] = 5; skip[0xfc] = skip[0xfd] = 6;
    const asc = new DataView(new ArrayBuffer(512));
    for (let c = 0; c < 128; c++) { const ch = String.fromCharCode(c), al = /[A-Za-z]/.test(ch), dg = c >= 48 && c <= 57, lo = c >= 97 && c <= 122, up = c >= 65 && c <= 90, sp_ = c === 32 || (c >= 9 && c <= 13), pr = c >= 32 && c < 127, gr = c > 32 && c < 127, pu = gr && !al && !dg, xd = dg || /[a-fA-F]/.test(ch), ct = c < 32 || c === 127;
      asc.setUint16(c * 2, (al || dg ? 1 : 0) | (al ? 2 : 0) | (ct ? 4 : 0) | (dg ? 8 : 0) | (gr ? 0x10 : 0) | (lo ? 0x20 : 0) | (pr ? 0x40 : 0) | (pu ? 0x80 : 0) | (sp_ ? 0x100 : 0) | (up ? 0x200 : 0) | (xd ? 0x400 : 0), true); }
    const bytes = (b) => { const a = alloc(b.length); m().set(b, a); return a; };
      const primeList = () => new Uint8Array(new Uint32Array([2,3,5,7,11,13,17,19,23,29,37,41,47,53,59,67,73,79,89,97,107,127,137,149,163,179,193,211,227,251,271,293,317,347,379,409,443,479,521,563,607,653,709,769,829,907,977,1061,1151,1249,1361,1471,1583,1709,1847,1987,2141,2309,2503,2693,2903,3137,3389,3659,3943,4243,4567,4919,5297,5701,6143,6619,7121,7669,8263,8893,9587,10321,11113,11959,12889,13873,14929,16061,17291,18617,20029,21557,23197,24967,26861,28901,31121,33487,36037,38783,41729,44893,48299,51971,55921,60161,64747,69661,74941,80621,86743,93319,100391,107999,116189,125003,134489,144701,155671,167471,180179,193841,208553,224359,241361,259657,279337,300511,323333,347849,374219,402581,433093,465917,501223,539207,580079,624037,671339,722213,776947,835823,899159,967297,1040597,1119473,1204309,1295603,1393781,1499413,1613033,1735271,1866779,2008241,2160419,2324129,2500273,2689747,2893589,3112859,3348767,3602527,3875537,4169213,4485149,4825019,5190649,5584021,6007159,6462367,6952061,7478869,8045593,8655259,9311131,10016693,10775731,11592281,12470713,13415741,14432357,15526001,16702507,17968163,19329769,20794511,22370273,24065407,25888997,27850793,29961229,32231593,34673983,37301461,40128029,43168787,46439959,49959029,53744753,57817363,62198569,66911753,71982077,77436617,83304479,89616983,96407819,103713241,111572267,120026789,129121999,138906409,149432221,160755631,172937081,186041593,200139119,215304911,231619907,249171199,268052471,288364469,310215691,333722659,359010893,386215381,415481323,446964937,480834271,517270081,556466837,598633769,643995967,692795527,745292963,801768427,862523381,927882113,998193479,1073832769,1155203759,1242740773,1336910941,1438216991,1547199593,1664440513,1790565463,1926247681,2072211439,2229235717,2398158727,2579882083,2775375697,2985683083,3211926769,3455314349,3717144913,3998815957,4294967291,4294967291]).buffer);;  // libstdc++ std::tr1::__detail::__prime_list (256 increasing primes; exact values do not matter, only that bucket counts are non-zero primes)
    for (const g of this.got) {
      let v;
      if (g.addr !== undefined) v = g.addr;
      else if (/^(__gmon_start__|_ITM_|_Jv_)/.test(g.name)) v = 0;
      else if (g.kind === 'func') v = fake(g.name);
      else switch (g.name) {
        case 'stdout': v = cell(ex.rt_stdout_ptr()); break; case 'stderr': v = cell(ex.rt_stderr_ptr()); break; case 'stdin': v = cell(ex.rt_stdin_ptr()); break;
        case 'gtk_major_version': v = cell(2); break; case 'gtk_minor_version': v = cell(20); break; case 'gdk_display': v = cell(0x300000); break;
        case '_ZNSt3tr18__detail12__prime_listE': v = bytes(primeList()); break;
        case 'g_utf8_skip': v = bytes(skip); break; case 'g_ascii_table': v = bytes(new Uint8Array(asc.buffer)); break;
        case 'gdk_threads_lock': case 'gdk_threads_unlock': v = cell(fake(g.name)); break;
        default: v = alloc(Math.max(16, g.size || 16));
      }
      d().setUint32(g.off, v >>> 0, true);
    }
  }
  get volume() { return this._vol === undefined ? 1 : this._vol; }
  set volume(v) { v = Math.max(0, Math.min(1, +v || 0)); this._vol = v; const A = this.audio; if (A && A.gain) A.gain.gain.value = v; }
  audioWrite(p, frames, rate, ch, bytes) {
    const A = this.audio = this.audio || { ctx: null, next: 0, frames: 0 };
    A.frames += frames; if (this.canvas) this.canvas.dataset.audio = A.frames;
    if (!A.ctx) { try { A.ctx = new (window.AudioContext || window.webkitAudioContext)({ sampleRate: rate }); } catch (e) { A.ctx = null; return; }
      A.gain = A.ctx.createGain(); A.gain.gain.value = this._vol === undefined ? 1 : this._vol; A.gain.connect(A.ctx.destination);   // master volume (JS API: set volume)
      const rs = () => { if (A.ctx.state === 'suspended') A.ctx.resume(); }; ['pointerdown', 'keydown', 'click'].forEach((e) => window.addEventListener(e, rs)); rs(); }
    const ctx = A.ctx; if (bytes !== 2) return;
    const i16 = new Int16Array(this.memory.buffer.slice(p, p + frames * ch * 2)), buf = ctx.createBuffer(ch, frames, rate);
    for (let c = 0; c < ch; c++) { const d = buf.getChannelData(c); for (let i = 0; i < frames; i++) d[i] = i16[i * ch + c] / 32768; }
    const src = ctx.createBufferSource(); src.buffer = buf; src.connect(A.gain || ctx.destination);
    const t = Math.max(ctx.currentTime + 0.02, A.next); src.start(t); A.next = t + frames / rate;
  }
  present(p, w, h) {
    if (!this.marks || !this.marks.first_present) this.mark('first_present');
    const px = new Uint32Array(this.memory.buffer, p, 1024 * 768);
    if (this.canvas.width !== w || this.canvas.height !== h) { this.canvas.width = w; this.canvas.height = h; }
    const img = this.ctx.createImageData(w, h), o = img.data;
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) { const v = px[y * 1024 + x], i = (y * w + x) * 4; o[i] = (v >> 16) & 255; o[i + 1] = (v >> 8) & 255; o[i + 2] = v & 255; o[i + 3] = 255; }
    if (!this.marks || !this.marks.green) { const c = px[(h >> 1) * 1024 + (w >> 1)]; if (((c >> 8) & 255) > 150 && ((c >> 16) & 255) < 60 && (c & 255) < 60) this.mark('green'); }   // centre pixel green (corpus/jitbench pass), Session 57 timings
    this.ctx.putImageData(img, 0, 0); (this.swapT = this.swapT || []).push(performance.now()); this.frames++; this.canvas.dataset.frames = this.frames; if (this.frames === 1) this.canvas.dataset.first = Math.round(performance.now());
  }
  // ---- NPAPI sequence (same as run.js pluginMode) ----
  g(n) { return this.dv().getUint32(this.EX[n].value, true); }
  w(n, v) { this.dv().setUint32(this.EX[n].value, v >>> 0, true); }
  alloc(n) { const a = this.heap; this.heap = (this.heap + n + 15) & ~15; return a; }
  str(t) { const a = this.alloc(t.length + 1); this.u8().set(new TextEncoder().encode(t + '\0'), a); return a; }
  callx(addr, ...a) {
    let e = this.g('esp'); for (let i = a.length - 1; i >= 0; i--) { e -= 4; this.dv().setUint32(e, a[i] >>> 0, true); }
    e -= 4; this.dv().setUint32(e, 0, true); this.w('esp', e);
    this.EX.call_ind(addr); this.w('esp', this.g('esp') + 4 * a.length); return this.g('eax');
  }
  async start(swfBytes, swfName = 'movie.swf', baseUrl = '') {
    const ex = this.EX, dv = () => this.dv(), J = this.J, STACK_TOP = 0x0f000000, TLS = 0x0e000000;
    this.W = 320; this.H = 240;
    this.heap = 0x0c000000;
    let sp = STACK_TOP; const strs = ['fp32.elf']; const ptrs = [];
    for (const s of strs) { sp -= s.length + 1; this.u8().set(new TextEncoder().encode(s + '\0'), sp); ptrs.push(sp); }
    sp &= ~15; sp -= 4 * (ptrs.length + 3); dv().setUint32(sp, ptrs.length, true); ptrs.forEach((p, i) => dv().setUint32(sp + 4 + 4 * i, p, true));
    this.w('esp', sp); this.w('gs_base', TLS); this.w('fs_base', TLS); dv().setUint32(TLS, TLS, true);
    this.w('esp', sp - 0x1000);
    if (this.EX.rt_libc_init) this.EX.rt_libc_init();
    const callx = this.callx.bind(this), str = this.str.bind(this), alloc = this.alloc.bind(this);
    const ex_ = J.exports;
    callx(J.init);
    for (const f of J.init_array) if (f && f !== 0xffffffff) callx(f);
    callx(ex_.NP_GetMIMEDescription);
    const ns = alloc(512), pf = alloc(512);
    if (this.wmode === 'window') ex.rt_np_set_wl(0);
    ex.rt_np_fill_netscape(ns); dv().setUint16(pf, 4 + 14 * 4, true);
    callx(ex_.NP_Initialize, ns, pf);
    const pfn = this.pfn = (k) => dv().getUint32(pf + 4 + 4 * k, true);
    const NEWP = 0, SETWIN = 2, NEWSTREAM = 3, DESTROYSTREAM = 4, WRITE = 7, EVENT = 9, URLNOTIFY = 10;
    this.npp = alloc(16); const npp = this.npp;
    const argn = alloc(16), argv = alloc(16);
    [['src', swfName], ['width', '320'], ['height', '240'], ['wmode', this.wmode]].forEach(([k, v], i) => { dv().setUint32(argn + 4 * i, str(k), true); dv().setUint32(argv + 4 * i, str(v), true); });
    callx(pfn(NEWP), str('application/x-shockwave-flash'), npp, 1, 4, argn, argv, 0);
    const win = alloc(64), cb = alloc(32); this.disp = 0x300000;
    dv().setUint32(cb + 4, this.disp, true); dv().setUint32(cb + 8, 0x310000, true); dv().setUint32(cb + 12, 0x320000, true); dv().setUint32(cb + 16, 24, true);
    dv().setInt32(win + 4, 0, true); dv().setUint32(win + 12, 320, true); dv().setUint32(win + 16, 240, true);
    dv().setUint16(win + 24, 240, true); dv().setUint16(win + 26, 320, true); dv().setUint32(win + 28, cb, true); dv().setUint32(win, 0x400001, true); dv().setUint32(win + 32, 2, true);
    callx(pfn(SETWIN), npp, win);
    const serve = (url, notify, data) => {
      let mime = 'application/x-shockwave-flash';
      if (url.startsWith('javascript:')) { data = new TextEncoder().encode('http://localhost/page.html__flashplugin_unique__'); mime = 'text/plain'; }
      const strm = alloc(64); dv().setUint32(strm + 4, str(url), true); dv().setUint32(strm + 8, str(url), true); dv().setUint32(strm + 12, data ? data.length : 0, true); dv().setUint32(strm + 20, notify, true);
      if (!data) { callx(pfn(URLNOTIFY), npp, str(url), 1, notify); return; }
      const stype = alloc(4); dv().setUint32(stype, 1, true);
      callx(pfn(NEWSTREAM), npp, str(mime), strm, 0, stype);
      let off = 0; const buf = alloc(data.length + 16); this.u8().set(data, buf);
      while (off < data.length) { const n = Math.min(16384, data.length - off); const r = callx(pfn(WRITE), npp, strm, off, n, buf + off); if (r === 0 || (r | 0) < 0) break; off += Math.min(n, r); }
      callx(pfn(DESTROYSTREAM), npp, strm, 0); callx(pfn(URLNOTIFY), npp, str(url), 0, notify);
    };
    this.serveAll = () => { let guard = 0; while (ex.rt_np_nreq() && guard++ < 16) { const n = ex.rt_np_nreq(); const reqs = []; for (let i = 0; i < n; i++) reqs.push([this.cstr(ex.rt_np_req_url(i)), ex.rt_np_req_notify(i)]); ex.rt_np_req_clear(); for (const [u, nf] of reqs) {
      if (u.startsWith('javascript:')) { serve(u, nf, null); continue; }
      // network request (URLLoader etc.): resolve against the SWF URL, fetch, then deliver as an NPAPI stream
      fetch(new URL(u, new URL(baseUrl, location.href))).then((r) => (r.ok ? r.arrayBuffer() : null)).then((b) => serve(u, nf, b ? new Uint8Array(b) : null), () => serve(u, nf, null)); } } };
    this.serveAll(); serve('file:///' + swfName, 0, swfBytes); this.serveAll();
    if (this.wmode === 'window') ex.rt_gtk_activate(320, 240);
    this.ev = alloc(256); this.lastExp = 0; this.running = true;
    this.tick();
  }
  tick() {
    if (!this.running) return;
    const ex = this.EX, dv = this.dv(), ev = this.ev;
    try {
      this.serveAll(); ex.rt_pump();
      const now = performance.now();
      const inval = ex.rt_np_inval ? ex.rt_np_inval() : 0;
      if (inval || now - this.lastExp > 1000) { this.lastExp = now;
        dv.setUint32(ev, 13, true); dv.setUint32(ev + 12, this.disp, true); dv.setUint32(ev + 16, 0x400001, true);
        dv.setInt32(ev + 20, 0, true); dv.setInt32(ev + 24, 0, true); dv.setInt32(ev + 28, 320, true); dv.setInt32(ev + 32, 240, true);
        this.callx(this.pfn(9), this.npp, ev); }
      ex.rt_present();
    } catch (e) { this.log('tick failed: ' + e.message); this.running = false; return; }
    const w = ex.rt_wake_ms ? ex.rt_wake_ms() : 16;
    this.timer = setTimeout(() => this.tick(), Math.min(w, 20));
  }
  // ---- input: GDK event structs delivered through the plugin's gtk "event" signal ----
  input(kind, x, y, arg, state) {
    if (this.wmode === 'window') { if (this.EX.rt_gtk_input) { try { this.EX.rt_gtk_input(kind, x | 0, y | 0, arg | 0, state | 0); } catch (e) { this.log('input failed: ' + e.message); } } return; }
    // windowless: XEvent structs through NPP_HandleEvent (3 motion->6, 4 press->4, 7 release->5, 8 keypress->2, 9 keyrelease->3)
    const dv = this.dv(), ev = this.ev + 0x40, t = { 3: 6, 4: 4, 7: 5, 8: 2, 9: 3 }[kind]; if (!t) return;
    for (let o = 0; o < 96; o += 4) dv.setUint32(ev + o, 0, true);
    dv.setUint32(ev, t, true); dv.setUint32(ev + 12, this.disp, true); dv.setUint32(ev + 16, 0x400001, true); dv.setUint32(ev + 28, (performance.now() | 0) >>> 0, true);
    dv.setInt32(ev + 32, x, true); dv.setInt32(ev + 36, y, true); dv.setInt32(ev + 40, x, true); dv.setInt32(ev + 44, y, true); dv.setUint32(ev + 48, state, true);
    if (t === 4 || t === 5) dv.setUint32(ev + 52, arg, true); else if (t === 6) dv.setUint32(ev + 52, 0, true); else dv.setUint32(ev + 52, arg & 0xff, true);
    dv.setUint32(ev + 56, 1, true);
    try { this.callx(this.pfn(9), this.npp, ev); } catch (e) { this.log('input failed: ' + e.message); }
  }
  attach() {
    const c = this.canvas, pos = (e) => { const r = c.getBoundingClientRect(); return [(e.clientX - r.left) * c.width / r.width, (e.clientY - r.top) * c.height / r.height]; };
    const st = (e) => (e.shiftKey ? 1 : 0) | (e.ctrlKey ? 4 : 0) | (e.altKey ? 8 : 0);
    c.addEventListener('mousedown', (e) => { const [x, y] = pos(e); this.input(4, x, y, e.button + 1, st(e)); });
    c.addEventListener('mouseup', (e) => { const [x, y] = pos(e); this.input(7, x, y, e.button + 1, st(e)); });
    c.addEventListener('mousemove', (e) => { const [x, y] = pos(e); this.input(3, x, y, 0, st(e)); });
    c.tabIndex = 0;
    c.addEventListener('keydown', (e) => { this.input(8, 0, 0, FlashPlayer.XKEY[e.code] || 0, st(e)); });
    c.addEventListener('keyup', (e) => { this.input(9, 0, 0, FlashPlayer.XKEY[e.code] || 0, st(e)); });
  }
}
// physical key (KeyboardEvent.code) -> X keycode (evdev + 8, US layout)
FlashPlayer.XKEY = (() => { const m = { Escape: 9, Minus: 20, Equal: 21, Backspace: 22, Tab: 23, BracketLeft: 34, BracketRight: 35, Enter: 36, ControlLeft: 37, Semicolon: 47, Quote: 48, Backquote: 49, ShiftLeft: 50, Backslash: 51,
  Comma: 59, Period: 60, Slash: 61, ShiftRight: 62, AltLeft: 64, Space: 65, F11: 95, F12: 96, Home: 110, ArrowUp: 111, PageUp: 112, ArrowLeft: 113, ArrowRight: 114, End: 115, ArrowDown: 116, PageDown: 117, Insert: 118, Delete: 119, ControlRight: 105, AltRight: 108 };
  '1234567890'.split('').forEach((c, i) => m['Digit' + c] = 10 + i); 'QWERTYUIOP'.split('').forEach((c, i) => m['Key' + c] = 24 + i); 'ASDFGHJKL'.split('').forEach((c, i) => m['Key' + c] = 38 + i); 'ZXCVBNM'.split('').forEach((c, i) => m['Key' + c] = 52 + i);
  for (let i = 1; i <= 10; i++) m['F' + i] = 66 + i; return m; })();
window.FlashPlayer = FlashPlayer;
