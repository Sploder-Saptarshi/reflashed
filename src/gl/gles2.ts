// @ts-nocheck
// Chromium-style GL_EXTENSIONS string (what PPB_OpenGLES2.GetString(GL_EXTENSIONS) returns inside Chrome),
// derived from the WebGL context
function glExtensions(gl) {
  const m = {
    OES_texture_float: 'GL_OES_texture_float',
    OES_texture_half_float: 'GL_OES_texture_half_float',
    OES_texture_float_linear: 'GL_OES_texture_float_linear',
    OES_texture_half_float_linear: 'GL_OES_texture_half_float_linear',
    OES_standard_derivatives: 'GL_OES_standard_derivatives',
    OES_element_index_uint: 'GL_OES_element_index_uint',
    OES_vertex_array_object: 'GL_OES_vertex_array_object',
    EXT_texture_filter_anisotropic: 'GL_EXT_texture_filter_anisotropic',
    ANGLE_instanced_arrays: 'GL_ANGLE_instanced_arrays',
    WEBGL_depth_texture: 'GL_OES_depth_texture GL_ANGLE_depth_texture',
    EXT_frag_depth: 'GL_EXT_frag_depth',
    EXT_blend_minmax: 'GL_EXT_blend_minmax',
    WEBGL_draw_buffers: 'GL_EXT_draw_buffers',
    EXT_shader_texture_lod: 'GL_EXT_shader_texture_lod',
    WEBGL_compressed_texture_s3tc:
      'GL_EXT_texture_compression_dxt1 GL_CHROMIUM_texture_compression_dxt3 GL_CHROMIUM_texture_compression_dxt5',
  };

  const out = [
    'GL_OES_packed_depth_stencil',
    'GL_OES_depth24',
    'GL_OES_rgb8_rgba8',
    'GL_EXT_texture_format_BGRA8888',
    'GL_EXT_read_format_bgra',
    'GL_CHROMIUM_map_sub',
    'GL_CHROMIUM_framebuffer_multisample',
    'GL_ANGLE_framebuffer_blit',
    'GL_ANGLE_framebuffer_multisample',
    'GL_EXT_occlusion_query_boolean',
    'GL_CHROMIUM_enable_feature',
    'GL_OES_get_program_binary',
  ];

  for (const e of gl.getSupportedExtensions() || []) {
    if (m[e]) {
      out.push(m[e]);
    }
  }

  return out.join(' ');
}

// PPB_OpenGLES2 -> WebGL dispatcher shared by the browser host (real WebGL context) and node
// (mock/recording gl). call(name, argp): argp points at the i386 stack args in wasm memory: arg0 =
// PP_Resource context, arg k = k-th GL parameter (floats are f32 bits).

