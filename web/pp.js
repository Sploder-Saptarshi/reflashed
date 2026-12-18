// Browser host for the PPAPI (Pepper) Flash Player: PPP_* sequence + Stage3D via PPB_Graphics3D/PPB_OpenGLES2 -> WebGL (web/gles2.js).
// usage: const p = new PepperPlayer(canvas, {base:'assets/', elfName:'pp.elf', jsonName:'pp.json'}); await p.load(); await p.startPP(bytes, 'movie.swf');
class PepperPlayer extends FlashPlayer {
  envOverrides() { // JSPI coroutine threads (same as host/run.js): host_block suspends the calling wasm stack
    const self = this; this.waiters = new Map();
    return {
      host_block: new WebAssembly.Suspending((key, ms) => new Promise((res) => { let t, w = null; const fin = (v) => { if (w === null) return; w = null; clearTimeout(t); res(v); };
        const rec = { fin }; w = rec; if (key) { let l = self.waiters.get(key); if (!l) self.waiters.set(key, l = []); l.push(rec); }
        if (ms >= 0) t = setTimeout(() => { if (key) { const l = self.waiters.get(key); const i = l.indexOf(rec); if (i >= 0) l.splice(i, 1); } fin(110); }, ms); })),
      host_wake: (key, n) => { const l = self.waiters.get(key); if (!l) return; const k = n < 0 ? l.length : Math.min(n, l.length); for (const r of l.splice(0, k)) r.fin(0); },
      host_spawn: (idx) => { self.promisingThread(idx).catch((e) => self.log('[thread ' + idx + '] failed: ' + e.message + '\n')); },
    };
  }
  hostGL(name, argp) {
    if (name === '#create') { // Graphics3D context: the canvas becomes a WebGL canvas
      const gl = this.canvas.getContext('webgl2', { alpha: false, antialias: false, preserveDrawingBuffer: true }) || this.canvas.getContext('webgl', { alpha: false, antialias: false, preserveDrawingBuffer: true });
      this.gl = gl; this.canvas.dataset.gl = gl ? (gl instanceof WebGL2RenderingContext ? 'webgl2' : 'webgl') : 'none';
      if (!this.sigsP) throw new Error('gles2 sigs not loaded');
      this.gles = makeGLES2(gl, () => this.memory.buffer, this.sigs, (n) => this.EX.malloc(n)); this.glCalls = 0; return 0;
    }
    if (name === '#resize') { const d = this.dv(); const w = d.getUint32(argp + 4, true), h = d.getUint32(argp + 8, true); this.canvas.width = w; this.canvas.height = h; this.gl && this.gl.viewport(0, 0, w, h); return 0; }
    if (name === '#swap') { this.frames++; this.canvas.dataset.frames = this.frames; return 0; }
    if (!this.gles) return 0;
    this.glErr = /[?&]glerr/.test(location.search); this.glCalls++; (this.glLog = this.glLog || []).push(name); try { const r = this.gles.call(name, argp); if (this.glErr && name !== 'GetError') { const e = this.gl.getError(); if (e) { this.glLog.push('!' + name + '=0x' + e.toString(16)); } } return r; } catch (e) { this.log('[gl] ' + name + ' failed: ' + e.message + '\n'); return 0; }
  }
  async startPP(swfBytes, swfName = 'movie.swf') {
    this.sigs = await (await fetch(this.base + 'gles2_sigs.json')).json(); this.sigsP = true;
    const ex = this.EX, dv = () => this.dv(), J = this.J, TLS = 0x0e000000, ex_ = J.exports;
    this.W = 320; this.H = 240; this.heap = 0x0c000000; this.vfs['/' + swfName] = swfBytes;
    let sp = 0x0f000000 - 64; this.w('esp', sp); this.w('gs_base', TLS); this.w('fs_base', TLS); dv().setUint32(TLS, TLS, true); this.w('esp', sp - 0x1000);
    if (ex.rt_libc_init) ex.rt_libc_init();
    const EXs = this.EX; EXs.rt_set_jspi(1);
    const rhc = WebAssembly.promising(EXs.rt_host_call); this.promisingThread = WebAssembly.promising(EXs.rt_thread_main); this.rhc = rhc;
    const callx = async (addr, ...a) => (await rhc(0, addr, a.length, a[0] >>> 0, a[1] >>> 0, a[2] >>> 0, a[3] >>> 0)) >>> 0;
    const str = this.str.bind(this), alloc = this.alloc.bind(this);
    await callx(J.init); for (const f of J.init_array) if (f && f !== 0xffffffff) await callx(f);
    if (/[?&]trace/.test(location.search) && ex.rt_ppb_trace) ex.rt_ppb_trace(1);
    await callx(ex_.PPP_InitializeModule, 0x1234, ex.rt_ppb_get_fn());
    const ppp = await callx(ex_.PPP_GetInterface, str('PPP_Instance;1.1'));
    const an = alloc(16), av = alloc(16); [['src', '/' + swfName], ['width', '320'], ['height', '240'], ['wmode', this.wmode === 'opaque' ? 'direct' : this.wmode]].forEach(([k, v], i) => { dv().setUint32(an + 4 * i, str(k), true); dv().setUint32(av + 4 * i, str(v), true); });
    const ld = ex.rt_ppb_doc_loader(str('/' + swfName));
    await callx(dv().getUint32(ppp, true), 1, 4, an, av);
    await callx(dv().getUint32(ppp + 8, true), 1, ex.rt_ppb_view()); await callx(dv().getUint32(ppp + 12, true), 1, 1);
    await callx(dv().getUint32(ppp + 16, true), 1, ld);
    this.running = true; this.tick();
  }
  tick() {
    if (!this.running) return;
    if (!this.busy) { this.busy = true; this.rhc(1, 0, 0, 0, 0, 0, 0).then(() => { this.busy = false; }, (e) => { this.log('pump failed: ' + e.message + '\n'); this.busy = false; }); }
    this.timer = setTimeout(() => this.tick(), 5);
  }
}
if (typeof window !== 'undefined') window.PepperPlayer = PepperPlayer;
