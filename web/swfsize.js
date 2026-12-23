// swfsize.js - read the stage size (header FrameSize RECT, twips -> px) from a SWF without decoding the whole movie.
// FWS: raw; CWS: zlib (DecompressionStream, only the first chunk); ZWS: LZMA (small decoder below, decodes ~40 bytes).
// SwfSize.parse(bytes) -> Promise<{w, h, version, fmt, frameRate?}|null>   (never throws; null = not a SWF / unreadable)
(function (g) {
  'use strict';
  function rect(b) {   // b = first bytes of the uncompressed body: RECT (nbits:5, 4 signed fields), then FrameRate (8.8), FrameCount
    if (!b || b.length < 2) return null; const n = b[0] >> 3; if (!n || b.length < Math.ceil((5 + 4 * n) / 8) + 4) return null; let bp = 5;
    const rd = (k) => { let v = 0; for (let i = 0; i < k; i++, bp++) v = v * 2 + ((b[bp >> 3] >> (7 - (bp & 7))) & 1); return v >= 2 ** (k - 1) ? v - 2 ** k : v; };
    const x0 = rd(n), x1 = rd(n), y0 = rd(n), y1 = rd(n), o = Math.ceil(bp / 8);
    const ok = x1 > x0 && y1 > y0;   // a broken header can hold an empty or negative stage: Flash's usual size then
    return { w: ok ? Math.round((x1 - x0) / 20) : 550, h: ok ? Math.round((y1 - y0) / 20) : 400, twips: [x0, x1, y0, y1], frameRate: b[o + 1] + b[o] / 256, numFrames: b[o + 2] | b[o + 3] << 8, ...tags(b, o + 4) };
  }
  function tags(b, p) {   // what the first tags say: FileAttributes (69) comes first, SetBackgroundColor (9) soon after
    const r = { backgroundColor: null, isActionScript3: false };
    while (p + 2 <= b.length) { const h = b[p] | b[p + 1] << 8, t = h >> 6; let n = h & 63; p += 2; if (n === 63) { if (p + 4 > b.length) break; n = (b[p] | b[p + 1] << 8 | b[p + 2] << 16 | b[p + 3] << 24) >>> 0; p += 4; }
      if (t < 2 || p + Math.min(n, 3) > b.length) break; if (t === 69) r.isActionScript3 = !!(b[p] & 8); else if (t === 9) { r.backgroundColor = '#' + [b[p], b[p + 1], b[p + 2]].map((v) => v.toString(16).padStart(2, '0')).join('').toUpperCase(); break; } p += n; }
    return r;
  }
  async function inflateHead(z) {   // zlib stream (truncated is fine) -> first output chunk
    const ds = new DecompressionStream('deflate'), w = ds.writable.getWriter(), r = ds.readable.getReader();
    w.write(z).catch(() => {}); w.close().catch(() => {});
    let out = new Uint8Array(0); try { while (out.length < 4096) { const { done, value } = await r.read(); if (done) break; const t = new Uint8Array(out.length + value.length); t.set(out); t.set(value, out.length); out = t; } } catch (_) { /* truncated input errors after the data */ }
    try { r.cancel(); } catch (_) {} return out;
  }
  function lzma(src, outLen) {   // src = props(5) + raw LZMA stream; decodes outLen bytes (LZMA SDK algorithm, dictionary = output)
    let lc = src[0] % 9, t = (src[0] / 9) | 0, lp = t % 5, pb = (t / 5) | 0, p = 6, range = 0xFFFFFFFF, code = 0;
    for (let i = 0; i < 4; i++) code = code * 256 + src[p++];
    const IM = 0, IR = 192, IG0 = 204, IG1 = 216, IG2 = 228, IR0L = 240, PS = 432, SP = 688, AL = 803, LEN = 819, RLEN = 1333, LIT = 1847, P = new Uint16Array(LIT + (0x300 << (lc + lp))).fill(1024);
    const norm = () => { if (range < 16777216) { range *= 256; code = code * 256 + (src[p++] | 0); } };
    const bit = (i) => { const pr = P[i], bound = (range >>> 11) * pr; let b; if (code < bound) { range = bound; P[i] = pr + ((2048 - pr) >> 5); b = 0; } else { range -= bound; code -= bound; P[i] = pr - (pr >> 5); b = 1; } norm(); return b; };
    const tree = (o, n) => { let m = 1; for (let i = 0; i < n; i++) m = (m << 1) | bit(o + m); return m - (1 << n); };
    const rtree = (o, n) => { let m = 1, s = 0; for (let i = 0; i < n; i++) { const b = bit(o + m); m = (m << 1) | b; s |= b << i; } return s; };
    const len = (B, ps) => (!bit(B) ? tree(B + 2 + (ps << 3), 3) : !bit(B + 1) ? 8 + tree(B + 130 + (ps << 3), 3) : 16 + tree(B + 258, 8));
    const out = new Uint8Array(outLen); let pos = 0, st = 0, r0 = 0, r1 = 0, r2 = 0, r3 = 0;
    while (pos < outLen) {
      const ps = pos & ((1 << pb) - 1);
      if (!bit(IM + (st << 4) + ps)) {
        const base = LIT + 0x300 * (((pos & ((1 << lp) - 1)) << lc) + ((pos ? out[pos - 1] : 0) >> (8 - lc))); let s = 1;
        if (st >= 7) { let mb = out[pos - r0 - 1]; do { const m = (mb >> 7) & 1; mb <<= 1; const b = bit(base + ((1 + m) << 8) + s); s = (s << 1) | b; if (m !== b) break; } while (s < 256); }
        while (s < 256) s = (s << 1) | bit(base + s);
        out[pos++] = s & 255; st = st < 4 ? 0 : st < 10 ? st - 3 : st - 6; continue;
      }
      let l;
      if (bit(IR + st)) {
        if (!bit(IG0 + st)) { if (!bit(IR0L + (st << 4) + ps)) { st = st < 7 ? 9 : 11; out[pos] = out[pos - r0 - 1]; pos++; continue; } }
        else { let d; if (!bit(IG1 + st)) d = r1; else { if (!bit(IG2 + st)) d = r2; else { d = r3; r3 = r2; } r2 = r1; } r1 = r0; r0 = d; }
        l = len(RLEN, ps); st = st < 7 ? 8 : 11;
      } else {
        r3 = r2; r2 = r1; r1 = r0; l = len(LEN, ps); st = st < 7 ? 7 : 10;
        const slot = tree(PS + (Math.min(l, 3) << 6), 6);
        if (slot < 4) r0 = slot; else {
          const nd = (slot >> 1) - 1; let d = (2 | (slot & 1)) * 2 ** nd;
          if (slot < 14) d += rtree(SP + d - slot - 1, nd);
          else { let v = 0; for (let i = 0; i < nd - 4; i++) { range = Math.floor(range / 2); let b = 0; if (code >= range) { code -= range; b = 1; } v = v * 2 + b; norm(); } d += v * 16 + rtree(AL, 4); }
          r0 = d;
        }
        if (r0 === 0xFFFFFFFF) break;
      }
      for (l += 2; l-- > 0 && pos < outLen;) { out[pos] = out[pos - r0 - 1]; pos++; }
    }
    return out;
  }
  async function parse(bytes) {
    try {
      const u = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes), s = String.fromCharCode(u[0], u[1], u[2]); let body = null;
      if (s === 'FWS') body = u.subarray(8);
      else if (s === 'CWS') body = await inflateHead(u.subarray(8, 8 + 8192));
      else if (s === 'ZWS') body = lzma(u.subarray(12, 12 + 8192), Math.min(4096, u[4] | u[5] << 8 | u[6] << 16 | u[7] << 24) || 40);
      else return null;
      const r = rect(body); if (!r || r.w < 1 || r.h < 1) return null; r.version = r.swfVersion = u[3]; r.fmt = s; r.width = r.w; r.height = r.h; r.uncompressedLength = (u[4] | u[5] << 8 | u[6] << 16 | u[7] << 24) >>> 0; return r;
    } catch (_) { return null; }
  }
  g.SwfSize = { parse, rect, lzma };
})(typeof window !== 'undefined' ? window : self);
