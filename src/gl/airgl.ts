// @ts-nocheck
// OpenGL ES for the AIR player on a WebGL2 context: web/gles2.js handles the ES2 calls (the same
// dispatcher as the Flash 32 build); this adds the ES3 / Apple multisample entry points AIR's iOS renderer
// uses, and EAGL's drawable, an RGBA8 renderbuffer that presentRenderbuffer: copies to the canvas.
// makeAIRGL(gl, getBuf, sigs, alloc, canvas) -> { call(namePtr, argp), drawable(w, h),
// present(), stats }

import { makeGLES2 } from './gles2';

export function makeAIRGL(gl, getBuf, sigs, alloc, canvas) {
  const es = makeGLES2(gl, getBuf, sigs, alloc);
  const objs = es.objs;

  const dv = () => new DataView(getBuf());
  const u32s = (p, n) => Array.from(new Uint32Array(getBuf(), p, n));
  const names = new Map();

  const nameOf = (p) => {
    let n = names.get(p);
    if (!n) {
      const m = new Uint8Array(getBuf());
      let e = p;
      let s = '';
      while (m[e]) {
        s += String.fromCharCode(m[e++]);
      }

      names.set(p, (n = s));
    }

    return n;
  };

  let drawable = null;
  let presentFB = null;
  let dw = 0;
  let dh = 0;

  const stats = { calls: 0, draws: 0, presents: 0, getErrors: 0 };
  const verStr = {};

  const glErrors = typeof location !== 'undefined' && /[?&]glerrors\b/.test(location.search);
  // glGetError is a synchronous round trip to the GPU process (a stall each time): counted in
  // stats.getErrors
  if (gl.getError && !gl.__counted) {
    const ge = gl.getError.bind(gl);
    gl.getError = () => {
      stats.getErrors++;
      return ge();
    };

    gl.__counted = true;
  }

  // GL_COLOR/DEPTH/STENCIL_EXT
  const extTarget = (a) => (a === 0x1800 ? 0x8ce0 : a === 0x1801 ? 0x8d00 : a === 0x1802 ? 0x8d20 : a);

  // sizes of renderbuffers and what is attached for colour, noted as they are set: asking WebGL for them
  // waits for the GPU
  const rbSize = new WeakMap();
  const fbColor = new WeakMap();
  const fbOf = (target) => gl.getParameter(target === 0x8ca8 ? 0x8caa : 0x8ca6);

  const sized = (w, h) => {
    const rb = gl.getParameter(0x8ca7);
    if (rb) {
      rbSize.set(rb, [w, h]);
    }
  };

  const attached = (target, att, rb) => {
    const fb = att === 0x8ce0 && fbOf(target);
    if (fb) {
      fbColor.set(fb, rb);
    }
  };

  // of its colour renderbuffer
  const fbSize = (target) => {
    const fb = fbOf(target);
    const rb = fb && fbColor.get(fb);

    return (rb && rbSize.get(rb)) || [dw, dh];
  };

  const samples = (n) => Math.min(n, gl.getParameter(0x8d57) || 0);
  // ---- client-side arrays: ES2 lets vertex attributes and indices point at ordinary memory, WebGL does
  // not.
  // Such attributes are recorded and copied into scratch buffers at each draw; element buffers keep a
  // shadow copy so the highest index a draw uses is known.
  let arrayBuf = 0;
  let elemBuf = 0;

  // shadow: element buffer id -> bytes
  const attrs = [];
  const enabled = new Set();
  const scratch = [];
  const shadow = new Map();

  let scratchIdx = null;

  const TSZ = {
    0x1400: 1,
    0x1401: 1,
    0x1402: 2,
    0x1403: 2,
    0x1404: 4,
    0x1405: 4,
    0x1406: 4,
    0x140b: 2,
    0x8d61: 2,
    0x140c: 4,
  };

  const maxIndex = (bytes, type, count) => {
    const v =
      type === 0x1405
        ? new Uint32Array(bytes.buffer, bytes.byteOffset, count)
        : type === 0x1403
          ? new Uint16Array(bytes.buffer, bytes.byteOffset, count)
          : bytes.subarray(0, count);

    let m = 0;
    for (let i = 0; i < v.length; i++) {
      if (v[i] > m) {
        m = v[i];
      }
    }

    return m;
  };

  const uploadClient = (lastVertex) => {
    // copy each enabled client attribute's vertices 0..lastVertex
    let any = false;
    for (const i of enabled) {
      const a = attrs[i];
      if (!a || !a.client) {
        continue;
      }

      const esz = a.size * (TSZ[a.type] || 4);
      const st = a.stride || esz;
      const n = lastVertex * st + esz;

      const sb = scratch[i] || (scratch[i] = gl.createBuffer());
      gl.bindBuffer(0x8892, sb);
      // STREAM_DRAW
      gl.bufferData(0x8892, new Uint8Array(getBuf(), a.ptr, n), 0x88e0);
      gl.vertexAttribPointer(i, a.size, a.type, a.norm, st, 0);
      any = true;
    }

    if (any) {
      gl.bindBuffer(0x8892, objs[arrayBuf] || null);
    }

    return any;
  };

  const anyClient = () => {
    for (const i of enabled) {
      if (attrs[i] && attrs[i].client) {
        return true;
      }
    }

    return false;
  };

  const drawElems = (a, instances) => {
    const [mode, count, type, off] = [a[1], a[2] | 0, a[3], a[4]];
    const isz = TSZ[type] || 2;

    let idx;
    let clientIdx = !elemBuf;
    if (clientIdx) {
      idx = new Uint8Array(getBuf(), off, count * isz);
    }

    if (anyClient()) {
      const src = clientIdx
        ? idx
        : (shadow.get(elemBuf) || new Uint8Array(0)).subarray(off, off + count * isz);

      uploadClient(maxIndex(src.slice(), type, count));
    }

    if (clientIdx) {
      if (!scratchIdx) {
        scratchIdx = gl.createBuffer();
      }

      gl.bindBuffer(0x8893, scratchIdx);
      gl.bufferData(0x8893, idx, 0x88e0);
    }

    stats.draws++;
    if (instances === undefined) {
      gl.drawElements(mode, count, type, clientIdx ? 0 : off);
    } else {
      gl.drawElementsInstanced(mode, count, type, clientIdx ? 0 : off, instances);
    }

    if (clientIdx) {
      gl.bindBuffer(0x8893, null);
    }
  };

  const SP = {
    DrawBuffers: (a) => gl.drawBuffers(u32s(a[2], a[1])),
    DrawElementsInstanced: (a) => drawElems(a, a[5] | 0),
    DrawArraysInstanced: (a) => {
      if (anyClient()) {
        uploadClient((a[2] | 0) + (a[3] | 0) - 1);
      }

      stats.draws++;
      gl.drawArraysInstanced(a[1], a[2] | 0, a[3] | 0, a[4] | 0);
    },
    InvalidateFramebuffer: (a) => gl.invalidateFramebuffer(a[1], u32s(a[3], a[2])),
    DiscardFramebufferEXT: (a) => gl.invalidateFramebuffer(a[1], u32s(a[3], a[2]).map(extTarget)),
    RenderbufferStorage: (a) => {
      sized(a[3], a[4]);
      gl.renderbufferStorage(a[1], a[2], a[3], a[4]);
    },
    RenderbufferStorageMultisample: (a) => {
      sized(a[4], a[5]);
      gl.renderbufferStorageMultisample(a[1], samples(a[2]), a[3], a[4], a[5]);
    },
    RenderbufferStorageMultisampleAPPLE: (a) => {
      sized(a[4], a[5]);
      gl.renderbufferStorageMultisample(a[1], samples(a[2]), a[3], a[4], a[5]);
    },
    FramebufferTexture2D: (a) => {
      attached(a[1], a[2], null);
      gl.framebufferTexture2D(a[1], a[2], a[3], objs[a[4]] || null, a[5] | 0);
    },
    ResolveMultisampleFramebufferAPPLE: () => {
      // READ_FRAMEBUFFER_APPLE -> DRAW_FRAMEBUFFER_APPLE, whole colour buffer
      const [w, h] = fbSize(0x8ca8);
      const sc = gl.isEnabled(0x0c11);
      if (sc) {
        gl.disable(0x0c11);
      }

      gl.blitFramebuffer(0, 0, w, h, 0, 0, w, h, 0x4000, 0x2600);
      if (sc) {
        gl.enable(0x0c11);
      }
    },
    // iOS has no window-system framebuffer: AIR's resolve and blit passes bind 0 for "the screen", which
    // is the framebuffer holding EAGL's drawable
    BindFramebuffer: (a) => gl.bindFramebuffer(a[1], a[2] ? objs[a[2]] : presentFB),
    FramebufferRenderbuffer: (a) => {
      const rb = a[4] ? objs[a[4]] : null;
      gl.framebufferRenderbuffer(a[1], a[2], a[3], rb);
      attached(a[1], a[2], rb);
      if (rb && rb === drawable && a[2] === 0x8ce0) {
        presentFB = gl.getParameter(0x8ca6);
      }
    },
    DrawArrays: (a) => {
      if (anyClient()) {
        uploadClient((a[2] | 0) + (a[3] | 0) - 1);
      }

      stats.draws++;
      gl.drawArrays(a[1], a[2] | 0, a[3] | 0);
    },
    DrawElements: (a) => drawElems(a),
    BindBuffer: (a) => {
      if (a[1] === 0x8892) {
        arrayBuf = a[2];
      } else if (a[1] === 0x8893) {
        elemBuf = a[2];
      }

      gl.bindBuffer(a[1], objs[a[2]] || null);
    },
    VertexAttribPointer: (a) => {
      const at = {
        size: a[2],
        type: a[3],
        norm: !!(a[4] & 255),
        stride: a[5] | 0,
        ptr: a[6],
        client: !arrayBuf,
      };

      attrs[a[1]] = at;
      if (!at.client) {
        gl.vertexAttribPointer(a[1], at.size, at.type, at.norm, at.stride, at.ptr);
      }
    },
    EnableVertexAttribArray: (a) => {
      enabled.add(a[1]);
      gl.enableVertexAttribArray(a[1]);
    },
    DisableVertexAttribArray: (a) => {
      enabled.delete(a[1]);
      gl.disableVertexAttribArray(a[1]);
    },
    BufferData: (a) => {
      // WebGL copies; a shadow must be ours
      const src = a[3] ? new Uint8Array(getBuf(), a[3], a[2]) : null;
      const data = src && a[1] === 0x8893 ? src.slice() : src;

      if (a[1] === 0x8893 && elemBuf) {
        shadow.set(elemBuf, data || new Uint8Array(a[2]));
      }

      gl.bufferData(a[1], data || a[2], a[4]);
    },
    BufferSubData: (a) => {
      const data = new Uint8Array(getBuf(), a[4], a[3]);
      if (a[1] === 0x8893 && elemBuf) {
        const sh = shadow.get(elemBuf);
        if (sh) {
          sh.set(data.subarray(0, Math.max(0, Math.min(data.length, sh.length - a[2]))), a[2]);
        }
      }

      gl.bufferSubData(a[1], a[2], data);
    },
    DeleteBuffers: (a) => {
      for (let i = 0; i < a[1]; i++) {
        const id = new DataView(getBuf()).getUint32(a[2] + 4 * i, true);
        if (!id) {
          continue;
        }

        shadow.delete(id);
        if (arrayBuf === id) {
          arrayBuf = 0;
        }

        if (elemBuf === id) {
          elemBuf = 0;
        }

        if (objs[id]) {
          gl.deleteBuffer(objs[id]);
          objs[id] = null;
        }
      }
    },
  };

  function call(np, argp) {
    stats.calls++;

    const name = nameOf(np);
    const h = SP[name];

    // glGetError: AIR asks after uploads and state changes only to log; each answer would stall on the
    // GPU process (5 % of a software-rendered frame), so it answers "no error" unless the page has
    // ?glerrors
    if (name === 'GetError' && !glErrors) {
      return 0;
    }

    if (name === 'GetString') {
      // an ES 3.0 device: AIR reads the major version from GL_VERSION (Stage3D's standard profiles need
      // 3)
      const k = dv().getUint32(argp + 4, true);
      if (k === 0x1f02 || k === 0x8b8c) {
        if (!verStr[k]) {
          const b = new TextEncoder().encode(
            (k === 0x1f02 ? 'OpenGL ES 3.0 (WebGL 2.0)' : 'OpenGL ES GLSL ES 3.00') + '\0',
          );

          const p = alloc(b.length);
          new Uint8Array(getBuf(), p, b.length).set(b);
          verStr[k] = p;
        }

        return verStr[k];
      }
    }

    if (stats.log && stats.log.length < 5000) {
      const D = dv();
      const n = sigs[name]?.params.length || 0;

      const v = [];
      for (let i = 1; i <= n; i++) {
        const t = sigs[name].params[i - 1][0];
        v.push(
          t === 'GLfloat' || t === 'GLclampf'
            ? +D.getFloat32(argp + 4 * i, true).toFixed(3)
            : D.getUint32(argp + 4 * i, true),
        );
      }

      stats.log.push(name + '(' + v.join(',') + ')');
    }

    if (h) {
      const D = dv();
      const a = [];

      const n = (sigs[name]?.params.length || 0) + 1;
      for (let i = 0; i < n; i++) {
        a.push(D.getUint32(argp + 4 * i, true));
      }

      const r = h(a);
      return r === undefined ? 0 : r >>> 0;
    }

    return es.call(name, argp);
  }

  function drawableStorage(w, h) {
    // EAGLContext renderbufferStorage:fromDrawable:
    if (stats.log) {
      stats.log.push(`EAGL.renderbufferStorage(${w},${h})`);
    }

    drawable = gl.getParameter(0x8ca7);
    dw = w;
    dh = h;
    // a nil drawable (0x0) only releases the storage; the screen keeps the last presented frame, as on
    // iOS
    if (canvas && w > 0 && h > 0 && (canvas.width !== w || canvas.height !== h)) {
      canvas.width = w;
      canvas.height = h;
    }

    sized(w, h);
    gl.renderbufferStorage(0x8d41, 0x8058, w, h); // RGBA8
  }

  function present() {
    // EAGLContext presentRenderbuffer: copy the drawable's framebuffer to the canvas
    if (stats.log) {
      stats.log.push('EAGL.present');
    }

    stats.presents++;
    stats.drawable = [dw, dh, !!drawable, !!presentFB];
    stats.fb = () => presentFB;
    if (!presentFB) {
      return;
    }

    const rf = gl.getParameter(0x8caa);
    const df = gl.getParameter(0x8ca6);
    const sc = gl.isEnabled(0x0c11);

    if (sc) {
      gl.disable(0x0c11);
    }

    gl.bindFramebuffer(0x8ca8, presentFB);
    gl.bindFramebuffer(0x8ca9, null);
    gl.blitFramebuffer(0, 0, dw, dh, 0, 0, dw, dh, 0x4000, 0x2600);
    gl.bindFramebuffer(0x8ca8, rf);
    gl.bindFramebuffer(0x8ca9, df);
    if (sc) {
      gl.enable(0x0c11);
    }

    if (glErrors) {
      stats.presentErr = gl.getError();
    }
  }

  return { call, drawable: drawableStorage, present, stats };
}
