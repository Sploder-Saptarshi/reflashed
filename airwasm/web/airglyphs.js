// airglyphs.js: draws TrueType glyphs into a CoreGraphics bitmap context for the AIR player (objc/fw/CoreGraphics.m
// CGContextShowGlyphs* -> host_glyphs). AIR's classic text engine (CTEDevice) lays device text out itself from the
// font's tables (CGFontCopyTableForTag) and hands Quartz glyph ids and positions; this reads the outlines from the
// same tables ('head', 'loca', 'glyf', composite glyphs included), fills them with a 2D canvas and blends the result
// into the context's pixels (RGBA, premultiplied, first row at the top).
// makeGlyphs(fontTables) -> { draw(mem, font, size, glyphs[], xy[], m[4], rgba[4], px, w, h, stride) } or null without a 2D canvas
(function (root) {
  'use strict';
  const TAG = (s) => ((s.charCodeAt(0) << 24) | (s.charCodeAt(1) << 16) | (s.charCodeAt(2) << 8) | s.charCodeAt(3)) >>> 0;
  const HEAD = TAG('head'), LOCA = TAG('loca'), GLYF = TAG('glyf');
  function makeGlyphs(fontTables) {
    const mk = (w, h) => (typeof OffscreenCanvas !== 'undefined' ? new OffscreenCanvas(w, h) : typeof document !== 'undefined' ? Object.assign(document.createElement('canvas'), { width: w, height: h }) : null);
    let cv = mk(64, 64); if (!cv) return null;
    let cx = cv.getContext('2d', { willReadFrequently: true });
    const fonts = new Map();   // table map -> { upem, glyph(gid) -> Path2D | null }
    function font(t) {
      let f = fonts.get(t); if (f) return f;
      const head = t.get(HEAD), loca = t.get(LOCA), glyf = t.get(GLYF);
      if (!head || !loca || !glyf) { fonts.set(t, null); return null; }
      const hd = new DataView(head.buffer, head.byteOffset, head.byteLength), ld = new DataView(loca.buffer, loca.byteOffset, loca.byteLength), gd = new DataView(glyf.buffer, glyf.byteOffset, glyf.byteLength);
      const upem = hd.getUint16(18), long = hd.getInt16(50) !== 0, nLoca = long ? loca.byteLength >> 2 : loca.byteLength >> 1;
      const off = (g) => (long ? ld.getUint32(g * 4) : ld.getUint16(g * 2) * 2);
      // a glyph's contours: arrays of [x, y, onCurve] in font units (composites flattened with their transforms)
      function contours(g, depth) {
        if (g < 0 || g + 1 >= nLoca || depth > 8) return [];
        const o = off(g), e = off(g + 1); if (e <= o || o + 10 > gd.byteLength) return [];
        const nc = gd.getInt16(o); let p = o + 10;
        if (nc >= 0) {
          const ends = []; for (let i = 0; i < nc; i++, p += 2) ends.push(gd.getUint16(p));
          const n = nc ? ends[nc - 1] + 1 : 0; p += 2 + gd.getUint16(p);
          const fl = new Uint8Array(n);
          for (let i = 0; i < n;) { const f = gd.getUint8(p++); fl[i++] = f; if (f & 8) { let r = gd.getUint8(p++); while (r-- > 0 && i < n) fl[i++] = f; } }
          const xs = new Int32Array(n), ys = new Int32Array(n);
          let v = 0; for (let i = 0; i < n; i++) { const f = fl[i]; if (f & 2) { const d = gd.getUint8(p++); v += f & 16 ? d : -d; } else if (!(f & 16)) { v += gd.getInt16(p); p += 2; } xs[i] = v; }
          v = 0; for (let i = 0; i < n; i++) { const f = fl[i]; if (f & 4) { const d = gd.getUint8(p++); v += f & 32 ? d : -d; } else if (!(f & 32)) { v += gd.getInt16(p); p += 2; } ys[i] = v; }
          const out = []; let s = 0;
          for (const en of ends) { const c = []; for (let i = s; i <= en; i++) c.push([xs[i], ys[i], fl[i] & 1]); out.push(c); s = en + 1; }
          return out;
        }
        const out = []; let flags;
        do {
          flags = gd.getUint16(p); const sub = gd.getUint16(p + 2); p += 4;
          let dx, dy; if (flags & 1) { dx = gd.getInt16(p); dy = gd.getInt16(p + 2); p += 4; } else { dx = gd.getInt8(p); dy = gd.getInt8(p + 1); p += 2; }
          if (!(flags & 2)) { dx = 0; dy = 0; }   // point matching: not used by these fonts' composites
          let a = 1, b = 0, c = 0, d = 1;
          const f2 = () => { const r = gd.getInt16(p) / 16384; p += 2; return r; };
          if (flags & 8) { a = d = f2(); } else if (flags & 0x40) { a = f2(); d = f2(); } else if (flags & 0x80) { a = f2(); b = f2(); c = f2(); d = f2(); }
          for (const ct of contours(sub, depth + 1)) out.push(ct.map(([x, y, on]) => [a * x + c * y + dx, b * x + d * y + dy, on]));
        } while (flags & 0x20);
        return out;
      }
      const cache = new Map();
      const glyph = (g) => {
        if (cache.has(g)) return cache.get(g);
        let path = null;
        const cs = contours(g, 0);
        if (cs.length) {
          path = new Path2D();
          for (const c of cs) {
            const n = c.length; if (!n) continue;
            // start on an on-curve point (or the midpoint of two off-curve ones)
            let k = c.findIndex((q) => q[2]); let st;
            if (k < 0) { st = [(c[0][0] + c[n - 1][0]) / 2, (c[0][1] + c[n - 1][1]) / 2]; k = 0; } else { st = c[k]; k = k + 1; }
            path.moveTo(st[0], st[1]);
            let ctrl = null;
            for (let j = 0; j < n; j++) {
              const q = c[(k + j) % n];
              if (q[2]) { if (ctrl) { path.quadraticCurveTo(ctrl[0], ctrl[1], q[0], q[1]); ctrl = null; } else path.lineTo(q[0], q[1]); }
              else { if (ctrl) { const mx = (ctrl[0] + q[0]) / 2, my = (ctrl[1] + q[1]) / 2; path.quadraticCurveTo(ctrl[0], ctrl[1], mx, my); } ctrl = q; }
            }
            if (ctrl) path.quadraticCurveTo(ctrl[0], ctrl[1], st[0], st[1]);
            path.closePath();
          }
        }
        cache.set(g, path); return path;
      };
      f = { upem, glyph }; fonts.set(t, f); return f;
    }
    // glyphs: Uint16Array of ids; xy: device positions (x right, y down from the top); m: text matrix (Quartz, y up)
    function draw(mem, name, size, glyphs, xy, m, col, px, w, h, stride) {
      const f = font(fontTables(name)); if (!f || !glyphs.length) return;
      const s = size / f.upem, [a, b, c, d] = m;
      // the run's bounds on the device: each glyph's em box (outlines stay inside about 1.2 em of the origin)
      const r = 1.3 * size * Math.max(Math.hypot(a, b), Math.hypot(c, d));
      let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
      for (let i = 0; i < glyphs.length; i++) { const gx = xy[2 * i], gy = xy[2 * i + 1]; x0 = Math.min(x0, gx - r); x1 = Math.max(x1, gx + r); y0 = Math.min(y0, gy - r); y1 = Math.max(y1, gy + r); }
      x0 = Math.max(0, Math.floor(x0)); y0 = Math.max(0, Math.floor(y0)); x1 = Math.min(w, Math.ceil(x1)); y1 = Math.min(h, Math.ceil(y1));
      const bw = x1 - x0, bh = y1 - y0; if (!(bw > 0 && bh > 0)) return;
      if (cv.width < bw || cv.height < bh) { cv = mk(Math.max(bw, cv.width), Math.max(bh, cv.height)); cx = cv.getContext('2d', { willReadFrequently: true }); }
      cx.setTransform(1, 0, 0, 1, 0, 0); cx.clearRect(0, 0, bw, bh);
      cx.fillStyle = '#fff';
      for (let i = 0; i < glyphs.length; i++) {
        const p = f.glyph(glyphs[i]); if (!p) continue;
        cx.setTransform(a * s, -b * s, c * s, -d * s, xy[2 * i] - x0, xy[2 * i + 1] - y0);
        cx.fill(p, 'nonzero');
      }
      // coverage (the white fill's alpha) -> premultiplied source-over with the fill colour
      const cov = cx.getImageData(0, 0, bw, bh).data, dst = new Uint8Array(mem.buffer);
      const ca = col[3], cr = col[0] * ca * 255, cg = col[1] * ca * 255, cb = col[2] * ca * 255;
      for (let y = 0; y < bh; y++) {
        let q = px + (y0 + y) * stride + x0 * 4, k = y * bw * 4 + 3;
        for (let x = 0; x < bw; x++, q += 4, k += 4) {
          const t = cov[k]; if (!t) continue;
          const al = t / 255, sa = ca * al, inv = 1 - sa;
          dst[q] = cr * al + dst[q] * inv + 0.5; dst[q + 1] = cg * al + dst[q + 1] * inv + 0.5; dst[q + 2] = cb * al + dst[q + 2] * inv + 0.5; dst[q + 3] = sa * 255 + dst[q + 3] * inv + 0.5;
        }
      }
    }
    return { draw };
  }
  if (typeof module !== 'undefined') module.exports = { makeGlyphs }; else root.makeGlyphs = makeGlyphs;
})(typeof globalThis !== 'undefined' ? globalThis : this);
