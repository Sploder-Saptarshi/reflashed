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
    const stats = { calls: 0, draws: 0, presents: 0, getErrors: 0 }, verStr = {};
    const glErrors = typeof location !== 'undefined' && /[?&]glerrors\b/.test(location.search);
    // glGetError is a synchronous round trip to the GPU process (a stall each time): counted in stats.getErrors
    if (gl.getError && !gl.__counted) { const ge = gl.getError.bind(gl); gl.getError = () => { stats.getErrors++; return ge(); }; gl.__counted = true; }
    const extTarget = (a) => (a === 0x1800 ? 0x8CE0 : a === 0x1801 ? 0x8D00 : a === 0x1802 ? 0x8D20 : a);   // GL_COLOR/DEPTH/STENCIL_EXT
    // sizes of renderbuffers and what is attached for colour, noted as they are set: asking WebGL for them waits for the GPU
    const rbSize = new WeakMap(), fbColor = new WeakMap(), fbOf = (target) => gl.getParameter(target === 0x8CA8 ? 0x8CAA : 0x8CA6);
    const sized = (w, h) => { const rb = gl.getParameter(0x8CA7); if (rb) rbSize.set(rb, [w, h]); };
    const attached = (target, att, rb) => { const fb = att === 0x8CE0 && fbOf(target); if (fb) fbColor.set(fb, rb); };
    const fbSize = (target) => { const fb = fbOf(target), rb = fb && fbColor.get(fb); return (rb && rbSize.get(rb)) || [dw, dh]; };   // of its colour renderbuffer
    const samples = (n) => Math.min(n, gl.getParameter(0x8D57) || 0);
    // ---- client-side arrays: ES2 lets vertex attributes and indices point at ordinary memory, WebGL does not.
    // Such attributes are recorded and copied into scratch buffers at each draw; element buffers keep a shadow copy
    // so the highest index a draw uses is known.
    let arrayBuf = 0, elemBuf = 0;
    const attrs = [], enabled = new Set(), scratch = [], shadow = new Map();   // shadow: element buffer id -> bytes
    let scratchIdx = null;
    const TSZ = { 0x1400: 1, 0x1401: 1, 0x1402: 2, 0x1403: 2, 0x1404: 4, 0x1405: 4, 0x1406: 4, 0x140B: 2, 0x8D61: 2, 0x140C: 4 };
    const maxIndex = (bytes, type, count) => {
      const v = type === 0x1405 ? new Uint32Array(bytes.buffer, bytes.byteOffset, count) : type === 0x1403 ? new Uint16Array(bytes.buffer, bytes.byteOffset, count) : bytes.subarray(0, count);
      let m = 0; for (let i = 0; i < v.length; i++) if (v[i] > m) m = v[i]; return m;
    };
    const uploadClient = (lastVertex) => {   // copy each enabled client attribute's vertices 0..lastVertex
      let any = false;
      for (const i of enabled) {
        const a = attrs[i]; if (!a || !a.client) continue;
        const esz = a.size * (TSZ[a.type] || 4), st = a.stride || esz, n = lastVertex * st + esz;
        const sb = scratch[i] || (scratch[i] = gl.createBuffer());
        gl.bindBuffer(0x8892, sb); gl.bufferData(0x8892, new Uint8Array(getBuf(), a.ptr, n), 0x88E0);   // STREAM_DRAW
        gl.vertexAttribPointer(i, a.size, a.type, a.norm, st, 0); any = true;
      }
      if (any) gl.bindBuffer(0x8892, objs[arrayBuf] || null);
      return any;
    };
    const anyClient = () => { for (const i of enabled) if (attrs[i] && attrs[i].client) return true; return false; };
    const drawElems = (a, instances) => {
      const [mode, count, type, off] = [a[1], a[2] | 0, a[3], a[4]], isz = TSZ[type] || 2;
      let idx, clientIdx = !elemBuf;
      if (clientIdx) idx = new Uint8Array(getBuf(), off, count * isz);
      if (anyClient()) {
        const src = clientIdx ? idx : (shadow.get(elemBuf) || new Uint8Array(0)).subarray(off, off + count * isz);
        uploadClient(maxIndex(src.slice(), type, count));
      }
      if (clientIdx) { if (!scratchIdx) scratchIdx = gl.createBuffer(); gl.bindBuffer(0x8893, scratchIdx); gl.bufferData(0x8893, idx, 0x88E0); }
      stats.draws++;
      if (instances === undefined) gl.drawElements(mode, count, type, clientIdx ? 0 : off); else gl.drawElementsInstanced(mode, count, type, clientIdx ? 0 : off, instances);
      if (clientIdx) gl.bindBuffer(0x8893, null);
    };
    const SP = {
      DrawBuffers: (a) => gl.drawBuffers(u32s(a[2], a[1])),
      DrawElementsInstanced: (a) => drawElems(a, a[5] | 0),
      DrawArraysInstanced: (a) => { if (anyClient()) uploadClient((a[2] | 0) + (a[3] | 0) - 1); stats.draws++; gl.drawArraysInstanced(a[1], a[2] | 0, a[3] | 0, a[4] | 0); },
      InvalidateFramebuffer: (a) => gl.invalidateFramebuffer(a[1], u32s(a[3], a[2])),
      DiscardFramebufferEXT: (a) => gl.invalidateFramebuffer(a[1], u32s(a[3], a[2]).map(extTarget)),
      RenderbufferStorage: (a) => { sized(a[3], a[4]); gl.renderbufferStorage(a[1], a[2], a[3], a[4]); },
      RenderbufferStorageMultisample: (a) => { sized(a[4], a[5]); gl.renderbufferStorageMultisample(a[1], samples(a[2]), a[3], a[4], a[5]); },
      RenderbufferStorageMultisampleAPPLE: (a) => { sized(a[4], a[5]); gl.renderbufferStorageMultisample(a[1], samples(a[2]), a[3], a[4], a[5]); },
      FramebufferTexture2D: (a) => { attached(a[1], a[2], null); gl.framebufferTexture2D(a[1], a[2], a[3], objs[a[4]] || null, a[5] | 0); },
      ResolveMultisampleFramebufferAPPLE: () => {   // READ_FRAMEBUFFER_APPLE -> DRAW_FRAMEBUFFER_APPLE, whole colour buffer
        const [w, h] = fbSize(0x8CA8); const sc = gl.isEnabled(0x0C11); if (sc) gl.disable(0x0C11);
        gl.blitFramebuffer(0, 0, w, h, 0, 0, w, h, 0x4000, 0x2600); if (sc) gl.enable(0x0C11);
      },
      // iOS has no window-system framebuffer: AIR's resolve and blit passes bind 0 for "the screen", which is
      // the framebuffer holding EAGL's drawable
      BindFramebuffer: (a) => gl.bindFramebuffer(a[1], a[2] ? objs[a[2]] : presentFB),
      FramebufferRenderbuffer: (a) => { const rb = a[4] ? objs[a[4]] : null; gl.framebufferRenderbuffer(a[1], a[2], a[3], rb); attached(a[1], a[2], rb); if (rb && rb === drawable && a[2] === 0x8CE0) presentFB = gl.getParameter(0x8CA6); },
      DrawArrays: (a) => { if (anyClient()) uploadClient((a[2] | 0) + (a[3] | 0) - 1); stats.draws++; gl.drawArrays(a[1], a[2] | 0, a[3] | 0); },
      DrawElements: (a) => drawElems(a),
      BindBuffer: (a) => { if (a[1] === 0x8892) arrayBuf = a[2]; else if (a[1] === 0x8893) elemBuf = a[2]; gl.bindBuffer(a[1], objs[a[2]] || null); },
      VertexAttribPointer: (a) => {
        const at = { size: a[2], type: a[3], norm: !!(a[4] & 255), stride: a[5] | 0, ptr: a[6], client: !arrayBuf };
        attrs[a[1]] = at; if (!at.client) gl.vertexAttribPointer(a[1], at.size, at.type, at.norm, at.stride, at.ptr);
      },
      EnableVertexAttribArray: (a) => { enabled.add(a[1]); gl.enableVertexAttribArray(a[1]); },
      DisableVertexAttribArray: (a) => { enabled.delete(a[1]); gl.disableVertexAttribArray(a[1]); },
      BufferData: (a) => {
        const src = a[3] ? new Uint8Array(getBuf(), a[3], a[2]) : null, data = src && a[1] === 0x8893 ? src.slice() : src;   // WebGL copies; a shadow must be ours
        if (a[1] === 0x8893 && elemBuf) shadow.set(elemBuf, data || new Uint8Array(a[2]));
        gl.bufferData(a[1], data || a[2], a[4]);
      },
      BufferSubData: (a) => {
        const data = new Uint8Array(getBuf(), a[4], a[3]);
        if (a[1] === 0x8893 && elemBuf) { const sh = shadow.get(elemBuf); if (sh) sh.set(data.subarray(0, Math.max(0, Math.min(data.length, sh.length - a[2]))), a[2]); }
        gl.bufferSubData(a[1], a[2], data);
      },
      DeleteBuffers: (a) => { for (let i = 0; i < a[1]; i++) { const id = new DataView(getBuf()).getUint32(a[2] + 4 * i, true); if (!id) continue; shadow.delete(id); if (arrayBuf === id) arrayBuf = 0; if (elemBuf === id) elemBuf = 0; if (objs[id]) { gl.deleteBuffer(objs[id]); objs[id] = null; } } },
    };
    function call(np, argp) {
      stats.calls++;
      const name = nameOf(np), h = SP[name];
      // glGetError: AIR asks after uploads and state changes only to log; each answer would stall on the GPU process
      // (5 % of a software-rendered frame), so it answers "no error" unless the page has ?glerrors
      if (name === 'GetError' && !glErrors) return 0;
      if (name === 'GetString') {   // an ES 3.0 device: AIR reads the major version from GL_VERSION (Stage3D's standard profiles need 3)
        const k = dv().getUint32(argp + 4, true);
        if (k === 0x1F02 || k === 0x8B8C) {
          if (!verStr[k]) { const b = new TextEncoder().encode((k === 0x1F02 ? 'OpenGL ES 3.0 (WebGL 2.0)' : 'OpenGL ES GLSL ES 3.00') + '\0'); const p = alloc(b.length); new Uint8Array(getBuf(), p, b.length).set(b); verStr[k] = p; }
          return verStr[k];
        }
      }
      if (stats.log && stats.log.length < 5000) { const D = dv(), n = (sigs[name]?.params.length || 0); const v = []; for (let i = 1; i <= n; i++) { const t = sigs[name].params[i - 1][0]; v.push(t === 'GLfloat' || t === 'GLclampf' ? +D.getFloat32(argp + 4 * i, true).toFixed(3) : D.getUint32(argp + 4 * i, true)); } stats.log.push(name + '(' + v.join(',') + ')'); }
      if (h) { const D = dv(), a = []; const n = (sigs[name]?.params.length || 0) + 1; for (let i = 0; i < n; i++) a.push(D.getUint32(argp + 4 * i, true)); const r = h(a); return r === undefined ? 0 : r >>> 0; }
      return es.call(name, argp);
    }
    function drawableStorage(w, h) {   // EAGLContext renderbufferStorage:fromDrawable:
      if (stats.log) stats.log.push(`EAGL.renderbufferStorage(${w},${h})`);
      drawable = gl.getParameter(0x8CA7); dw = w; dh = h;
      // a nil drawable (0x0) only releases the storage; the screen keeps the last presented frame, as on iOS
      if (canvas && w > 0 && h > 0 && (canvas.width !== w || canvas.height !== h)) { canvas.width = w; canvas.height = h; }
      sized(w, h); gl.renderbufferStorage(0x8D41, 0x8058, w, h);   // RGBA8
    }
    function present() {   // EAGLContext presentRenderbuffer: copy the drawable's framebuffer to the canvas
      if (stats.log) stats.log.push("EAGL.present");
      stats.presents++; stats.drawable = [dw, dh, !!drawable, !!presentFB]; stats.fb = () => presentFB;
      if (!presentFB) return;
      const rf = gl.getParameter(0x8CAA), df = gl.getParameter(0x8CA6), sc = gl.isEnabled(0x0C11);
      if (sc) gl.disable(0x0C11);
      gl.bindFramebuffer(0x8CA8, presentFB); gl.bindFramebuffer(0x8CA9, null);
      gl.blitFramebuffer(0, 0, dw, dh, 0, 0, dw, dh, 0x4000, 0x2600);
      gl.bindFramebuffer(0x8CA8, rf); gl.bindFramebuffer(0x8CA9, df);
      if (sc) gl.enable(0x0C11);
      if (glErrors) stats.presentErr = gl.getError();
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
