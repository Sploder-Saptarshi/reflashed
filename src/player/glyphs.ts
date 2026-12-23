// @ts-nocheck
// airglyphs.js: draws TrueType glyphs into a CoreGraphics bitmap context for the AIR player
// (objc/fw/CoreGraphics.m CGContextShowGlyphs* -> host_glyphs). AIR's classic text engine (CTEDevice) lays
// device text out itself from the font's tables (CGFontCopyTableForTag) and hands Quartz glyph ids and
// positions; this reads the outlines from the same tables ('head', 'loca', 'glyf', composite glyphs
// included), fills them with a 2D canvas and blends the result into the context's pixels (RGBA,
// premultiplied, first row at the top). makeGlyphs(fontTables) -> { draw(mem, font, size, glyphs[], xy[],
// m[4], rgba[4], px, w, h, stride) } or null without a 2D canvas

const TAG = (s) =>
  ((s.charCodeAt(0) << 24) | (s.charCodeAt(1) << 16) | (s.charCodeAt(2) << 8) | s.charCodeAt(3)) >>> 0;

const HEAD = TAG('head');
const LOCA = TAG('loca');
const GLYF = TAG('glyf');

export function makeGlyphs(fontTables) {
  const mk = (w, h) =>
    typeof OffscreenCanvas !== 'undefined'
      ? new OffscreenCanvas(w, h)
      : typeof document !== 'undefined'
        ? Object.assign(document.createElement('canvas'), { width: w, height: h })
        : null;

  let cv = mk(64, 64);
  if (!cv) {
    return null;
  }

  let cx = cv.getContext('2d', { willReadFrequently: true });
  const fonts = new Map(); // table map -> { upem, glyph(gid) -> Path2D | null }

  function font(t) {
    let f = fonts.get(t);
    if (f) {
      return f;
    }

    const head = t.get(HEAD);
    const loca = t.get(LOCA);
    const glyf = t.get(GLYF);

    if (!head || !loca || !glyf) {
      fonts.set(t, null);
      return null;
    }

    const hd = new DataView(head.buffer, head.byteOffset, head.byteLength);
    const ld = new DataView(loca.buffer, loca.byteOffset, loca.byteLength);
    const gd = new DataView(glyf.buffer, glyf.byteOffset, glyf.byteLength);

    const upem = hd.getUint16(18);
    const long = hd.getInt16(50) !== 0;
    const nLoca = long ? loca.byteLength >> 2 : loca.byteLength >> 1;

    const off = (g) => (long ? ld.getUint32(g * 4) : ld.getUint16(g * 2) * 2);

    // a glyph's contours: arrays of [x, y, onCurve] in font units (composites flattened with their
    // transforms)
    function contours(g, depth) {
      if (g < 0 || g + 1 >= nLoca || depth > 8) {
        return [];
      }

      const o = off(g);
      const e = off(g + 1);

      if (e <= o || o + 10 > gd.byteLength) {
        return [];
      }

      const nc = gd.getInt16(o);
      let p = o + 10;
      if (nc >= 0) {
        const ends = [];
        for (let i = 0; i < nc; i++, p += 2) {
          ends.push(gd.getUint16(p));
        }

        const n = nc ? ends[nc - 1] + 1 : 0;
        p += 2 + gd.getUint16(p);
        const fl = new Uint8Array(n);
        for (let i = 0; i < n;) {
          const f = gd.getUint8(p++);
          fl[i++] = f;
          if (f & 8) {
            let r = gd.getUint8(p++);
            while (r-- > 0 && i < n) {
              fl[i++] = f;
            }
          }
        }

        const xs = new Int32Array(n);
        const ys = new Int32Array(n);

        let v = 0;
        for (let i = 0; i < n; i++) {
          const f = fl[i];
          if (f & 2) {
            const d = gd.getUint8(p++);
            v += f & 16 ? d : -d;
          } else if (!(f & 16)) {
            v += gd.getInt16(p);
            p += 2;
          }

          xs[i] = v;
        }

        v = 0;
        for (let i = 0; i < n; i++) {
          const f = fl[i];
          if (f & 4) {
            const d = gd.getUint8(p++);
            v += f & 32 ? d : -d;
          } else if (!(f & 32)) {
            v += gd.getInt16(p);
            p += 2;
          }

          ys[i] = v;
        }

        const out = [];
        let s = 0;
        for (const en of ends) {
          const c = [];
          for (let i = s; i <= en; i++) {
            c.push([xs[i], ys[i], fl[i] & 1]);
          }

          out.push(c);
          s = en + 1;
        }

        return out;
      }

      const out = [];
      let flags;
      do {
        flags = gd.getUint16(p);
        const sub = gd.getUint16(p + 2);
        p += 4;
        let dx;
        let dy;
        if (flags & 1) {
          dx = gd.getInt16(p);
          dy = gd.getInt16(p + 2);
          p += 4;
        } else {
          dx = gd.getInt8(p);
          dy = gd.getInt8(p + 1);
          p += 2;
        }

        // point matching: not used by these fonts' composites
        if (!(flags & 2)) {
          dx = 0;
          dy = 0;
        }

        let a = 1;
        let b = 0;
        let c = 0;
        let d = 1;

        const f2 = () => {
          const r = gd.getInt16(p) / 16384;
          p += 2;
          return r;
        };

        if (flags & 8) {
          a = d = f2();
        } else if (flags & 0x40) {
          a = f2();
          d = f2();
        } else if (flags & 0x80) {
          a = f2();
          b = f2();
          c = f2();
          d = f2();
        }

        for (const ct of contours(sub, depth + 1)) {
          out.push(ct.map(([x, y, on]) => [a * x + c * y + dx, b * x + d * y + dy, on]));
        }
      } while (flags & 0x20);

      return out;
    }

    const cache = new Map();

    const glyph = (g) => {
      if (cache.has(g)) {
        return cache.get(g);
      }

      let path = null;
      const cs = contours(g, 0);
      if (cs.length) {
        path = new Path2D();
        for (const c of cs) {
          const n = c.length;
          if (!n) {
            continue;
          }

          // start on an on-curve point (or the midpoint of two off-curve ones)
          let k = c.findIndex((q) => q[2]);
          let st;
          if (k < 0) {
            st = [(c[0][0] + c[n - 1][0]) / 2, (c[0][1] + c[n - 1][1]) / 2];
            k = 0;
          } else {
            st = c[k];
            k = k + 1;
          }

          path.moveTo(st[0], st[1]);
          let ctrl = null;
          for (let j = 0; j < n; j++) {
            const q = c[(k + j) % n];
            if (q[2]) {
              if (ctrl) {
                path.quadraticCurveTo(ctrl[0], ctrl[1], q[0], q[1]);
                ctrl = null;
              } else {
                path.lineTo(q[0], q[1]);
              }
            } else {
              if (ctrl) {
                const mx = (ctrl[0] + q[0]) / 2;
                const my = (ctrl[1] + q[1]) / 2;

                path.quadraticCurveTo(ctrl[0], ctrl[1], mx, my);
              }

              ctrl = q;
            }
          }

          if (ctrl) {
            path.quadraticCurveTo(ctrl[0], ctrl[1], st[0], st[1]);
          }

          path.closePath();
        }
      }

      cache.set(g, path);
      return path;
    };

    f = { upem, glyph };
    fonts.set(t, f);
    return f;
  }

  // Coverage of small glyphs is kept: per font, size and matrix a map from glyph and position within the
  // pixel (1/4096) to { x, y, w, h, a } (its box from the pixel of the origin, and the alpha bytes). A
  // text that is drawn again costs only the blend.
  const kept = new Map();
  let keptBytes = 0;
  let run = new Uint8Array(0);

  function coverage(f, name, size, glyphs, xy, m, r) {
    const id = name + '|' + size + '|' + m[0] + '|' + m[1] + '|' + m[2] + '|' + m[3];
    if (keptBytes > 6e6) {
      kept.clear();
      keptBytes = 0;
    }

    let k = kept.get(id);
    if (!k) {
      kept.set(id, (k = new Map()));
    }

    const n = glyphs.length;
    const out = new Array(n);
    const miss = [];
    const [a, b, c, d] = m;
    const s = size / f.upem;

    for (let i = 0; i < n; i++) {
      const x = xy[2 * i];
      const y = xy[2 * i + 1];
      const fx = Math.floor((x - Math.floor(x)) * 4096);
      const fy = Math.floor((y - Math.floor(y)) * 4096);
      const key = (glyphs[i] * 4096 + fx) * 4096 + fy;

      let e = k.get(key);
      if (!e) {
        k.set(
          key,
          (e = {
            x: 0,
            y: 0,
            w: 0,
            h: 0,
            a: null,
            g: glyphs[i],
            fx: x - Math.floor(x),
            fy: y - Math.floor(y),
          }),
        );
        miss.push(e);
      }

      out[i] = e;
    }

    const R = Math.ceil(r) + 1;
    const C = 2 * R;
    const per = Math.max(1, Math.floor(1024 / C));

    for (let at = 0; at < miss.length; at += per * 8) {
      const part = miss.slice(at, at + per * 8);
      const W = Math.min(part.length, per) * C;
      const H = Math.ceil(part.length / per) * C;

      if (cv.width < W || cv.height < H) {
        cv = mk(Math.max(W, cv.width), Math.max(H, cv.height));
        cx = cv.getContext('2d', { willReadFrequently: true });
      }

      cx.setTransform(1, 0, 0, 1, 0, 0);
      cx.clearRect(0, 0, W, H);
      cx.fillStyle = '#fff';
      part.forEach((e, i) => {
        const p = f.glyph(e.g);
        if (p) {
          cx.setTransform(
            a * s,
            -b * s,
            c * s,
            -d * s,
            (i % per) * C + R + e.fx,
            Math.floor(i / per) * C + R + e.fy,
          );
          cx.fill(p, 'nonzero');
        }
      });
      const im = cx.getImageData(0, 0, W, H).data;
      part.forEach((e, i) => {
        const ox = (i % per) * C;
        const oy = Math.floor(i / per) * C;

        let x0 = C;
        let y0 = C;
        let x1 = -1;
        let y1 = -1;
        for (let y = 0; y < C; y++) {
          for (let x = 0, q = ((oy + y) * W + ox) * 4 + 3; x < C; x++, q += 4) {
            if (im[q]) {
              if (x < x0) {
                x0 = x;
              }

              if (x > x1) {
                x1 = x;
              }

              if (y < y0) {
                y0 = y;
              }

              y1 = y;
            }
          }
        }

        keptBytes += 100;
        if (x1 < 0) {
          return;
        }

        e.x = x0 - R;
        e.y = y0 - R;
        e.w = x1 - x0 + 1;
        e.h = y1 - y0 + 1;
        e.a = new Uint8Array(e.w * e.h);
        keptBytes += e.a.length;
        for (let y = 0, j = 0; y < e.h; y++) {
          for (let x = 0, q = ((oy + y0 + y) * W + ox + x0) * 4 + 3; x < e.w; x++, q += 4) {
            e.a[j++] = im[q];
          }
        }
      });
    }

    return out;
  }

  // glyphs: Uint16Array of ids; xy: device positions (x right, y down from the top); m: text matrix
  // (Quartz, y up)
  function draw(mem, name, size, glyphs, xy, m, col, px, w, h, stride) {
    const f = font(fontTables(name));
    if (!f || !glyphs.length) {
      return;
    }

    const s = size / f.upem;
    const [a, b, c, d] = m;

    // the run's bounds on the device: each glyph's em box (outlines stay inside about 1.2 em of the
    // origin)
    const r = 1.3 * size * Math.max(Math.hypot(a, b), Math.hypot(c, d));
    if (r <= 100) {
      /* the run's coverage first (letters can overlap), then the colour once */
      const es = coverage(f, name, size, glyphs, xy, m, r);
      let X0 = w;
      let Y0 = h;
      let X1 = 0;
      let Y1 = 0;
      for (let i = 0; i < es.length; i++) {
        const e = es[i];
        if (!e.a) {
          continue;
        }

        const X = Math.floor(xy[2 * i]) + e.x;
        const Y = Math.floor(xy[2 * i + 1]) + e.y;

        if (X < X0) {
          X0 = X;
        }

        if (Y < Y0) {
          Y0 = Y;
        }

        if (X + e.w > X1) {
          X1 = X + e.w;
        }

        if (Y + e.h > Y1) {
          Y1 = Y + e.h;
        }
      }

      X0 = Math.max(0, X0);
      Y0 = Math.max(0, Y0);
      X1 = Math.min(w, X1);
      Y1 = Math.min(h, Y1);

      const W = X1 - X0;
      const H = Y1 - Y0;

      if (W <= 0 || H <= 0) {
        return;
      }

      if (run.length < W * H) {
        run = new Uint8Array(W * H);
      } else {
        run.fill(0, 0, W * H);
      }

      for (let i = 0; i < es.length; i++) {
        const e = es[i];
        if (!e.a) {
          continue;
        }

        const X = Math.floor(xy[2 * i]) + e.x - X0;
        const Y = Math.floor(xy[2 * i + 1]) + e.y - Y0;
        const u0 = Math.max(0, -X);
        const u1 = Math.min(e.w, W - X);
        const v1 = Math.min(e.h, H - Y);
        const src = e.a;

        for (let v = Math.max(0, -Y); v < v1; v++) {
          for (let u = u0, k = v * e.w + u0, q = (Y + v) * W + X + u0; u < u1; u++, k++, q++) {
            const t = src[k];
            if (t) {
              const d = run[q];
              run[q] = d ? t + (((d * (255 - t) + 127) / 255) | 0) : t;
            }
          }
        }
      }

      const dst = new Uint8Array(mem.buffer);
      const ca = col[3];
      const cr = col[0] * ca * 255;
      const cg = col[1] * ca * 255;
      const cb = col[2] * ca * 255;

      for (let y = 0, k = 0; y < H; y++) {
        for (let x = 0, q = px + (Y0 + y) * stride + X0 * 4; x < W; x++, k++, q += 4) {
          const t = run[k];
          if (!t) {
            continue;
          }

          const al = t / 255;
          const sa = ca * al;
          const inv = 1 - sa;

          dst[q] = cr * al + dst[q] * inv + 0.5;
          dst[q + 1] = cg * al + dst[q + 1] * inv + 0.5;
          dst[q + 2] = cb * al + dst[q + 2] * inv + 0.5;
          dst[q + 3] = sa * 255 + dst[q + 3] * inv + 0.5;
        }
      }

      return;
    }

    let x0 = Infinity;
    let y0 = Infinity;
    let x1 = -Infinity;
    let y1 = -Infinity;
    for (let i = 0; i < glyphs.length; i++) {
      const gx = xy[2 * i];
      const gy = xy[2 * i + 1];

      x0 = Math.min(x0, gx - r);
      x1 = Math.max(x1, gx + r);
      y0 = Math.min(y0, gy - r);
      y1 = Math.max(y1, gy + r);
    }

    x0 = Math.max(0, Math.floor(x0));
    y0 = Math.max(0, Math.floor(y0));
    x1 = Math.min(w, Math.ceil(x1));
    y1 = Math.min(h, Math.ceil(y1));

    const bw = x1 - x0;
    const bh = y1 - y0;

    if (!(bw > 0 && bh > 0)) {
      return;
    }

    if (cv.width < bw || cv.height < bh) {
      cv = mk(Math.max(bw, cv.width), Math.max(bh, cv.height));
      cx = cv.getContext('2d', { willReadFrequently: true });
    }

    cx.setTransform(1, 0, 0, 1, 0, 0);
    cx.clearRect(0, 0, bw, bh);
    cx.fillStyle = '#fff';
    for (let i = 0; i < glyphs.length; i++) {
      const p = f.glyph(glyphs[i]);
      if (!p) {
        continue;
      }

      cx.setTransform(a * s, -b * s, c * s, -d * s, xy[2 * i] - x0, xy[2 * i + 1] - y0);
      cx.fill(p, 'nonzero');
    }

    // coverage (the white fill's alpha) -> premultiplied source-over with the fill colour
    const cov = cx.getImageData(0, 0, bw, bh).data;
    const dst = new Uint8Array(mem.buffer);

    const ca = col[3];
    const cr = col[0] * ca * 255;
    const cg = col[1] * ca * 255;
    const cb = col[2] * ca * 255;

    for (let y = 0; y < bh; y++) {
      let q = px + (y0 + y) * stride + x0 * 4;
      let k = y * bw * 4 + 3;
      for (let x = 0; x < bw; x++, q += 4, k += 4) {
        const t = cov[k];
        if (!t) {
          continue;
        }

        const al = t / 255;
        const sa = ca * al;
        const inv = 1 - sa;

        dst[q] = cr * al + dst[q] * inv + 0.5;
        dst[q + 1] = cg * al + dst[q + 1] * inv + 0.5;
        dst[q + 2] = cb * al + dst[q + 2] * inv + 0.5;
        dst[q + 3] = sa * 255 + dst[q + 3] * inv + 0.5;
      }
    }
  }

  return { draw };
}
