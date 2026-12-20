// OpenGL ES for the AIR player on a WebGL2 context: web/gles2.js handles the ES2 calls (the same dispatcher as the
// Flash 32 build); this adds the ES3 / Apple multisample entry points AIR's iOS renderer uses, and EAGL's drawable,
// an RGBA8 renderbuffer that presentRenderbuffer: copies to the canvas.
// makeAIRGL(gl, getBuf, sigs, alloc, makeGLES2, canvas) -> { call(namePtr, argp), drawable(w, h), present(), stats }
(function (root) {
  function makeAIRGL(gl, getBuf, sigs, alloc, makeGLES2, canvas) {
    const es = makeGLES2(gl, getBuf, sigs, alloc), objs = es.objs;
    const dv = () => new DataView(getBuf());
    const u32s = (p, n) => Array.from(new Uint32Array(getBuf(), p, n));
    const names = new Map();
    const nameOf = (p) => { let n = names.get(p); if (!n) { const m = new Uint8Array(getBuf()); let e = p, s = ''; while (m[e]) s += String.fromCharCode(m[e++]); names.set(p, n = s); } return n; };
    let drawable = null, presentFB = null, dw = 0, dh = 0;
    const stats = { calls: 0, draws: 0, presents: 0 };
    const extTarget = (a) => (a === 0x1800 ? 0x8CE0 : a === 0x1801 ? 0x8D00 : a === 0x1802 ? 0x8D20 : a);   // GL_COLOR/DEPTH/STENCIL_EXT
    const fbSize = (target) => {   // size of a framebuffer's colour attachment
      const o = gl.getFramebufferAttachmentParameter(target, 0x8CE0, 0x8CD1), t = gl.getFramebufferAttachmentParameter(target, 0x8CE0, 0x8CD0);
      if (t === 0x8D41 && o) { const old = gl.getParameter(0x8CA7); gl.bindRenderbuffer(0x8D41, o); const w = gl.getRenderbufferParameter(0x8D41, 0x8D42), h = gl.getRenderbufferParameter(0x8D41, 0x8D43); gl.bindRenderbuffer(0x8D41, old); return [w, h]; }
      return [dw, dh];
    };
    const samples = (n) => Math.min(n, gl.getParameter(0x8D57) || 0);
    const SP = {
      DrawBuffers: (a) => gl.drawBuffers(u32s(a[2], a[1])),
      DrawElementsInstanced: (a) => { stats.draws++; gl.drawElementsInstanced(a[1], a[2] | 0, a[3], a[4], a[5] | 0); },
      DrawArraysInstanced: (a) => { stats.draws++; gl.drawArraysInstanced(a[1], a[2] | 0, a[3] | 0, a[4] | 0); },
      InvalidateFramebuffer: (a) => gl.invalidateFramebuffer(a[1], u32s(a[3], a[2])),
      DiscardFramebufferEXT: (a) => gl.invalidateFramebuffer(a[1], u32s(a[3], a[2]).map(extTarget)),
      RenderbufferStorageMultisample: (a) => gl.renderbufferStorageMultisample(a[1], samples(a[2]), a[3], a[4], a[5]),
      RenderbufferStorageMultisampleAPPLE: (a) => gl.renderbufferStorageMultisample(a[1], samples(a[2]), a[3], a[4], a[5]),
      ResolveMultisampleFramebufferAPPLE: () => {   // READ_FRAMEBUFFER_APPLE -> DRAW_FRAMEBUFFER_APPLE, whole colour buffer
        const [w, h] = fbSize(0x8CA8); const sc = gl.isEnabled(0x0C11); if (sc) gl.disable(0x0C11);
        gl.blitFramebuffer(0, 0, w, h, 0, 0, w, h, 0x4000, 0x2600); if (sc) gl.enable(0x0C11);
      },
      FramebufferRenderbuffer: (a) => { const rb = a[4] ? objs[a[4]] : null; gl.framebufferRenderbuffer(a[1], a[2], a[3], rb); if (rb && rb === drawable && a[2] === 0x8CE0) presentFB = gl.getParameter(0x8CA6); },
      DrawArrays: (a) => { stats.draws++; gl.drawArrays(a[1], a[2] | 0, a[3] | 0); },
      DrawElements: (a) => { stats.draws++; gl.drawElements(a[1], a[2] | 0, a[3], a[4]); },
    };
    function call(np, argp) {
      stats.calls++;
      const name = nameOf(np), h = SP[name];
      if (h) { const D = dv(), a = []; const n = (sigs[name]?.params.length || 0) + 1; for (let i = 0; i < n; i++) a.push(D.getUint32(argp + 4 * i, true)); const r = h(a); return r === undefined ? 0 : r >>> 0; }
      return es.call(name, argp);
    }
    function drawableStorage(w, h) {   // EAGLContext renderbufferStorage:fromDrawable:
      drawable = gl.getParameter(0x8CA7); dw = w; dh = h;
      if (canvas && (canvas.width !== w || canvas.height !== h)) { canvas.width = w; canvas.height = h; }
      gl.renderbufferStorage(0x8D41, 0x8058, w, h);   // RGBA8
    }
    function present() {   // EAGLContext presentRenderbuffer: copy the drawable's framebuffer to the canvas
      stats.presents++;
      if (!presentFB) return;
      const rf = gl.getParameter(0x8CAA), df = gl.getParameter(0x8CA6), sc = gl.isEnabled(0x0C11);
      if (sc) gl.disable(0x0C11);
      gl.bindFramebuffer(0x8CA8, presentFB); gl.bindFramebuffer(0x8CA9, null);
      gl.blitFramebuffer(0, 0, dw, dh, 0, 0, dw, dh, 0x4000, 0x2600);
      gl.bindFramebuffer(0x8CA8, rf); gl.bindFramebuffer(0x8CA9, df);
      if (sc) gl.enable(0x0C11);
    }
    return { call, drawable: drawableStorage, present, stats };
  }
  // a WebGL2 stand-in for running headless under node: objects are plain records, queries answer like a
  // conformant ES3 device, nothing is drawn
  function mockWebGL2() {
    const P = { 0x0D33: 4096, 0x84E8: 4096, 0x851C: 4096, 0x8869: 16, 0x8872: 16, 0x8B4C: 16, 0x8B4D: 32, 0x8DFB: 1024, 0x8DFD: 224, 0x8DFC: 15, 0x8D57: 4, 0x8CDF: 8, 0x8824: 8, 0x0D3A: [4096, 4096],
      0x1F00: 'airwasm', 0x1F01: 'mock WebGL2', 0x1F02: 'WebGL 2.0', 0x8B8C: 'WebGL GLSL ES 3.00', 0x0BA2: [0, 0, 1024, 768], 0x0D50: 8, 0x0D52: 8, 0x0D53: 8, 0x0D54: 8, 0x0D55: 8, 0x0D56: 24, 0x0D57: 8 };
    const bind = {}; let unit = 0;
    const rec = (k) => ({ kind: k, w: 0, h: 0 });
    const gl = {
      getParameter: (p) => (p in bind ? bind[p] : P[p] ?? 0), getError: () => 0, getSupportedExtensions: () => [], getExtension: () => null,
      createBuffer: () => rec('buf'), createTexture: () => rec('tex'), createFramebuffer: () => rec('fb'), createRenderbuffer: () => rec('rb'), createShader: () => rec('sh'), createProgram: () => rec('prog'),
      bindFramebuffer: (t, o) => { if (t === 0x8D40 || t === 0x8CA9) bind[0x8CA6] = o; if (t === 0x8D40 || t === 0x8CA8) bind[0x8CAA] = o; },
      bindRenderbuffer: (t, o) => { bind[0x8CA7] = o; }, bindTexture: () => {}, activeTexture: (u) => { unit = u; },
      renderbufferStorage: (t, f, w, h) => { const r = bind[0x8CA7]; if (r) { r.w = w; r.h = h; } }, renderbufferStorageMultisample: (t, s, f, w, h) => { const r = bind[0x8CA7]; if (r) { r.w = w; r.h = h; } },
      getRenderbufferParameter: (t, p) => { const r = bind[0x8CA7]; return !r ? 0 : p === 0x8D42 ? r.w : p === 0x8D43 ? r.h : 0; },
      getFramebufferAttachmentParameter: () => null,
      checkFramebufferStatus: () => 0x8CD5, getShaderParameter: () => true, getProgramParameter: (p, k) => (k === 0x8B89 || k === 0x8B86 ? 0 : true),
      getShaderInfoLog: () => '', getProgramInfoLog: () => '', getAttribLocation: () => 0, getUniformLocation: () => ({}), getActiveAttrib: () => null, getActiveUniform: () => null,
      getShaderPrecisionFormat: () => ({ rangeMin: 127, rangeMax: 127, precision: 23 }), isEnabled: () => false,
    };
    return new Proxy(gl, { get: (o, k) => (k in o ? o[k] : () => undefined) });
  }
  const api = { makeAIRGL, mockWebGL2 };
  if (typeof module !== 'undefined') module.exports = api; else Object.assign(root, api);
})(typeof globalThis !== 'undefined' ? globalThis : this);
