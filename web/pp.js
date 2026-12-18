// Browser host for the PPAPI (Pepper) Flash Player: PPP_* sequence + Stage3D via PPB_Graphics3D/PPB_OpenGLES2 -> WebGL (web/gles2.js).
// usage: const p = new PepperPlayer(canvas, {base:'assets/', elfName:'pp.elf', jsonName:'pp.json'}); await p.load(); await p.startPP(bytes, 'movie.swf');
class PepperPlayer extends FlashPlayer {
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
    this.glCalls++; try { return this.gles.call(name, argp); } catch (e) { this.log('[gl] ' + name + ' failed: ' + e.message + '\n'); return 0; }
  }
  async startPP(swfBytes, swfName = 'movie.swf') {
    this.sigs = await (await fetch(this.base + 'gles2_sigs.json')).json(); this.sigsP = true;
    const ex = this.EX, dv = () => this.dv(), J = this.J, TLS = 0x0e000000, ex_ = J.exports;
    this.W = 320; this.H = 240; this.heap = 0x0c000000; this.vfs['/' + swfName] = swfBytes;
    let sp = 0x0f000000 - 64; this.w('esp', sp); this.w('gs_base', TLS); this.w('fs_base', TLS); dv().setUint32(TLS, TLS, true); this.w('esp', sp - 0x1000);
    if (ex.rt_libc_init) ex.rt_libc_init();
    const callx = this.callx.bind(this), str = this.str.bind(this), alloc = this.alloc.bind(this);
    callx(J.init); for (const f of J.init_array) if (f && f !== 0xffffffff) callx(f);
    callx(ex_.PPP_InitializeModule, 0x1234, ex.rt_ppb_get_fn());
    const ppp = callx(ex_.PPP_GetInterface, str('PPP_Instance;1.1'));
    const an = alloc(16), av = alloc(16); [['src', '/' + swfName], ['width', '320'], ['height', '240'], ['wmode', this.wmode === 'opaque' ? 'direct' : this.wmode]].forEach(([k, v], i) => { dv().setUint32(an + 4 * i, str(k), true); dv().setUint32(av + 4 * i, str(v), true); });
    callx(dv().getUint32(ppp, true), 1, 4, an, av);
    callx(dv().getUint32(ppp + 8, true), 1, ex.rt_ppb_view()); callx(dv().getUint32(ppp + 12, true), 1, 1);
    callx(dv().getUint32(ppp + 16, true), 1, ex.rt_ppb_doc_loader(str('/' + swfName)));
    this.running = true; this.tick();
  }
  tick() {
    if (!this.running) return;
    try { this.EX.rt_ppb_pump(); if (this.EX.rt_pump) this.EX.rt_pump(); } catch (e) { this.log('tick failed: ' + e.message + '\n'); this.running = false; return; }
    this.timer = setTimeout(() => this.tick(), this.EX.rt_ppb_pending() ? 0 : 8);
  }
}
if (typeof window !== 'undefined') window.PepperPlayer = PepperPlayer;