export function makeGLES2(gl, getBuf, sigs, alloc) {
  const objs = [null];
  const locs = [null];

  let strCache = {};
  const dvf = () => new DataView(getBuf());

  const u8 = (p, n) => new Uint8Array(getBuf(), p, n);
  const f32 = (p, n) => new Float32Array(getBuf(), p, n);
  const i32 = (p, n) => new Int32Array(getBuf(), p, n);

  // threads build: some browsers mishandle SharedArrayBuffer-backed views in texImage2D/bufferData
  // (renderer crash, Session 35)
  const u8s = (p, n) => {
    const v = u8(p, n);
    return typeof SharedArrayBuffer !== 'undefined' && v.buffer instanceof SharedArrayBuffer ? v.slice() : v;
  };

  const objOf = (id) => (id ? objs[id] : null);

  // ASCII identifiers (was a TextDecoder per call)
  const cs = (p) => {
    const m = new Uint8Array(getBuf());
    let e = p;
    let r = '';
    while (m[e]) {
      r += String.fromCharCode(m[e]);
      e++;
    }

    return r;
  };

  const OBJARG = new Set(['program', 'shader', 'buffer', 'texture', 'framebuffer', 'renderbuffer']);

  const pixSize = (fmt, type, w, h) => {
    const ch = { 0x1906: 1, 0x1907: 3, 0x1908: 4, 0x1909: 1, 0x190a: 2 }[fmt] || 4;
    const bpp = { 0x1401: ch, 0x8033: 2, 0x8034: 2, 0x8363: 2, 0x1406: 4 * ch, 0x8d61: 2 * ch }[type] || ch;
    const al = 4;
    return ((w * bpp + al - 1) & ~(al - 1)) * h;
  };

  const gen = (n, p, mk) => {
    for (let i = 0; i < n; i++) {
      objs.push(mk());
      dvf().setUint32(p + 4 * i, objs.length - 1, true);
    }
  };

  const del = (n, p, rm) => {
    for (let i = 0; i < n; i++) {
      const id = dvf().getUint32(p + 4 * i, true);
      if (id && objs[id]) {
        rm(objs[id]);
        objs[id] = null;
      }
    }
  };

  const putStr = (s, p, max, lenp) => {
    const b = new TextEncoder().encode(s);
    const n = Math.min(b.length, Math.max(0, max - 1));
    u8(p, n + 1).set(b.subarray(0, n));
    u8(p, n + 1)[n] = 0;
    if (lenp) {
      dvf().setInt32(lenp, n, true);
    }
  };

  // perf (Session 38): the getError() drains after glGet* and the getParameter() in TexParameter* were
  // synchronous GPU round trips (14 % of main-thread time). Drain only the first time a pname is used
  // (to learn if it raises an error); track the 2D/cube texture bindings in JS instead of querying them.
  // &glerr=1 (pp.js) keeps checking every call.
  let maxAttribs = 0;
  const gcl = {};

  const drain = (k) => {
    if (gcl[k] === 1) {
      return;
    }

    gcl[k] = 1;
    while (gl.getError()) {}
  };

  const tbu = [];
  let au = 0; // per texture unit: [2D, cube] bindings
  const tbOf = (u) => tbu[u] || (tbu[u] = { 0xde1: null, 0x8513: null });
  // program object -> Map(name -> loc index): GetUniformLocation was 8000 sync calls per 20 s
  const ulc = new Map();

  const SP = {
    GenBuffers: (a) => gen(a[1], a[2], () => gl.createBuffer()),
    GenTextures: (a) => gen(a[1], a[2], () => gl.createTexture()),
    GenFramebuffers: (a) => gen(a[1], a[2], () => gl.createFramebuffer()),
    GenRenderbuffers: (a) => gen(a[1], a[2], () => gl.createRenderbuffer()),
    DeleteBuffers: (a) => del(a[1], a[2], (o) => gl.deleteBuffer(o)),
    DeleteTextures: (a) =>
      del(a[1], a[2], (o) => {
        for (const u of tbu) {
          if (u) {
            for (const t in u) {
              if (u[t] === o) {
                u[t] = null;
              }
            }
          }
        }

        gl.deleteTexture(o);
      }),
    BindTexture: (a) => {
      const o = objOf(a[2]);
      const tb = tbOf(au);

      if (a[1] in tb) {
        tb[a[1]] = o;
      }

      gl.bindTexture(a[1], o);
    },
    ActiveTexture: (a) => {
      au = (a[1] - 0x84c0) | 0;
      gl.activeTexture(a[1]);
    },
    DeleteFramebuffers: (a) => del(a[1], a[2], (o) => gl.deleteFramebuffer(o)),
    DeleteRenderbuffers: (a) => del(a[1], a[2], (o) => gl.deleteRenderbuffer(o)),
    CreateShader: (a) => {
      objs.push(gl.createShader(a[1]));
      return objs.length - 1;
    },
    CreateProgram: () => {
      objs.push(gl.createProgram());
      return objs.length - 1;
    },
    DeleteShader: (a) => {
      gl.deleteShader(objOf(a[1]));
    },
    DeleteProgram: (a) => {
      ulc.delete(objOf(a[1]));
      gl.deleteProgram(objOf(a[1]));
    },
    ShaderSource: (a) => {
      let s = '';
      const D = dvf();
      for (let i = 0; i < a[2]; i++) {
        const sp = D.getUint32(a[3] + 4 * i, true);
        const l = a[4] ? D.getInt32(a[4] + 4 * i, true) : -1;
        s += l >= 0 ? new TextDecoder().decode(u8(sp, l)) : cs(sp);
      }

      gl.shaderSource(objOf(a[1]), s);
    },
    GetShaderiv: (a) => {
      let v = gl.getShaderParameter(objOf(a[1]), a[2]);
      if (typeof v === 'boolean') {
        v = v ? 1 : 0;
      }

      dvf().setInt32(a[3], v | 0, true);
    },
    GetProgramiv: (a) => {
      let v = gl.getProgramParameter(objOf(a[1]), a[2]);
      if (typeof v === 'boolean') {
        v = v ? 1 : 0;
      }

      dvf().setInt32(a[3], v | 0, true);
    },
    GetShaderInfoLog: (a) => putStr(gl.getShaderInfoLog(objOf(a[1])) || '', a[4], a[2], a[3]),
    GetProgramInfoLog: (a) => putStr(gl.getProgramInfoLog(objOf(a[1])) || '', a[4], a[2], a[3]),
    GetAttribLocation: (a) => gl.getAttribLocation(objOf(a[1]), cs(a[2])),
    BindAttribLocation: (a) => gl.bindAttribLocation(objOf(a[1]), a[2], cs(a[3])),
    GetUniformLocation: (a) => {
      const po = objOf(a[1]);
      let m = ulc.get(po);
      if (!m) {
        ulc.set(po, (m = new Map()));
      }

      const nm = cs(a[2]);
      let r = m.get(nm);
      if (r === undefined) {
        const l = gl.getUniformLocation(po, nm);
        if (!l) {
          r = -1;
        } else {
          locs.push(l);
          r = locs.length - 1;
        }

        m.set(nm, r);
      }

      return r;
    },
    LinkProgram: (a) => {
      ulc.delete(objOf(a[1]));
      gl.linkProgram(objOf(a[1]));
    },
    GetActiveAttrib: (a) => {
      const r = gl.getActiveAttrib(objOf(a[1]), a[2]);
      if (!r) {
        return;
      }

      putStr(r.name, a[6], a[3], a[4]);
      dvf().setInt32(a[5], r.size, true);
      dvf().setUint32(a[5] + 0, r.size, true);
    },
    GetActiveUniform: (a) => {
      const r = gl.getActiveUniform(objOf(a[1]), a[2]);
      if (!r) {
        return;
      }

      putStr(r.name, a[7], a[3], a[4]);
      dvf().setInt32(a[5], r.size, true);
      dvf().setUint32(a[6], r.type, true);
    },
    BufferData: (a) => gl.bufferData(a[1], a[3] ? u8s(a[3], a[2]) : a[2], a[4]),
    BufferSubData: (a) => gl.bufferSubData(a[1], a[2], u8s(a[4], a[3])),
    TexImage2D: (a) =>
      gl.texImage2D(
        a[1],
        a[2],
        a[3],
        a[4],
        a[5],
        a[6],
        a[7],
        a[8],
        a[9] ? u8s(a[9], pixSize(a[7], a[8], a[4], a[5])) : null,
      ),
    TexSubImage2D: (a) =>
      gl.texSubImage2D(
        a[1],
        a[2],
        a[3],
        a[4],
        a[5],
        a[6],
        a[7],
        a[8],
        u8s(a[9], pixSize(a[7], a[8], a[5], a[6])),
      ),
    CompressedTexImage2D: (a) => gl.compressedTexImage2D(a[1], a[2], a[3], a[4], a[5], a[6], u8(a[8], a[7])),
    VertexAttribPointer: (a) => gl.vertexAttribPointer(a[1], a[2], a[3], !!(a[4] & 255), a[5], a[6]),
    DrawElements: (a) => gl.drawElements(a[1], a[2], a[3], a[4]),
    ReadPixels: (a) => {
      const d = u8(a[7], pixSize(a[5], a[6], a[3], a[4]));
      if (a[5] !== 0x80e1) {
        gl.readPixels(a[1], a[2], a[3], a[4], a[5], a[6], d);
        return;
      }

      // GL_BGRA (iOS's GL_EXT_read_format_bgra; BitmapData from Context3D): WebGL reads RGBA only, so
      // swap red and blue
      gl.readPixels(a[1], a[2], a[3], a[4], gl.RGBA, gl.UNSIGNED_BYTE, d);
      for (let i = 0; i < d.length; i += 4) {
        const r = d[i];
        d[i] = d[i + 2];
        d[i + 2] = r;
      }
    },
    GetError: () => gl.getError(),
    GetString: (a) => {
      const k = a[1];
      if (!strCache[k]) {
        const s = new TextEncoder().encode(
          (k === 0x1f03
            ? glExtensions(gl)
            : k === 0x1f02
              ? 'OpenGL ES 2.0 (WebGL 1.0)'
              : k === 0x8b8c
                ? 'OpenGL ES GLSL ES 1.00'
                : gl.getParameter(k) || '') + '\0',
        );

        const p = alloc(s.length);
        u8(p, s.length).set(s);
        strCache[k] = p;
      }

      return strCache[k];
    },
    GetIntegerv: (a) => {
      // Stage3D asks at every draw
      if (a[1] === 0x8869) {
        dvf().setInt32(a[2], maxAttribs || (maxAttribs = gl.getParameter(0x8869)), true);
        return;
      }

      const r = ((a) => {
        const v = gl.getParameter(a[1]);
        const D = dvf();
        if (v && v.length !== undefined) {
          for (let i = 0; i < v.length; i++) {
            D.setInt32(a[2] + 4 * i, v[i] | 0, true);
          }
        } else {
          D.setInt32(a[2], typeof v === 'boolean' ? +v : v | 0, true);
        }
      })(a);

      drain(a[1]);
      return r;
    },
    GetFloatv: (a) => {
      const r = ((a) => {
        const v = gl.getParameter(a[1]);
        const D = dvf();
        if (v && v.length !== undefined) {
          for (let i = 0; i < v.length; i++) {
            D.setFloat32(a[2] + 4 * i, v[i], true);
          }
        } else {
          D.setFloat32(a[2], +v || 0, true);
        }
      })(a);

      drain(a[1]);
      return r;
    },
    GetBooleanv: (a) => {
      const r = ((a) => {
        u8(a[2], 1)[0] = gl.getParameter(a[1]) ? 1 : 0;
      })(a);

      drain(a[1]);
      return r;
    },
    GetBufferParameteriv: (a) => dvf().setInt32(a[3], gl.getBufferParameter(a[1], a[2]) | 0, true),
    GetRenderbufferParameteriv: (a) =>
      dvf().setInt32(a[3], gl.getRenderbufferParameter(a[1], a[2]) | 0, true),
    GetFramebufferAttachmentParameteriv: (a) => {
      const v = gl.getFramebufferAttachmentParameter(a[1], a[2], a[3]);
      dvf().setInt32(a[4], v && v !== true ? (objs.indexOf(v) > 0 ? objs.indexOf(v) : v | 0) : +v || 0, true);
    },
    // WebGL has no default (name 0) texture: Flash sets parameters while texture 0 is bound; skip those
    // (they only raise INVALID_OPERATION)
    TexParameteri: (a) => {
      if (a[2] >= 0x2800 && a[2] <= 0x2803 && (a[1] === 0x8513 ? tbOf(au)[0x8513] : tbOf(au)[0xde1])) {
        gl.texParameteri(a[1], a[2], a[3]);
      }
    },
    TexParameterf: (a) => {
      if (a[2] >= 0x2800 && a[2] <= 0x2803 && (a[1] === 0x8513 ? tbOf(au)[0x8513] : tbOf(au)[0xde1])) {
        gl.texParameterf(a[1], a[2], a[3]);
      }
    },
    GetTexParameteriv: (a) => dvf().setInt32(a[3], gl.getTexParameter(a[1], a[2]) | 0, true),
    GetShaderPrecisionFormat: (a) => {
      const r = gl.getShaderPrecisionFormat(a[1], a[2]) || { rangeMin: 0, rangeMax: 0, precision: 0 };
      const D = dvf();
      D.setInt32(a[3], r.rangeMin, true);
      D.setInt32(a[3] + 4, r.rangeMax, true);
      D.setInt32(a[4], r.precision, true);
    },
    GetAttachedShaders: () => 0,
    Flush: () => gl.flush(),
    Finish: () => gl.finish(),
    IsEnabled: (a) => +gl.isEnabled(a[1]),
  };

  for (const n of ['Uniform1fv', 'Uniform2fv', 'Uniform3fv', 'Uniform4fv']) {
    const k = +n[7];
    SP[n] = (a) => gl['uniform' + k + 'fv'](locs[a[1]], f32(a[3], a[2] * k));
  }

  for (const n of ['Uniform1iv', 'Uniform2iv', 'Uniform3iv', 'Uniform4iv']) {
    const k = +n[7];
    SP[n] = (a) => gl['uniform' + k + 'iv'](locs[a[1]], i32(a[3], a[2] * k));
  }

  for (const k of [2, 3, 4]) {
    SP['UniformMatrix' + k + 'fv'] = (a) =>
      gl['uniformMatrix' + k + 'fv'](locs[a[1]], !!(a[3] & 255), f32(a[4], a[2] * k * k));
  }

  for (const k of [1, 2, 3, 4]) {
    SP['VertexAttrib' + k + 'fv'] = (a) => gl['vertexAttrib' + k + 'fv'](a[1], f32(a[2], k));
  }

  // fix scalar uniforms with correct arg decoding
  for (const n of [
    'Uniform1f',
    'Uniform2f',
    'Uniform3f',
    'Uniform4f',
    'Uniform1i',
    'Uniform2i',
    'Uniform3i',
    'Uniform4i',
  ]) {
    const k = +n[7];
    const isf = n.endsWith('f');

    SP[n] = (a, f) =>
      gl[n[0].toLowerCase() + n.slice(1)](
        locs[a[1]],
        ...Array.from({ length: k }, (_, i) => (isf ? f[2 + i] : a[2 + i])),
      );
  }

  const sigOf = (name) => sigs[name];

  function call(name, argp) {
    const s = sigOf(name);
    if (!s) {
      return 0;
    }

    const D = dvf();
    const np = s.params.length + 1;
    const a = new Array(np);
    const f = new Array(np);

    for (let i = 0; i < np; i++) {
      a[i] = D.getUint32(argp + 4 * i, true);
      f[i] = D.getFloat32(argp + 4 * i, true);
    }

    if (SP[name]) {
      const r = SP[name](a, f);
      return r === undefined ? 0 : r >>> 0;
    }

    const args = s.params.map((p, i) => {
      const t = p[0];
      const v = a[i + 1];

      if (t === 'GLfloat' || t === 'GLclampf') {
        return f[i + 1];
      }

      if (OBJARG.has(p[1]) && t === 'GLuint') {
        return objOf(v);
      }

      if (t === 'GLboolean') {
        return !!(v & 255);
      }

      if (t === 'GLint' || t === 'GLsizei') {
        return v | 0;
      }

      if (t.includes('*')) {
        throw new Error('unhandled pointer arg in ' + name);
      }

      return v;
    });

    const fn = gl[name[0].toLowerCase() + name.slice(1)];
    if (!fn) {
      return 0;
    }

    let r = fn.apply(gl, args);
    if (typeof r === 'boolean') {
      r = +r;
    }

    return typeof r === 'number' ? r >>> 0 : 0;
  }

  return { call, objs };
}
