// @ts-nocheck -- to be split into typed modules
// The host side of the AIR player (air_player.wasm): the imports its platform layer calls, the app bundle ADT would build
// around a SWF, and the boot and frame loop.

import { makeAIRGL } from '../gl/airgl';
import { makeAIRCapture } from './capture';
import { makeGlyphs } from './glyphs';

// ---- what Windows' regional settings tell Flash Player about a locale, from the browser's Intl
const CURRENCY = {};
for (const l of [
  'USD US EC SV PR',
  'EUR AT BE CY DE EE ES FI FR GR HR IE IT LT LU LV MC MT NL PT SI SK',
  'GBP GB',
  'JPY JP',
  'CNY CN',
  'TWD TW',
  'HKD HK',
  'KRW KR',
  'CAD CA',
  'AUD AU',
  'NZD NZ',
  'BRL BR',
  'MXN MX',
  'ARS AR',
  'CLP CL',
  'COP CO',
  'PEN PE',
  'RUB RU',
  'UAH UA',
  'PLN PL',
  'CZK CZ',
  'HUF HU',
  'RON RO',
  'BGN BG',
  'SEK SE',
  'NOK NO',
  'DKK DK',
  'ISK IS',
  'CHF CH LI',
  'TRY TR',
  'ILS IL',
  'INR IN',
  'THB TH',
  'VND VN',
  'IDR ID',
  'MYR MY',
  'SGD SG',
  'PHP PH',
  'ZAR ZA',
  'EGP EG',
  'SAR SA',
  'AED AE',
]) {
  const [c, ...r] = l.split(' ');
  for (const x of r) {
    CURRENCY[x] = c;
  }
}

// Windows code pages by TextDecoder label; encodePage() builds the way back by decoding every one and
// two byte sequence
const pages = {
  874: 'windows-874',
  932: 'shift_jis',
  936: 'gbk',
  949: 'euc-kr',
  950: 'big5',
  1252: 'windows-1252',
  10000: 'macintosh',
  10007: 'x-mac-cyrillic',
  20866: 'koi8-r',
  20932: 'euc-jp',
  21866: 'koi8-u',
  38598: 'iso-8859-8-i',
  51932: 'euc-jp',
  51936: 'gbk',
  51949: 'euc-kr',
  54936: 'gb18030',
};

function codePage(cp) {
  if (pages[cp]) {
    return pages[cp];
  }

  if (cp >= 1250 && cp <= 1258) {
    return 'windows-' + cp;
  }

  // Latin-1 itself is the caller's
  return cp >= 28592 && cp <= 28606 && ![28601, 28602].includes(cp) ? 'iso-8859-' + (cp - 28590) : null;
}

const reverse = {};

function encodePage(l, s, loss) {
  let m = reverse[l];
  if (!m) {
    m = reverse[l] = new Map();

    const d = new TextDecoder(l);

    const put = (...b) => {
      const c = d.decode(new Uint8Array(b));
      if (c.length === (c.codePointAt(0) > 0xffff ? 2 : 1) && c !== '\ufffd' && !m.has(c)) {
        m.set(c, b);
      }
    };

    for (let i = 0; i < 256; i++) {
      put(i);
    }

    if (/jis|gb|euc|big5/.test(l)) {
      for (let i = 0x81; i < 0xff; i++) {
        if (l !== 'shift_jis' || (i !== 0xed && i !== 0xee)) {
          for (let j = 0x40; j < 0xff; j++) {
            put(i, j);
          }
        }
      }
    }
  }

  const o = [];
  // Windows' best fit: no accent
  for (const c of s) {
    const b = m.get(c) || m.get(c.normalize('NFKD')[0]) || (loss ? [loss] : []);
    for (const x of b) {
      o.push(x);
    }
  }

  return new Uint8Array(o);
}

const localeInfos = {};

function localeInfo(name) {
  if (localeInfos[name]) {
    return localeInfos[name];
  }

  let L;
  try {
    L = new Intl.Locale(name.split('@')[0].replace(/_/g, '-'));
  } catch (e) {
    L = new Intl.Locale('en-US');
  }

  const id = L.baseName;
  const max = L.maximize();
  const cur = CURRENCY[max.region] || 'USD';
  const o = { numberingSystem: 'latn', calendar: 'gregory' };

  const part = (ps, t, d) => {
    const p = ps.find((x) => x.type === t);
    return p ? p.value : d;
  };

  const np = new Intl.NumberFormat(id, { ...o, useGrouping: true }).formatToParts(-1234567.5);

  const cf = new Intl.NumberFormat(id, {
    ...o,
    style: 'currency',
    currency: cur,
    currencyDisplay: 'narrowSymbol',
  });

  const cp = cf.formatToParts(1);
  const sym = part(cp, 'currency', cur);

  // prefix and suffix around the digits, Windows' "(" for a negative amount in dollars
  const i = cp.findIndex((x) => x.type === 'integer');

  const pre = cp
    .slice(0, i)
    .map((x) => x.value)
    .join('');

  const suf = cp
    .slice(i)
    .filter((x) => !/integer|decimal|fraction|group/.test(x.type))
    .map((x) => x.value)
    .join('');

  const paren = id === 'en-US' || id === 'en';
  const df = (opt) => new Intl.DateTimeFormat(id, { ...o, timeZone: 'UTC', ...opt });

  const names = (opt, t, ds) => ds.map((d) => part(df(opt).formatToParts(d), t, ''));

  const mon = [...Array(12)].map((_, m) => Date.UTC(2023, m, 5));
  const days = [...Array(7)].map((_, d) => Date.UTC(2023, 0, 1 + d));

  const lit = (v) =>
    /[A-Za-z']/.test(v)
      ? "'" + v.replace(/'/g, "''") + "'"
      : v.replace(/[\u00a0\u202f\u200e\u200f]/g, ' ').replace(/\u200e|\u200f/g, '');

  const x = Date.UTC(2023, 1, 5, 4, 7, 9);

  const pat = (opt) =>
    df(opt)
      .formatToParts(x)
      .map((p) => {
        switch (p.type) {
          case 'year':
            return 'yyyy';
          case 'month':
            return /^\d+$/.test(p.value)
              ? 'M'.repeat(p.value.length)
              : p.value.length > part(df({ month: 'short' }).formatToParts(x), 'month', '').length
                ? 'MMMM'
                : opt.month === 'short'
                  ? 'MMM'
                  : 'MMMM';
          case 'day':
            return 'd'.repeat(p.value.length);
          case 'weekday':
            return 'EEEE';
          case 'hour':
            return (df({ hour: 'numeric' }).resolvedOptions().hour12 ? 'h' : 'H').repeat(p.value.length);
          case 'minute':
            return 'mm';
          case 'second':
            return 'ss';
          case 'dayPeriod':
            return 'a';
          case 'era':
            return '';
          default:
            return lit(p.value);
        }
      })
      .join('')
      .trim();

  const am = (h) =>
    part(
      df({ hour: 'numeric', hour12: true }).formatToParts(Date.UTC(2023, 0, 1, h)),
      'dayPeriod',
      h < 12 ? 'AM' : 'PM',
    );

  const long = pat({ weekday: 'long', year: 'numeric', month: 'long', day: 'numeric' });
  const sd = pat({ dateStyle: 'short' });

  const wi = L.getWeekInfo
    ? L.getWeekInfo()
    : L.weekInfo || {
        firstDay: /^(US|CA|MX|JP|KR|TW|HK|IL|BR|AU|IN|TH|PH|CO|PE|ZA)$/.test(max.region) ? 7 : 1,
      };

  const sp = (v) => v.replace(/[\u202f]/g, '\u00a0');
  return (localeInfos[name] = [
    part(np, 'decimal', '.'),
    sp(part(np, 'group', ',')),
    cur,
    sym,
    sp(pre),
    sp(suf),
    (paren ? '(' : '-') + sp(pre),
    sp(suf) + (paren ? ')' : ''),
    long,
    sd,
    pat({ hour: 'numeric', minute: '2-digit', second: '2-digit' }),
    pat({ hour: 'numeric', minute: '2-digit' }),
    am(9),
    am(15),
    String((wi.firstDay % 7) + 1),
    String(cf.resolvedOptions().maximumFractionDigits),
    names({ month: 'long', day: 'numeric' }, 'month', mon).join('|'),
    names({ month: 'short', day: 'numeric' }, 'month', mon).join('|'),
    names({ weekday: 'long' }, 'weekday', days).join('|'),
    names({ weekday: 'short' }, 'weekday', days).join('|'),
    names({ weekday: 'narrow' }, 'weekday', days).join('|'),
  ]);
}

// ---- inflate (RFC 1951), synchronous, for PNG; a browser has no synchronous decompressor
export function inflate(src) {
  let pos = 0;
  let bit = 0;
  let out = new Uint8Array(src.length * 4 + 1024);
  let n = 0;

  const need = (k) => {
    if (n + k > out.length) {
      let m = out.length * 2;
      while (m < n + k) {
        m *= 2;
      }

      const o2 = new Uint8Array(m);
      o2.set(out.subarray(0, n));
      out = o2;
    }
  };

  const bits = (k) => {
    let v = 0;
    for (let i = 0; i < k; i++) {
      v |= ((src[pos] >> bit) & 1) << i;
      if (++bit === 8) {
        bit = 0;
        pos++;
      }
    }

    return v;
  };

  const build = (lens) => {
    const cnt = new Uint16Array(16);
    const off = new Uint16Array(16);
    const sym = new Uint16Array(lens.length);

    for (const l of lens) {
      cnt[l]++;
    }

    cnt[0] = 0;
    for (let i = 1; i < 16; i++) {
      off[i] = off[i - 1] + cnt[i - 1];
    }

    for (let i = 0; i < lens.length; i++) {
      if (lens[i]) {
        sym[off[lens[i]]++] = i;
      }
    }

    return { cnt, sym };
  };

  const decode = (h) => {
    let code = 0;
    let first = 0;
    let index = 0;
    for (let len = 1; len < 16; len++) {
      code |= bits(1);
      const c = h.cnt[len];
      if (code - c < first) {
        return h.sym[index + (code - first)];
      }

      index += c;
      first += c;
      first <<= 1;
      code <<= 1;
    }

    throw new Error('inflate: bad code');
  };

  const LB = [
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195,
    227, 258,
  ];

  const LE = [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0];

  const DB = [
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073,
    4097, 6145, 8193, 12289, 16385, 24577,
  ];

  const DE = [
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
  ];

  let fixedL;
  let fixedD;
  if ((src[0] & 15) === 8) {
    pos = 2;
  } // zlib header

  for (let last = 0; !last;) {
    last = bits(1);
    const type = bits(2);
    if (type === 0) {
      if (bit) {
        bit = 0;
        pos++;
      }

      const len = src[pos] | (src[pos + 1] << 8);
      pos += 4;
      need(len);
      out.set(src.subarray(pos, pos + len), n);
      n += len;
      pos += len;
      continue;
    }

    let L;
    let D;
    if (type === 1) {
      if (!fixedL) {
        const l = new Array(288);
        for (let i = 0; i < 288; i++) {
          l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        }

        fixedL = build(l);
        fixedD = build(new Array(30).fill(5));
      }

      L = fixedL;
      D = fixedD;
    } else {
      const hl = bits(5) + 257;
      const hd = bits(5) + 1;
      const hc = bits(4) + 4;
      const ord = [16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15];
      const cl = new Array(19).fill(0);

      for (let i = 0; i < hc; i++) {
        cl[ord[i]] = bits(3);
      }

      const ch = build(cl);
      const lens = [];

      while (lens.length < hl + hd) {
        const s = decode(ch);
        if (s < 16) {
          lens.push(s);
        } else if (s === 16) {
          const p = lens[lens.length - 1];
          for (let r = 3 + bits(2); r--;) {
            lens.push(p);
          }
        } else if (s === 17) {
          for (let r = 3 + bits(3); r--;) {
            lens.push(0);
          }
        } else {
          for (let r = 11 + bits(7); r--;) {
            lens.push(0);
          }
        }
      }

      L = build(lens.slice(0, hl));
      D = build(lens.slice(hl));
    }

    for (;;) {
      const s = decode(L);
      if (s < 256) {
        need(1);
        out[n++] = s;
        continue;
      }

      if (s === 256) {
        break;
      }

      const len = LB[s - 257] + bits(LE[s - 257]);
      const ds = decode(D);
      const dist = DB[ds] + bits(DE[ds]);

      need(len);
      for (let i = 0; i < len; i++, n++) {
        out[n] = out[n - dist];
      }
    }
  }

  return out.subarray(0, n);
}

export function decodePNG(b) {
  if (b.length < 8 || b[0] !== 0x89 || b[1] !== 0x50) {
    return null;
  }

  const dv = new DataView(b.buffer, b.byteOffset, b.length);
  let o = 8;
  let w;
  let h;
  let depth;
  let type;
  let interlace;
  let pal;
  let trns;
  const idat = [];
  while (o + 8 <= b.length) {
    const len = dv.getUint32(o);
    const t = String.fromCharCode(b[o + 4], b[o + 5], b[o + 6], b[o + 7]);
    const d = b.subarray(o + 8, o + 8 + len);

    if (t === 'IHDR') {
      w = dv.getUint32(o + 8);
      h = dv.getUint32(o + 12);
      depth = d[8];
      type = d[9];
      interlace = d[12];
    } else if (t === 'PLTE') {
      pal = d;
    } else if (t === 'tRNS') {
      trns = d;
    } else if (t === 'IDAT') {
      idat.push(d);
    } else if (t === 'IEND') {
      break;
    }

    o += 12 + len;
  }

  if (depth !== 8 || interlace) {
    return null;
  }

  const ch = { 0: 1, 2: 3, 3: 1, 4: 2, 6: 4 }[type];
  if (!ch) {
    return null;
  }

  let tot = 0;
  for (const d of idat) {
    tot += d.length;
  }

  const z = new Uint8Array(tot);
  tot = 0;
  for (const d of idat) {
    z.set(d, tot);
    tot += d.length;
  }

  const raw = inflate(z);
  const bpp = ch;
  const stride = w * bpp;
  const px = new Uint8Array(w * h * 4);

  let prev = new Uint8Array(stride);
  let cur = new Uint8Array(stride);
  for (let y = 0; y < h; y++) {
    const f = raw[y * (stride + 1)];
    const line = raw.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1));

    for (let i = 0; i < stride; i++) {
      const a = i >= bpp ? cur[i - bpp] : 0;
      const up = prev[i];
      const c = i >= bpp ? prev[i - bpp] : 0;

      let v = line[i];
      if (f === 1) {
        v += a;
      } else if (f === 2) {
        v += up;
      } else if (f === 3) {
        v += (a + up) >> 1;
      } else if (f === 4) {
        const p = a + up - c;
        const pa = Math.abs(p - a);
        const pb = Math.abs(p - up);
        const pc = Math.abs(p - c);

        v += pa <= pb && pa <= pc ? a : pb <= pc ? up : c;
      }

      cur[i] = v & 255;
    }

    for (let i = 0; i < w; i++) {
      let r;
      let g;
      let bl;
      let al = 255;
      const s = i * bpp;
      if (type === 0) {
        r = g = bl = cur[s];
      } else if (type === 4) {
        r = g = bl = cur[s];
        al = cur[s + 1];
      } else if (type === 2) {
        r = cur[s];
        g = cur[s + 1];
        bl = cur[s + 2];
      } else if (type === 6) {
        r = cur[s];
        g = cur[s + 1];
        bl = cur[s + 2];
        al = cur[s + 3];
      } else {
        const k = cur[s];
        r = pal[k * 3];
        g = pal[k * 3 + 1];
        bl = pal[k * 3 + 2];
        al = trns && k < trns.length ? trns[k] : 255;
      }

      const q = (y * w + i) * 4;
      px[q] = Math.round((r * al) / 255);
      px[q + 1] = Math.round((g * al) / 255);
      px[q + 2] = Math.round((bl * al) / 255);
      // premultiplied, as CoreGraphics keeps it
      px[q + 3] = al;
    }

    [prev, cur] = [cur, prev];
  }

  return { w, h, px };
}

const crcTab = new Int32Array(256).map((_, k) => {
  let c = k;
  for (let j = 0; j < 8; j++) {
    c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
  }

  return c;
});

const crc32 = (b) => {
  let c = -1;
  for (let i = 0; i < b.length; i++) {
    c = crcTab[(c ^ b[i]) & 255] ^ (c >>> 8);
  }

  return (c ^ -1) >>> 0;
};

const adler = (b) => {
  let a = 1;
  let s = 0;
  for (let i = 0; i < b.length; i++) {
    a = (a + b[i]) % 65521;
    s = (s + a) % 65521;
  }

  return ((s << 16) | a) >>> 0;
};

export function encodePNG(px, w, h) {
  // unpremultiplied RGBA; zlib stream of stored blocks (no compressor needed)
  const raw = new Uint8Array(h * (w * 4 + 1));
  for (let y = 0; y < h; y++) {
    for (let i = 0; i < w; i++) {
      const s = (y * w + i) * 4;
      const d = y * (w * 4 + 1) + 1 + i * 4;
      const a = px[s + 3];

      for (let k = 0; k < 3; k++) {
        raw[d + k] = a ? Math.min(255, Math.round((px[s + k] * 255) / a)) : 0;
      }

      raw[d + 3] = a;
    }
  }

  const blocks = Math.max(1, Math.ceil(raw.length / 65535));
  const z = new Uint8Array(2 + raw.length + blocks * 5 + 4);

  let o = 0;
  z[o++] = 0x78;
  z[o++] = 0x01;
  for (let b = 0, p = 0; b < blocks; b++) {
    const len = Math.min(65535, raw.length - p);
    z[o++] = b === blocks - 1 ? 1 : 0;
    z[o++] = len & 255;
    z[o++] = len >> 8;
    z[o++] = ~len & 255;
    z[o++] = (~len >> 8) & 255;
    z.set(raw.subarray(p, p + len), o);
    o += len;
    p += len;
  }

  const ad = adler(raw);
  z[o++] = ad >>> 24;
  z[o++] = (ad >> 16) & 255;
  z[o++] = (ad >> 8) & 255;
  z[o++] = ad & 255;

  const chunk = (t, d) => {
    const c = new Uint8Array(12 + d.length);
    const v = new DataView(c.buffer);

    v.setUint32(0, d.length);
    for (let i = 0; i < 4; i++) {
      c[4 + i] = t.charCodeAt(i);
    }

    c.set(d, 8);
    v.setUint32(8 + d.length, crc32(c.subarray(4, 8 + d.length)));
    return c;
  };

  const ih = new Uint8Array(13);
  const iv = new DataView(ih.buffer);

  iv.setUint32(0, w);
  iv.setUint32(4, h);
  ih[8] = 8;
  ih[9] = 6;

  const parts = [
    new Uint8Array([0x89, 80, 78, 71, 13, 10, 26, 10]),
    chunk('IHDR', ih),
    chunk('IDAT', z.subarray(0, o)),
    chunk('IEND', new Uint8Array(0)),
  ];

  const all = new Uint8Array(parts.reduce((a, p) => a + p.length, 0));
  let q = 0;
  for (const p of parts) {
    all.set(p, q);
    q += p.length;
  }

  return all;
}

// one LocalConnection master block per page, kept in step with other tabs (see host_lc_sync). A tab that
// opens later asks for the block ('hello'); a tab that makes its block announces it ('full'). A block
// that arrives when this tab already has one is merged: the bytes this tab changed since its first block
// (o.init) stay.
function lcShared() {
  const g = globalThis;
  if (g.__airLC) {
    return g.__airLC;
  }

  const o = (g.__airLC = { seg: null, init: null, ch: null });
  o.adopt = (seg) => {
    if (!o.seg) {
      o.seg = new Uint8Array(seg);
      o.init = o.seg.slice();
      return;
    }

    if (seg.length !== o.seg.length) {
      return;
    }

    const m = new Uint8Array(seg);
    for (let i = 0; i < m.length; i++) {
      if (o.seg[i] !== o.init[i]) {
        m[i] = o.seg[i];
      }
    }

    o.seg = m;
  };

  o.created = (m) => {
    o.seg = m.slice();
    o.init = m.slice();
    if (o.ch) {
      o.ch.postMessage({ t: 'full', seg: o.seg });
    }
  };

  try {
    o.ch = new BroadcastChannel('reflashed-localconnection');
    o.ch.onmessage = (e) => {
      const d = e.data;
      if (d.t === 'hello') {
        if (o.seg) {
          o.ch.postMessage({ t: 'full', seg: o.seg });
        }
      } else if (d.t === 'full') {
        o.adopt(d.seg);
      } else if (d.t === 'diff') {
        if (!o.seg || o.seg.length !== d.n) {
          return;
        }

        for (const [off, b] of d.r) {
          o.seg.set(b, off);
        }
      }
    };

    o.ch.postMessage({ t: 'hello' });
  } catch (e) {
    o.ch = null;
  }

  return o;
}

// the browser's video decoder gives RGB pictures (Firefox) or none we can read: not Flash's colours, so
// FFmpeg decodes
let noPlanes = false;

export function makeAIRHost(o) {
  const dec = new TextDecoder();
  const strictUtf8 = new TextDecoder('utf-8', { fatal: true });
  const enc = new TextEncoder();
  const t0 = performance.now();

  let mem;
  let x;
  let airgl;
  const u8 = () => new Uint8Array(mem.buffer);

  const str = (p) => {
    if (!p) {
      return '';
    }

    const b = u8();
    let e = p;
    while (b[e]) {
      e++;
    }

    return dec.decode(b.subarray(p, e));
  };

  const putStr = (p, n, s) => {
    const b = enc.encode(s);
    const k = Math.min(b.length, n - 1);
    u8().set(b.subarray(0, k), p);
    u8()[p + k] = 0;
  };

  const alloc = (bytes) => {
    const q = x.malloc(bytes.length || 1);
    u8().set(bytes, q);
    return q;
  };

  const log = o.log || ((s) => console.log(s));
  const verbose = o.verbose;

  let movieHeld = 0;

  const held = [];
  const saving = new Map();

  // held: files whose bytes stay here; saving: the paths of FileReference.save and download
  let fileDialogs = 0;
  const cursors = new Map();
  let cursorTimer = 0;

  // up to n waiting bytes of r.chunks into memory
  const take = (r, p, n) => {
    let k = 0;
    while (k < n && r.chunks.length) {
      const c = r.chunks[0];
      const t = Math.min(c.length, n - k);

      u8().set(c.subarray(0, t), p + k);
      k += t;
      if (t === c.length) {
        r.chunks.shift();
      } else {
        r.chunks[0] = c.subarray(t);
      }
    }

    return k;
  };

  let clip = '';
  let imageId = 0;
  let httpId = 0;
  let sockIds = 0;

  const http = new Map();
  const socks = new Map();
  const images = new Map();
  const traceCount = new Map();
  const missing = new Map();

  let lateLines = 0;
  const fontTables = o.fontTables || (() => new Map());

  const glyphs = makeGlyphs(fontTables);

  // ---- ExternalInterface (reflashed/plat/extif.c): Flash's XML <-> JavaScript values
  const xmlEsc = (t) =>
    String(t)
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;')
      .replace(/'/g, '&apos;');

  const xmlUnesc = (t) =>
    t
      .replace(/&lt;/g, '<')
      .replace(/&gt;/g, '>')
      .replace(/&quot;/g, '"')
      .replace(/&apos;/g, "'")
      .replace(/&amp;/g, '&');

  const toXML = (v, seen = new Set()) => {
    if (v === undefined) {
      return '<undefined/>';
    }

    if (v === null) {
      return '<null/>';
    }

    if (v === true) {
      return '<true/>';
    }

    if (v === false) {
      return '<false/>';
    }

    if (typeof v === 'number') {
      return '<number>' + v + '</number>';
    }

    if (typeof v === 'string') {
      return '<string>' + xmlEsc(v) + '</string>';
    }

    if (typeof v === 'object' && !seen.has(v)) {
      seen.add(v);
      if (v instanceof Date) {
        return '<date>' + v.getTime() + '</date>';
      }

      const arr = Array.isArray(v);
      const keys = arr ? v.map((_, i) => i) : Object.keys(v);

      return (
        (arr ? '<array>' : '<object>') +
        keys.map((k) => '<property id="' + xmlEsc(k) + '">' + toXML(v[k], seen) + '</property>').join('') +
        (arr ? '</array>' : '</object>')
      );
    }

    return '<null/>';
  };

  const parseXML = (t) => {
    // tiny parser for Flash's invoke/value XML -> { tag, attrs, kids, text }
    let i = 0;

    const node = () => {
      const m = /^<([A-Za-z_][\w.-]*)((?:\s+[\w:-]+\s*=\s*(?:"[^"]*"|'[^']*'))*)\s*(\/?)>/.exec(t.slice(i));
      if (!m) {
        return null;
      }

      i += m[0].length;
      const n = { tag: m[1], attrs: {}, kids: [], text: '' };
      for (const a of m[2].matchAll(/([\w:-]+)\s*=\s*(?:"([^"]*)"|'([^']*)')/g)) {
        n.attrs[a[1]] = xmlUnesc(a[2] ?? a[3]);
      }

      if (m[3]) {
        return n;
      }

      while (i < t.length) {
        if (t.startsWith('</', i)) {
          i = t.indexOf('>', i) + 1;
          return n;
        }

        if (t[i] === '<') {
          const k = node();
          if (!k) {
            i++;
            continue;
          }

          n.kids.push(k);
          continue;
        }

        const e = t.indexOf('<', i);
        n.text += xmlUnesc(t.slice(i, e < 0 ? t.length : e));
        i = e < 0 ? t.length : e;
      }

      return n;
    };

    while (i < t.length && t[i] !== '<') {
      i++;
    }

    return node();
  };

  const fromXML = (n) => {
    if (!n) {
      return undefined;
    }

    switch (n.tag) {
      case 'string':
        return n.text;
      case 'number':
        return Number(n.text);
      case 'true':
        return true;
      case 'false':
        return false;
      case 'null':
        return null;
      case 'date':
        return new Date(Number(n.text));
      case 'array': {
        const a = [];
        for (const k of n.kids) {
          a[Number(k.attrs.id)] = fromXML(k.kids[0]);
        }

        return a;
      }

      case 'object': {
        const o2 = {};
        for (const k of n.kids) {
          o2[k.attrs.id] = fromXML(k.kids[0]);
        }

        return o2;
      }

      case 'class':
      case 'undefined':
      default:
        return undefined;
    }
  };

  let eiResult = '';
  const eiWin = () => o.eiWindow || globalThis;

  const eiCallOut = (xml) => {
    // ExternalInterface.call: name may be a function path or any expression, as in the browser
    try {
      const inv = parseXML(xml);
      if (!inv || inv.tag !== 'invoke') {
        return '<undefined/>';
      }

      const name = inv.attrs.name || '';
      const args = (inv.kids.find((k) => k.tag === 'arguments')?.kids || []).map(fromXML);
      const w = eiWin();

      let self = w;
      let fn;
      if (/^[A-Za-z_$][\w$]*(\.[A-Za-z_$][\w$]*)*$/.test(name)) {
        const parts = name.split('.');
        fn = w;
        for (const p2 of parts) {
          self = fn;
          fn = fn == null ? undefined : fn[p2];
        }
      } else {
        fn = (0, eval)('(' + name + ')');
      }

      if (typeof fn !== 'function') {
        return '<undefined/>';
      }

      return toXML(fn.apply(self, args));
    } catch (e) {
      log('[ExternalInterface] ' + e.message);
      return '<undefined/>';
    }
  };

  const eiAdded = new Map(); // callback name -> the function put on o.eiTarget

  const eiAddCallback = (name) => {
    const t = o.eiTarget;
    if (!t) {
      return;
    }

    (t.__eiCbs || (t.__eiCbs = new Set())).add(name); // <reflashed-player>.callbacks
    if (t.dispatchEvent && typeof CustomEvent !== 'undefined') {
      t.dispatchEvent(new CustomEvent('reflashed-callback', { detail: { name } }));
    }

    t[name] = (...args) => {
      const req =
        '<invoke name="' +
        xmlEsc(name) +
        '" returntype="xml"><arguments>' +
        args.map((a) => toXML(a)).join('') +
        '</arguments></invoke>';

      const p = alloc(enc.encode(req + '\0'));
      let r;
      try {
        r = x.air_ei_callin(p);
      } finally {
        x.free(p);
      }

      return r ? fromXML(parseXML(str(r))) : undefined;
    };

    eiAdded.set(name, t[name]);
  };

  const jitStats = { n: 0, rejected: 0, merged: 0, modules: 0 };

  // Browsers give every wasm module its own pages of executable memory, and Firefox has room for some
  // 16,000 modules (fewer once optimized code joins in): one per ActionScript method is too many for a
  // large game, and past the limit methods stay in AIR's interpreter. So the bodies of every JIT_BATCH
  // methods are compiled again as one module, which takes over their table entries; the single modules
  // are then garbage. All modules number their types alike and import the same things
  // (jit/wasmback.cpp), so the bodies go in as they are.
  const JIT_BATCH = 256;
  const JIT_BATCH_BYTES = 4 << 20;

  let jitPending = [];
  let jitPendingBytes = 0;

  const jitInstance = (bytes) =>
    new WebAssembly.Instance(o.compile ? o.compile(bytes) : new WebAssembly.Module(bytes), {
      e: { m: mem, t: x.__indirect_function_table, sp: x.__stack_pointer, lj: x.__c_longjmp },
    }).exports;

  const leb = (n) => {
    const r = [];
    do {
      const c = n & 127;
      n >>>= 7;
      r.push(n ? c | 128 : c);
    } while (n);

    return r;
  };

  const jitSections = (b) => {
    // id -> payload
    const r = {};
    let i = 8;
    while (i < b.length) {
      const id = b[i++];
      let n = 0;
      let sh = 0;
      let c;
      do {
        c = b[i++];
        n |= (c & 127) << sh;
        sh += 7;
      } while (c & 128);

      r[id] = b.subarray(i, i + n);
      i += n;
    }

    return r;
  };

  const jitMerge = () => {
    const list = jitPending;
    jitPending = [];
    jitPendingBytes = 0;
    if (list.length < 2) {
      return;
    }

    try {
      const secs = list.map((m) => jitSections(m.bytes));
      const n = list.length;
      const count = leb(n);

      // each is a prefix of the longest
      const types = secs.reduce((a, s) => (s[1].length > a.length ? s[1] : a), secs[0][1]);

      const funcs = [...count];
      const exps = [...count];
      const bodies = [Uint8Array.from(count)];

      secs.forEach((s, i) => {
        funcs.push(...s[3].subarray(1));
        const nm = enc.encode('f' + i);
        exps.push(nm.length, ...nm, 0, ...leb(i));
        bodies.push(s[10].subarray(1));
      });

      const size = (l) => l.reduce((a, b) => a + b.length, 0);
      const parts = [Uint8Array.of(0, 97, 115, 109, 1, 0, 0, 0)];

      for (const [id, l] of [
        [1, [types]],
        [2, [secs[0][2]]],
        [3, [funcs]],
        [7, [exps]],
        [10, bodies],
      ]) {
        parts.push([id, ...leb(size(l))], ...l);
      }

      const out = new Uint8Array(size(parts));
      let o = 0;
      for (const p of parts) {
        out.set(p, o);
        o += p.length;
      }

      const e = jitInstance(out);
      const t = x.__indirect_function_table;

      list.forEach((m, i) => t.set(m.index, e['f' + i]));
      jitStats.merged += n;
      jitStats.modules -= n - 1;
    } catch (e) {
      log('[jit] merging ' + list.length + ' methods failed, they keep their own modules: ' + e.message);
    }
  };

  // LocalConnection between players: AIR keeps its LC registry and message slot in one 64528-byte block
  // per player (OsXLocalConnectionManager's in-process "shared memory"). Every player on the page shares
  // one master copy, and tabs of the same origin exchange changes over a BroadcastChannel. A player's
  // block is refreshed from the master when it takes the LC lock, and its changes (bytes that differ
  // from what it read) go back when it lets go.
  const lc = lcShared();
  let lcBase = null;
  if (o.lcTrace) {
    log('[lc] start, master ' + (lc.seg ? 'present' : 'none'));
  }

  // the browser's video decoder (host_vdec_*): whether it has one in hardware is asked once, before any
  // movie needs it
  const vdecs = new Map();
  const vdecPool = [];
  const vdecStats = { streams: 0, frames: 0 };

  let vdecIds = 0;
  let hwVideo =
    o.hwVideo === false || typeof VideoDecoder === 'undefined'
      ? false
      : o.hwVideo === 'any'
        ? 'no-preference'
        : 'prefer-hardware';
  if (hwVideo) {
    VideoDecoder.isConfigSupported({
      codec: 'avc1.4d401f',
      codedWidth: 1280,
      codedHeight: 720,
      hardwareAcceleration: hwVideo,
    }).then(
      (r) => {
        if (!r.supported) {
          hwVideo = false;
        }
      },
      () => {
        hwVideo = false;
      },
    );
  }

  // the decode thread sleeps while nothing is there
  const vdecWake = (v) => {
    if (v.co && !closed) {
      x.air_coro_wake(v.co);
    }
  };

  const vdecStart = (v) => {
    if (!v.dec) {
      v.dec = new VideoDecoder({ error: (e) => v.fail(e), output: (f) => vdecOutput(v, f) });
    }

    v.dec.configure(v.cfg);
  };

  // the picture goes back to the decoder at once: it has only a few
  const vdecOutput = async (v, f) => {
    const gen = v.gen;
    const pts = Math.round(f.timestamp / 1000);
    const nv12 = f.format === 'NV12';

    v.got = performance.now();
    v.sent = v.sent.filter((t) => t > pts);
    if (pts < v.minTs || v.failed) {
      f.close();
      vdecWake(v);
      return;
    }

    const r = {
      pts,
      w: f.visibleRect.width,
      h: f.visibleRect.height,
      nv12: +nv12,
      data: null,
      size: 0,
      lay: null,
    };

    v.ready.push(r);
    try {
      if (!nv12 && f.format !== 'I420') {
        noPlanes = true;
        throw new Error('picture format ' + f.format);
      }

      r.size = f.allocationSize();
      let b = vdecPool.pop();
      if (!b || b.length < r.size || b.length > 2 * r.size) {
        b = new Uint8Array(r.size);
      }

      const l = await f.copyTo(b);
      r.lay = [l[0].stride, l[1].stride, l[1].offset, nv12 ? 0 : l[2].offset];
      if (l[0].offset) {
        throw new Error('picture layout');
      }

      r.data = b;
    } catch (e) {
      if (gen === v.gen) {
        v.fail(e);
      }
    }

    f.close();
    if (gen === v.gen) {
      vdecWake(v);
    }
  };

  // the browser's H.264 encoder (host_venc_*), one for each published camera
  const vencs = new Map();

  const vencClose = (e) => {
    e.failed = true;
    try {
      if (e.enc && e.enc.state !== 'closed') {
        e.enc.close();
      }
    } catch (err) {
      /* closed by its own error */
    }
  };

  const vencFail = (e, err) => {
    if (e.failed) {
      return;
    }

    if (!e.head && e.tries.length) {
      e.n = 0;
      vencStart(e);
    } else {
      vencClose(e);
      log('[video] no H.264 encoder: ' + ((err && err.message) || err));
    }
  };

  const vencStart = (e) => {
    const cfg = e.tries.shift();

    const enc = (e.enc = new VideoEncoder({
      error: (err) => {
        if (e.enc === enc) {
          vencFail(e, err);
        }
      },
      output: (c, meta) => {
        if (e.enc !== enc || e.failed) {
          return;
        }

        const key = c.type === 'key';
        const time = Math.round(c.timestamp / 1000) + e.t0;
        const d = meta && meta.decoderConfig && meta.decoderConfig.description;

        // FLV: frame type and codec 7, then AVCDecoderConfigurationRecord (0) or NAL units (1),
        // composition time 0
        const add = (type, n, fill) => {
          const b = new Uint8Array(5 + n);
          b[0] = key ? 0x17 : 0x27;
          b[1] = type;
          fill(b.subarray(5));
          e.out.push({ time, data: b });
        };

        if (d) {
          const h =
            d instanceof ArrayBuffer
              ? new Uint8Array(d)
              : new Uint8Array(d.buffer, d.byteOffset, d.byteLength);

          const same = e.head && e.head.length === h.length && h.every((x, k) => x === e.head[k]);

          if (!same) {
            e.head = h.slice();
            add(0, h.length, (b) => b.set(h));
          }
        }

        if (e.head) {
          add(1, c.byteLength, (b) => c.copyTo(b));
        }
      },
    }));

    try {
      enc.configure(cfg);
    } catch (err) {
      vencFail(e, err);
    }
  };

  const audio = new Map();
  let audioIds = 0;
  let actx;
  let closed = false;
  // at the player's own rate, so the buffers join without being resampled one by one
  // everything goes through one volume control: setVolume, 0 to 1 (<reflashed-player>.volume)
  let master = null;
  let volume = 1;

  const output = (ac) => {
    if (!master) {
      master = ac.createGain();
      master.gain.value = volume;
      master.connect(ac.destination);
    }

    return master;
  };

  const setVolume = (v) => {
    volume = v;
    if (master) {
      master.gain.value = v;
    }
  };

  const audioCtx = () => {
    if (closed) {
      return null;
    }

    if (actx === undefined) {
      try {
        actx =
          o.audio === false || typeof AudioContext === 'undefined'
            ? null
            : new AudioContext({ sampleRate: 44100 });
      } catch (e) {
        actx = null;
      }

      if (actx && typeof document !== 'undefined') {
        for (const t of WAKE) {
          document.addEventListener(t, wake, true);
        }
      }
    }

    return actx;
  };

  // a context the browser would not start (autoplay blocked, a phone call on iOS): the sound goes on
  // unheard, on the page's clock, and is heard from where it is then as soon as the browser allows it,
  // at a click or key anywhere in the page (WAKE; when it was in the page around our frame there is no
  // event, only userActivation: audioNow)
  const WAKE = ['pointerdown', 'pointerup', 'touchend', 'keydown', 'visibilitychange'];

  const wake = () => {
    if (
      actx &&
      actx.state !== 'running' &&
      actx.state !== 'closed' &&
      [...audio.values()].some((s) => s.on)
    ) {
      actx.resume().catch(() => {});
    }
  };

  // called whenever a buffer has been heard: hidden pages get no animation frames, but these events on
  // time (airplayer.js)
  let onSound = null;

  const heard = () => {
    if (onSound && !closed) {
      onSound();
    }
  };

  // the sound clock: the AudioContext's while it runs, the page's while it is suspended (no user gesture
  // yet). When it switches, every stream's end time moves to the new clock's now: otherwise sound queued
  // on the page clock (seconds since the page opened) would count as still ahead on the AudioContext's
  // clock (seconds since it started) A context that says it runs while its time stands still (no sound
  // device, or one that was unplugged) does not count: the movie would wait for its sound for ever.
  let clockRunning = null;
  let acTime = -1;
  let acSince = 0;
  let tried = 0;

  const audioRuns = () => {
    const ac = audioCtx();
    const t = performance.now();

    if (!ac) {
      return false;
    }

    if (ac.state !== 'running') {
      acTime = -1;
      if (t - tried > 250 && navigator.userActivation && navigator.userActivation.hasBeenActive) {
        tried = t;
        wake();
      }

      return false;
    }

    if (ac.currentTime !== acTime) {
      acTime = ac.currentTime;
      acSince = t;
    }

    return t - acSince < 500;
  };

  const audioNow = () => {
    const ac = audioCtx();
    const run = audioRuns();
    const now = run ? ac.currentTime : performance.now() / 1000;

    if (run !== clockRunning) {
      if (clockRunning !== null) {
        for (const s of audio.values()) {
          s.end = now;
        }
      }

      clockRunning = run;
    }

    return now;
  };

  const env = {
    host_log: (p, n) => log('[NSLog] ' + dec.decode(u8().slice(p, p + n))),
    host_write: (fd, p, n) => {
      // SWF 5 traces bytes of the system code page
      const b = u8().slice(p, p + n);
      let s;
      try {
        s = strictUtf8.decode(b);
      } catch (e) {
        s = new TextDecoder('windows-1252').decode(b);
      }

      (o.out || ((f, t) => log(t)))(fd, s);
    },
    host_objc_unimpl: (c, w) => log(`[unimpl] ${str(c)} ${str(w)}`),
    host_objc_unrecognized: (c, s, meta) => {
      const m = `${meta ? '+' : '-'}[${str(c)} ${str(s)}]`;
      log('[unrecognized] ' + m);
      throw new Error('unrecognized selector ' + m);
    },
    host_objc_mutation: () => {
      throw new Error('collection mutated while enumerated');
    },
    // AVM1's question about a script that runs for 15 seconds. A frame that may not show dialogs answers
    // "no" at once: end the script then, for nothing else would. o.scriptStuck: a function to ask
    // instead (true: stop)
    host_kill_script: () => {
      if (o.scriptStuck) {
        return o.scriptStuck() ? 1 : 0;
      }

      if (typeof confirm !== 'function') {
        return 1;
      }

      const at = performance.now();

      const yes = confirm(
        'A script in this movie is causing Reflashed to run slowly. If it continues to run, your computer may become unresponsive. Do you want to abort the script?',
      );

      return yes || performance.now() - at < 50 ? 1 : 0;
    },
    host_now: () => performance.now() - t0,
    host_date: () => Date.now(),
    host_wake_at: () => {
      if (threaded) {
        kick();
      }
    },
    host_abort: (c) => {
      throw new Error('abort ' + c);
    },
    host_screen: (p) => {
      new Float32Array(mem.buffer, p, 3).set(o.screen || [1024, 768, 1]);
    },
    host_locale: (p, n) => putStr(p, n, (typeof navigator !== 'undefined' && navigator.language) || 'en-US'),
    // the visitor's system as Flash Player names it, and the screen in pixels (plat/desktop.c:
    // Capabilities)
    host_desktop: (p, n, sp) => {
      const nav = typeof navigator !== 'undefined' ? navigator : {};
      const ua = nav.userAgent || '';
      const d = o.desktop || {};

      const m = /Windows NT ([\d.]+)/.exec(ua);
      const mac = /Mac OS X (\d+[._]\d+(?:[._]\d+)?)/.exec(ua);

      const win = { 6.1: '7', 6.2: '8', 6.3: '8.1' };

      const sys =
        d.sys ||
        (m
          ? 'WIN'
          : mac || /iPhone|iPad/.test(ua)
            ? 'MAC'
            : /Linux|Android|CrOS|X11/.test(ua)
              ? 'LNX'
              : 'WIN');

      const os =
        d.os ||
        (sys === 'WIN'
          ? 'Windows ' + (win[m && m[1]] || '10')
          : sys === 'MAC'
            ? 'Mac OS ' + (mac ? mac[1].replace(/_/g, '.') : '10.15.7')
            : 'Linux');

      const s = typeof screen !== 'undefined' && screen.width ? screen : null;
      const r = (typeof devicePixelRatio !== 'undefined' && devicePixelRatio) || 1;

      new Int32Array(mem.buffer, sp, 2).set(
        d.screen || (s ? [Math.round(s.width * r), Math.round(s.height * r)] : [1024, 768]),
      );
      const b = new TextEncoder().encode(sys + '\0' + os.slice(0, 100) + '\0');
      if (b.length > n) {
        return 0;
      }

      u8().set(b, p);
      return b.length;
    },
    // flash.globalization (fw/CF.m's formatters): the browser's Intl data in the shape Windows gives
    // Flash Player
    host_locale_info: (l, p, n) => {
      putStr(p, n, localeInfo(str(l)).join('\x01'));
    },
    // Windows code pages (System.useCodePage, readMultiByte / writeMultiByte, SWF 5 text)
    host_decode: (cp, p, n, out, max) => {
      const l = codePage(cp);
      if (!l) {
        return -1;
      }

      const s = new TextDecoder(l).decode(u8().slice(p, p + n));
      if (out) {
        const w = new Uint16Array(mem.buffer, out, max);
        for (let i = 0; i < max; i++) {
          w[i] = s.charCodeAt(i);
        }
      }

      return s.length;
    },
    host_encode: (cp, p, n, loss, out, max) => {
      const l = codePage(cp);
      if (!l) {
        return -1;
      }

      const b = encodePage(l, new TextDecoder('utf-16le').decode(u8().slice(p, p + 2 * n)), loss);
      if (out) {
        u8().set(b.slice(0, max), out);
      }

      return b.length;
    },
    host_collate: (a, an, b, bn, flags, l) => {
      // CFCompareFlags: 1 no case, 64 numbers, 128 no accents, 256 no width
      const s = (q, k) => new TextDecoder('utf-16le').decode(u8().slice(q, q + 2 * k));
      let x = s(a, an);
      let y = s(b, bn);
      if (flags & 256) {
        x = x.normalize('NFKC');
        y = y.normalize('NFKC');
      }

      const o2 = {
        numeric: !!(flags & 64),
        sensitivity: ['variant', 'accent', 'case', 'base'][(flags & 1) | ((flags >> 6) & 2)],
      };

      let c;
      try {
        c = new Intl.Collator(str(l).replace(/_/g, '-').split('@')[0] || 'en-US', o2);
      } catch (e) {
        c = new Intl.Collator('en-US', o2);
      }

      // Windows sorts words: a hyphen or an apostrophe only counts when nothing else differs
      const w = (t) => t.replace(/['-]/g, '');
      return Math.sign(c.compare(w(x), w(y))) || Math.sign(x.length - w(x).length - (y.length - w(y).length));
    },
    // a file the app bundle lacks, fetched relative to the SWF's URL (plat/vfs.c): o.fetchSync(rel) ->
    // bytes or null
    host_bundle_fetch: (p, outp) => {
      const b = o.fetchSync ? o.fetchSync(str(p)) : null;
      if (!b) {
        return -1;
      }

      new Uint32Array(mem.buffer, outp, 1)[0] = alloc(b);
      return b.length;
    },
    // FileReference's dialogs (plat/filechooser.c): o.fileDialog({ kind: 'open' | 'multiple' | 'save',
    // name, filters: [{ description, extensions }], title })
    // -> a promise of [{ name, bytes, date }], of { name, write(bytes) } for 'save', or of null when the
    // user cancels
    host_file_dialog: (kind, np, tp) => {
      const n = str(np);
      const title = str(tp);
      const dir = `/fileref/${++fileDialogs}`;
      const clean = (s) => s.replace(/[\/\\\n]/g, '_') || '_';

      const done = (paths) => {
        if (!x.air_file_dialog_done) {
          return;
        }

        x.air_file_dialog_done(paths ? alloc(enc.encode(paths.map((p) => p + '\n').join('') + '\0')) : 0);
      };

      const q = {
        kind: ['open', 'save', 'multiple'][kind],
        name: kind === 1 ? n : '',
        title,
        filters:
          kind === 1
            ? []
            : n
                .split('\n')
                .filter(Boolean)
                .map((l) => {
                  const [description, e] = l.split('\t');
                  return {
                    description,
                    extensions: e
                      .split(/[;,]/)
                      .map((x) => x.trim())
                      .filter(Boolean),
                  };
                }),
      };

      Promise.resolve(o.fileDialog ? o.fileDialog(q) : null)
        .catch((e) => {
          log('[file] ' + e.message);
          return null;
        })
        .then((r) => {
          if (!r || (kind !== 1 && !r.length)) {
            return done(null);
          }

          const at = alloc(enc.encode(dir + '\0'));
          x.fw_vfs_mkdir(at);
          x.free(at);
          if (kind === 1) {
            const path = `${dir}/${clean(r.name)}`;
            saving.set(path, r.write);
            return done([path]);
          }

          done(
            r.map((f, i) => {
              const path =
                r.findIndex((g) => g.name === f.name) === i
                  ? `${dir}/${clean(f.name)}`
                  : `${dir}/${i}/${clean(f.name)}`;

              const pp = alloc(enc.encode(path + '\0'));

              held.push(f.bytes);
              x.fw_vfs_add_held(pp, held.length, f.bytes.length);
              if (f.date) {
                x.fw_vfs_set_times(pp, f.date);
              }

              x.free(pp);
              return path;
            }),
          );
        });
      return 1;
    },
    host_text_input: (on) => {
      if (o.textInput) {
        o.textInput(!!on);
      }
    },
    host_key_down: (c) => (keysDown.has(c) ? 1 : 0),
    host_key_toggled: (c) => (keysOn.has(c) ? 1 : 0),
    // SharedObject storage (plat/sostore.c): the site's limit in bytes (-2: none, -1: the user denied
    // it) for a movie URL, Flash Player's 100 KB when the page has no setting; a flush() over it asks
    // the user (o.storageRequest), who answers air_storage_answer
    host_storage_limit: (p, n) => {
      const u = dec.decode(u8().slice(p, p + n));
      const v = o.storageLimit ? o.storageLimit(u) : 100 * 1024;
      return v < 0 ? -2 : v || -1;
    },
    host_show_settings: (panel) => {
      if (o.showSettings) {
        setTimeout(() => o.showSettings(panel), 0);
      }
    },
    host_storage_request: (id, p, n, need, used) => {
      const url = dec.decode(u8().slice(p, p + n));
      let done = false;

      const answer = (ok) => {
        if (done) {
          return;
        }

        done = true;
        setTimeout(() => {
          try {
            x.air_storage_answer(id, ok ? 1 : 0);
          } catch (e) {
            log('[store] ' + e.message);
          }
        }, 0);
      };

      if (verbose) {
        log(`[store] ${url} asks for ${need} bytes (${used} used)`);
      }

      if (o.storageRequest) {
        o.storageRequest({ url, need, used, answer });
      } else {
        answer(false);
      }

      return 0;
    },
    // app:/<name> (the movie in AIR's app bundle) -> its web address: o.swfUrl for the main movie
    // (o.swfName), other files relative to it (plat/sandbox.c: loaderInfo.url / loaderURL)
    host_map_url: (p, n, out, cap) => {
      const u = dec.decode(u8().slice(p, p + n));
      const rest = decodeURI(u.replace(/^app:\/+/, ''));

      let r = u;
      try {
        r = !o.swfUrl ? u : rest === o.swfName ? o.swfUrl : new URL(rest, o.swfUrl).href;
      } catch (e) {
        r = u;
      }

      const b = enc.encode(r);
      if (b.length < cap) {
        u8().set(b, out);
        u8()[out + b.length] = 0;
      }

      return b.length;
    },
    host_vfs_changed: (p, what) => {
      const path = str(p);
      if (verbose) {
        log(`[vfs] ${['', 'write', 'remove', 'complete'][what]} ${path}`);
      }

      // complete
      if (what === 3) {
        if (saving.has(path)) {
          setTimeout(() => {
            const b = readFile(path);
            if (b) {
              saving.get(path)(b);
            }
          }, 0);
        }

        return;
      }

      if (
        !restoring &&
        store &&
        path.startsWith(HOME + '/') &&
        !/^\/(tmp|Library\/Caches)\//.test(path.slice(HOME.length))
      ) {
        dirty.set(path, what);
      }
    },
    // getURL / navigateToURL (plat/navigate.c): the address, the target window, POST data or null, and
    // its headers
    host_navigate: (p, win, post, n, h) => {
      const u = str(p);
      const w = win ? str(win) : '';

      log('[openURL] ' + u);
      if (verbose) {
        log('[openURL] window "' + w + '"' + (n >= 0 ? ', POST ' + n : ''));
      }

      if (o.openURL) {
        o.openURL(u, w || '_self', n >= 0 ? u8().slice(post, post + n) : null, h ? str(h) : '');
      }

      return 1;
    },
    host_page_param: (which, p, n) => {
      const v = o.pageParam ? o.pageParam(which) : '';
      if (!v) {
        return 0;
      }

      const b = enc.encode(v);
      if (b.length >= n) {
        return 0;
      }

      u8().set(b, p);
      u8()[p + b.length] = 0;
      return b.length;
    },
    host_open_url: (p) => {
      const u = str(p);
      log('[openURL] ' + u);
      if (o.openURL) {
        o.openURL(u);
      }

      return 1;
    },
    host_set_status: () => {},
    host_fullscreen: (on) => {
      isFull = !!on;
      if (o.fullscreen) {
        o.fullscreen(!!on);
      }
    },
    host_fscommand: (n, a, projector) => {
      if (o.fscommand) {
        o.fscommand(str(n), str(a), !!projector);
      }
    },
    host_tz_offset: (ms) => -new Date(ms).getTimezoneOffset() * 60,
    // the time zone as Windows describes it, for plat/timezone.c: [minute it was read, standard offset
    // in minutes, then the month, weekday, week (5: last) and minute of the day (old local time)
    // daylight saving starts and ends]
    host_tz_rule: (p) => {
      const now = (Date.now() / 6e4) | 0;
      const m = new Int32Array(mem.buffer, p, 10);

      if (m[0] === now) {
        return;
      }

      const y = new Date().getFullYear();
      const off = (t) => -new Date(t).getTimezoneOffset();
      const a = Date.UTC(y, 0, 1);
      const z = Date.UTC(y + 1, 0, 1);
      const cuts = [];

      m.fill(0);
      m[0] = now;
      let std = Infinity;
      for (let t = a; t < z; t += 864e5) {
        std = Math.min(std, off(t));
        if (off(t) === off(t + 864e5)) {
          continue;
        }

        let lo = t;
        let hi = t + 864e5;
        while (hi - lo > 6e4) {
          const c = lo + Math.floor((hi - lo) / 12e4) * 6e4;
          if (off(c) === off(t)) {
            lo = c;
          } else {
            hi = c;
          }
        }

        cuts.push([hi, off(t), off(hi)]);
      }

      m[1] = std;
      // Windows' player ignores any other daylight saving
      if (cuts.length !== 2 || Math.abs(cuts[0][2] - cuts[0][1]) !== 60 || cuts[0][1] !== cuts[1][2]) {
        return;
      }

      for (const [t, from, to] of cuts) {
        const d = new Date(t + from * 6e4);
        const k = to > from ? 2 : 6;
        const day = d.getUTCDate();
        const last = new Date(Date.UTC(y, d.getUTCMonth() + 1, 0)).getUTCDate();

        m[k] = d.getUTCMonth() + 1;
        m[k + 1] = d.getUTCDay();
        m[k + 2] = day + 7 > last ? 5 : Math.ceil(day / 7);
        m[k + 3] = d.getUTCHours() * 60 + d.getUTCMinutes();
      }
    },
    host_tz_dst: (ms) => {
      const d = new Date(ms);
      const j = new Date(d.getFullYear(), 0, 1);
      const u = new Date(d.getFullYear(), 6, 1);

      return d.getTimezoneOffset() < Math.max(j.getTimezoneOffset(), u.getTimezoneOffset()) ? 1 : 0;
    },
    host_parse_float: (p) =>
      Number(
        str(p)
          .replace(/^\s*\+/, '')
          .replace(/^(-?)inf(inity)?$/i, '$1Infinity')
          .replace(/^-?nan.*$/i, 'NaN'),
      ),
    host_random: (p, n) => {
      crypto.getRandomValues(u8().subarray(p, p + n));
    },
    // clipboard (the page's own copy; the system clipboard needs a user gesture), alerts, text
    // measurement
    host_clipboard_get: (p, n) => {
      putStr(p, n, clip);
      return enc.encode(clip).length;
    },
    host_clipboard_set: (p) => {
      clip = str(p);
      if (typeof navigator !== 'undefined' && navigator.clipboard) {
        navigator.clipboard.writeText(clip).catch(() => {});
      }
    },
    host_alert: (t, m, b) => {
      log(`[alert] ${str(t)}: ${str(m)} [${str(b)}]`);
      return 0;
    },
    host_text_width: (f, size, p) =>
      o.textWidth ? o.textWidth(str(f), size, str(p)) : str(p).length * size * 0.55,
    host_font_metrics: (f, size, out) => {
      new Float32Array(mem.buffer, out, 3).set([size * 0.93, size * 0.24, size * 1.17]);
    },
    // images: PNG decoded here; formats this host can't decode synchronously report failure
    host_image_decode: (p, n, wh) => {
      const img = decodePNG(u8().slice(p, p + n));
      if (!img) {
        return 0;
      }

      images.set(++imageId, img);
      new Int32Array(mem.buffer, wh, 2).set([img.w, img.h]);
      return imageId;
    },
    host_image_pixels: (id, out) => {
      const img = images.get(id);
      u8().set(img.px, out);
      images.delete(id);
    },
    host_png_encode: (p, w, h, outp) => {
      const png = encodePNG(u8().slice(p, p + w * h * 4), w, h);
      new Uint32Array(mem.buffer, outp, 1)[0] = alloc(png);
      return png.length;
    },
    host_save_image: (p, n) => {
      const b = u8().slice(p, p + n);
      if (o.saveFile) {
        o.saveFile(`photo-${Date.now()}.png`, b);
      }
    },
    // fonts: TrueType tables by family name; glyph drawing for CGContext text (device text drawn through
    // CoreGraphics)
    host_font_tags: (f, out, max) => {
      const t = fontTables(str(f));
      const tags = [...t.keys()].slice(0, max);
      new Uint32Array(mem.buffer, out, tags.length).set(tags);
      return tags.length;
    },
    host_font_table: (f, tag, outp) => {
      const b = fontTables(str(f)).get(tag >>> 0);
      if (!b) {
        return 0;
      }

      new Uint32Array(mem.buffer, outp, 1)[0] = alloc(b);
      return b.length;
    },
    host_glyphs: (f, size, g, xyp, n, mp, r, gg, b, a, px, w, h, stride) => {
      if (!glyphs) {
        return;
      }

      const buf = mem.buffer;
      glyphs.draw(
        mem,
        str(f),
        size,
        new Uint16Array(buf, g, n).slice(),
        new Float32Array(buf, xyp, 2 * n).slice(),
        new Float32Array(buf, mp, 4).slice(),
        [r, gg, b, a],
        px,
        w,
        h,
        stride,
      );
    },
    // HTTP over fetch: each request runs async; the wasm side polls state, headers and body bytes
    host_http_start: (m, u, h, body, len) => {
      const id = ++httpId;
      const r = { state: 0, status: 0, url: str(u), headers: '', chunks: [], len: -1, err: 0 };

      http.set(id, r);

      const headers = {};
      const noCookies = /^x-fw-no-cookies:/im.test(str(h));

      for (const line of str(h).split('\n')) {
        const i = line.indexOf(':');
        if (i > 0 && !/^x-fw-/i.test(line)) {
          headers[line.slice(0, i)] = line.slice(i + 1).trim();
        }
      }

      const method = str(m);
      const init = { method, headers, redirect: 'follow', credentials: noCookies ? 'omit' : 'include' };

      if (len && method !== 'GET' && method !== 'HEAD') {
        init.body = u8().slice(body, body + len);
      }

      if (verbose) {
        log(`[http] ${method} ${r.url}`);
      }

      // a server that lets any page read its files (Access-Control-Allow-Origin: *) does so only without
      // cookies
      const go = o.fetch || fetch;
      const at = o.rewriteUrl ? o.rewriteUrl(r.url) : r.url;
      const here = globalThis.location;

      // the browser sends its own User-Agent, as for the plug-in; a header of the player's own would
      // make the browser ask the other site first (a CORS preflight), which a server that only says
      // "Access-Control-Allow-Origin: *" does not answer
      const other = here && new URL(at, here.href).origin !== here.origin;
      for (const k of Object.keys(headers)) {
        if (/^user-agent$/i.test(k) || (other && /^x-flash-version$/i.test(k))) {
          delete headers[k];
        }
      }

      go(at, init)
        .catch((e) => {
          if (o.fetch || !here || !/^(GET|HEAD)$/.test(method) || init.credentials === 'omit' || !other) {
            throw e;
          }

          return go(at, { ...init, credentials: 'omit' });
        })
        .then(async (res) => {
          r.status = res.status;
          if (!o.rewriteUrl) {
            r.url = res.url || r.url;
          }

          r.headers = [...res.headers].map(([k, v]) => `${k}: ${v}`).join('\n');
          r.len = +(res.headers.get('content-length') ?? -1);
          r.state = 1;
          if (res.body) {
            const rd = res.body.getReader();
            for (;;) {
              const { done, value } = await rd.read();
              if (done) {
                break;
              }

              r.chunks.push(value);
            }
          }

          r.state = 2;
        })
        .catch((e) => {
          r.state = 3;
          const c = String(e.cause?.code || '');
          r.err = /ENOTFOUND|EAI_AGAIN/.test(c) ? -1003 : /ECONNREFUSED/.test(c) ? -1004 : -1005;
          if (verbose) {
            log('[http] failed ' + r.url + ' ' + (c || e.message));
          }
        });
      return id;
    },
    host_http_state: (id) => http.get(id)?.state ?? 3,
    host_http_status: (id) => http.get(id)?.status ?? 0,
    host_http_text: (id, what, p, n) => {
      const r = http.get(id);
      const t = r ? (what ? r.headers : r.url) : '';
      if (p) {
        putStr(p, n, t);
      }

      return enc.encode(t).length;
    },
    host_http_read: (id, p, n) => {
      const r = http.get(id);
      if (!r) {
        return 0;
      }

      if (!p) {
        return r.chunks.reduce((a, c) => a + c.length, 0);
      }

      return take(r, p, n);
    },
    host_http_error: (id) => http.get(id)?.err || -1005,
    host_http_length: (id) => http.get(id)?.len ?? -1,
    host_http_close: (id) => {
      http.delete(id);
    },
    // TCP over WebSockets (plat/sock.c). o.socketProxy says where: a URL with {host}, {port} and {tls}
    // (1 or 0) in it, a list [{ host, port, proxyUrl }] ("*" or nothing: any), or a function (host,
    // port, tls) giving a URL, a WebSocket or null
    host_sock_open: (h, port, tls) => {
      const host = str(h);
      const id = ++sockIds;
      const k = { st: 0, chunks: [], ws: null };

      let to = null;
      try {
        const p = o.socketProxy;

        const any = (a, b) =>
          a === undefined || a === null || a === '*' || String(a).toLowerCase() === String(b).toLowerCase();

        if (typeof p === 'function') {
          to = p(host, port, !!tls);
        } else if (typeof p === 'string') {
          to = p;
        } else {
          for (const e of p || []) {
            if (any(e.host, host) && any(e.port, port)) {
              to = e.proxyUrl;
              break;
            }
          }
        }

        if (typeof to === 'string') {
          to = new WebSocket(
            new URL(
              to.replace(/\{(host|port|tls)\}/g, (m, w) =>
                encodeURIComponent({ host, port, tls: tls ? 1 : 0 }[w]),
              ),
              location.href,
            ).href.replace(/^http/, 'ws'),
          );
        }
      } catch (e) {
        log('[socket] ' + e.message);
        to = null;
      }

      if (!to) {
        log(`[socket] no proxy for ${host}:${port}`);
        return 0;
      }

      if (o.sockLog || verbose) {
        log(`[socket] ${host}:${port}${tls ? ' (TLS)' : ''} by ${to.url || 'the page'}`);
      }

      k.ws = to;
      to.binaryType = 'arraybuffer';
      socks.set(id, k);
      to.onopen = () => {
        if (!k.st) {
          k.st = 1;
          k.was = true;
        }
      };

      to.onmessage = (e) => {
        const b = typeof e.data === 'string' ? enc.encode(e.data) : new Uint8Array(e.data);
        if (b.length) {
          k.chunks.push(b);
        }
      };

      to.onclose = to.onerror = () => {
        k.st = 2;
      };

      if (to.readyState === 1) {
        to.onopen();
      }

      return id;
    },
    host_sock_state: (id) => {
      const k = socks.get(id);
      return !k ? 2 : k.st === 2 && k.was ? 3 : k.st;
    },
    host_sock_avail: (id) => {
      const k = socks.get(id);
      return !k ? -1 : k.chunks.length ? k.chunks.reduce((a, c) => a + c.length, 0) : k.st === 2 ? -1 : 0;
    },
    host_sock_send: (id, p, n) => {
      const k = socks.get(id);
      if (!k || k.st !== 1) {
        return -1;
      }

      // as a socket whose buffer is full
      if ((k.ws.bufferedAmount || 0) > 1 << 22) {
        return 0;
      }

      k.ws.send(u8().slice(p, p + n));
      return n;
    },
    host_sock_recv: (id, p, n) => take(socks.get(id), p, n),
    host_sock_close: (id) => {
      const k = socks.get(id);
      socks.delete(id);
      if (k) {
        k.ws.onmessage = k.ws.onclose = k.ws.onerror = k.ws.onopen = null;
        try {
          k.ws.close();
        } catch (e) {
          /* closed */
        }
      }
    },
    host_online: () => (typeof navigator !== 'undefined' && navigator.onLine === false ? 0 : 1),
    // H.264 on the browser's decoder (ff/airff.c h264_hw*): WebCodecs, only when it decodes in hardware
    // (o.hwVideo: 'any' takes whatever decoder the browser has, false none). Pictures are copied out as
    // they arrive and wait in `ready` for the decode thread; whatever goes wrong ends in `failed`, and
    // FFmpeg takes over
    host_vdec_open: () => {
      if (!hwVideo || noPlanes) {
        return 0;
      }

      const v = {
        dec: null,
        cfg: null,
        ready: [],
        sent: [],
        got: performance.now(),
        minTs: -Infinity,
        gen: 0,
        ended: false,
        done: false,
        failed: null,
        co: 0,
      };

      v.fail = (e) => {
        if (!v.failed) {
          v.failed = e || new Error('decoder');
          vdecWake(v);
          log('[video] back to FFmpeg: ' + (v.failed.message || v.failed));
        }
      };

      const id = ++vdecIds;
      vdecs.set(id, v);
      vdecStats.streams++;
      return id;
    },
    host_vdec_config: (id, p, n) => {
      const v = vdecs.get(id);
      const d = u8().slice(p, p + n);
      const hex = (b) => b.toString(16).padStart(2, '0');

      v.cfg = {
        codec: 'avc1.' + hex(d[1]) + hex(d[2]) + hex(d[3]),
        description: d,
        hardwareAcceleration: hwVideo,
      };
      // Baseline: nothing to reorder
      if (d[1] === 66) {
        v.cfg.optimizeForLatency = true;
      }

      try {
        if (v.dec) {
          v.dec.flush().catch(() => {});
        }

        vdecStart(v);
      } catch (e) {
        v.fail(e);
      }
    },
    host_vdec_send: (id, p, n, pts, key) => {
      const v = vdecs.get(id);
      if (v.failed) {
        return;
      }

      v.ended = v.done = false;
      v.sent.push(pts);
      if (v.sent.length === 1) {
        v.got = performance.now();
      }

      try {
        v.dec.decode(
          new EncodedVideoChunk({
            type: key ? 'key' : 'delta',
            timestamp: pts * 1000,
            data: new Uint8Array(mem.buffer, p, n),
          }),
        );
      } catch (e) {
        v.fail(e);
      }
    },
    // a few finished pictures at most wait here, and the decoder has what it needs to put them in order
    host_vdec_room: (id, dpb) => {
      const v = vdecs.get(id);
      if (v.failed) {
        return 0;
      }

      if (v.ready.length < 4 && v.sent.length < dpb + 12) {
        return 1;
      }

      if (!v.ready.length && performance.now() - v.got > 2000) {
        v.fail(new Error('no pictures'));
      }

      return 0;
    },
    host_vdec_take: (id, info, co) => {
      const v = vdecs.get(id);
      v.co = co;
      const f = v.ready[0];
      if (f && f.data) {
        new Int32Array(mem.buffer).set([f.pts, f.w, f.h, f.nv12, ...f.lay, f.size], info >> 2);
        return 1;
      }

      return v.failed ? -1 : v.done && !f ? 2 : 0;
    },
    host_vdec_copy: (id, to) => {
      const v = vdecs.get(id);
      const f = v.ready.shift();

      u8().set(f.data.subarray(0, f.size), to);
      vdecPool.push(f.data);
      if (vdecPool.length > 8) {
        vdecPool.shift();
      }

      vdecStats.frames++;
    },
    host_vdec_end: (id) => {
      const v = vdecs.get(id);
      const g = v.gen;

      if (v.failed) {
        return;
      }

      v.ended = true;
      v.dec
        .flush()
        .then(() => {
          if (g === v.gen && v.ended) {
            v.done = true;
            vdecWake(v);
          }
        })
        .catch(() => {});
    },
    host_vdec_seek: (id, minTs) => {
      const v = vdecs.get(id);
      v.minTs = minTs;
      v.gen++;
      v.ready = [];
      v.sent = [];
      v.ended = v.done = false;
      if (v.failed) {
        return;
      }

      try {
        v.dec.reset();
        v.dec.configure(v.cfg);
      } catch (e) {
        v.fail(e);
      }
    },
    host_vdec_close: (id) => {
      const v = vdecs.get(id);
      vdecs.delete(id);
      if (!v) {
        return;
      }

      v.gen++;
      v.failed = v.failed || true;
      try {
        if (v.dec && v.dec.state !== 'closed') {
          v.dec.close();
        }
      } catch (e) {
        /* closed by its own error */
      }
    },
    // A published camera in H.264 (plat/h264pub.c), on the browser's encoder (WebCodecs). `v` is the
    // player's VideoState {camera, w, h, fps, pixels (BGRA, the bottom row first), bytes a pixel}.
    // Messages wait in `out` as FLV tag bodies. Returns 0 where there is no encoder: the player then
    // sends Sorenson H.263, as it does without H264VideoStreamSettings
    host_venc_frame: (who, profile, level, v, interval, bandwidth, quality, time) => {
      const i = new Int32Array(mem.buffer, v, 6);
      const w = i[1];
      const h = i[2];
      const fps = new Float32Array(mem.buffer, v, 4)[3] || 15;
      const W = w & ~1;
      const H = h & ~1;

      if (typeof VideoEncoder === 'undefined' || i[5] !== 4 || W < 2 || H < 2) {
        return 0;
      }

      const want = [str(profile), str(level), w, h, fps, interval, bandwidth, quality].join();
      let e = vencs.get(who);
      if (!e || (e.want !== want && !e.failed)) {
        if (e) {
          vencClose(e);
        }

        e = {
          want,
          enc: null,
          out: [],
          head: null,
          n: 0,
          tries: null,
          failed: false,
          row: null,
          cfg: null,
        };

        const idc = /main/i.test(str(profile)) ? '4d40' : '42e0';
        const hex = (n) => n.toString(16).padStart(2, '0');
        const mbs = ((W + 15) >> 4) * ((H + 15) >> 4);

        // the level asked for, or the lowest that holds the picture (H.264 table A-1: macroblocks in a
        // picture and in a second)
        const need = [
          [10, 99, 1485],
          [11, 396, 3000],
          [12, 396, 6000],
          [13, 396, 11880],
          [21, 792, 19800],
          [22, 1620, 20250],
          [30, 1620, 40500],
          [31, 3600, 108000],
          [32, 5120, 216000],
          [40, 8192, 245760],
          [50, 22080, 589824],
          [51, 36864, 983040],
        ].find((l) => mbs <= l[1] && mbs * fps <= l[2]) || [51];

        const levels = [
          Math.max(Math.round(parseFloat(str(level).replace(/b$/i, '')) * 10) || 0, need[0]),
          31,
          51,
        ].filter((l, k, a) => l >= need[0] && a.indexOf(l) === k);

        // the camera's bandwidth in bytes a second; 0 = whatever its quality (0 to 100) takes
        const bitrate = Math.round(
          bandwidth > 0 ? bandwidth * 8 : W * H * fps * 0.12 * Math.pow(2, ((quality || 80) - 80) / 20),
        );

        e.tries = levels.map((l) => ({
          codec: 'avc1.' + idc + hex(l),
          width: W,
          height: H,
          bitrate,
          framerate: fps,
          latencyMode: 'realtime',
          bitrateMode: bandwidth > 0 ? 'constant' : 'variable',
          avc: { format: 'avc' },
        }));
        vencs.set(who, e);
        vencStart(e);
      }

      if (e.failed) {
        return 0;
      }

      // the encoder is behind: this picture is dropped
      if (e.enc.encodeQueueSize > 2) {
        return 1;
      }

      const src = i[4];
      const n = w * 4;
      const b = e.row || (e.row = new Uint8Array(W * H * 4));
      const m = u8();

      for (let y = 0; y < H; y++) {
        const at = src + (h - 1 - y) * n;
        b.set(m.subarray(at, at + W * 4), y * W * 4);
      }

      try {
        const f = new VideoFrame(b, {
          format: 'BGRX',
          codedWidth: W,
          codedHeight: H,
          timestamp: (e.t0 === undefined ? ((e.t0 = time), 0) : time - e.t0) * 1000,
        });

        e.enc.encode(f, { keyFrame: e.n++ % Math.max(interval, 1) === 0 });
        f.close();
      } catch (err) {
        vencFail(e, err);
        return e.failed ? 0 : 1;
      }

      return 1;
    },
    host_venc_next: (who, time) => {
      const e = vencs.get(who);
      if (!e || (e.failed && !e.out.length)) {
        return -1;
      }

      if (!e.out.length) {
        return 0;
      }

      new Int32Array(mem.buffer, time, 1)[0] = e.out[0].time;
      return e.out[0].data.length;
    },
    host_venc_take: (who, to) => {
      const m = vencs.get(who).out.shift();
      u8().set(m.data, to);
    },
    host_venc_close: (who) => {
      const e = vencs.get(who);
      vencs.delete(who);
      if (e) {
        vencClose(e);
      }
    },
    // Audio Queue output (objc/fw/Audio.m): each stream schedules AudioBuffers back to back on one
    // AudioContext; without a running context (no Web Audio, or autoplay blocked) the wall clock stands
    // in, so the queue drains at the real rate and the player's sound timing still advances
    host_audio_open: (rate, ch) => {
      const id = ++audioIds;
      audio.set(id, { rate, ch, end: 0, on: 0, vol: 1, gain: null });
      return id;
    },
    host_audio_write: (id, p, frames, fmt) => {
      const s = audio.get(id);
      if (!s) {
        return;
      }

      const now = audioNow();
      if (s.end < now) {
        s.end = now;
      }

      const ac = audioCtx();
      if (clockRunning) {
        const b = ac.createBuffer(s.ch, frames, s.rate);
        const n = frames * s.ch;

        const src =
          fmt === 1
            ? new Float32Array(mem.buffer, p, n)
            : fmt === 2
              ? new Int32Array(mem.buffer, p, n)
              : fmt === 3
                ? new Uint8Array(mem.buffer, p, n)
                : new Int16Array(mem.buffer, p, n);

        const k = fmt === 1 ? 1 : fmt === 2 ? 1 / 2147483648 : fmt === 3 ? 1 / 128 : 1 / 32768;
        const off = fmt === 3 ? 128 : 0;

        for (let c = 0; c < s.ch; c++) {
          const d = b.getChannelData(c);
          for (let i = 0; i < frames; i++) {
            d[i] = (src[i * s.ch + c] - off) * k;
          }
        }

        if (!s.gain) {
          s.gain = ac.createGain();
          s.gain.connect(output(ac));
        }

        s.gain.gain.value = s.vol;
        const n2 = ac.createBufferSource();
        n2.buffer = b;
        n2.connect(s.gain);
        n2.onended = heard;
        n2.start(s.end);
      }

      s.end += frames / s.rate;
      if (airgl) {
        airgl.stats.audioFrames = (airgl.stats.audioFrames || 0) + frames;
      }
    },
    host_audio_ahead: (id) => {
      const s = audio.get(id);
      return s ? Math.max(0, s.end - audioNow()) : 0;
    },
    host_audio_run: (id, on) => {
      const s = audio.get(id);
      if (s) {
        s.on = on;
      }

      const ac = audioCtx();
      if (on && ac && ac.state === 'suspended') {
        ac.resume().catch(() => {});
      }
    },
    host_audio_volume: (id, v) => {
      const s = audio.get(id);
      if (s) {
        s.vol = v;
        if (s.gain) {
          s.gain.gain.value = v;
        }
      }
    },
    host_audio_close: (id) => {
      const s = audio.get(id);
      if (s && s.gain) {
        s.gain.disconnect();
      }

      audio.delete(id);
    },
    // the AS3 JIT (reflashed/jit): one compiled method is a small wasm module sharing memory, table, stack
    // pointer and the longjmp tag; it goes into the table and its index is the method's entry point
    host_jit_compile: (p, n) => {
      try {
        const bytes = new Uint8Array(mem.buffer, p, n).slice();
        const t = x.__indirect_function_table;

        let f;
        // out of room: merge what there is, try again
        try {
          f = jitInstance(bytes).f;
        } catch (e) {
          if (jitPending.length < 2) {
            throw e;
          }

          jitMerge();
          f = jitInstance(bytes).f;
        }

        const i = t.grow(1);
        t.set(i, f);
        jitStats.n++;
        jitStats.modules++;
        jitPending.push({ index: i, bytes });
        jitPendingBytes += n;
        if (jitPending.length >= JIT_BATCH || jitPendingBytes >= JIT_BATCH_BYTES) {
          jitMerge();
        }

        return i;
      } catch (e) {
        jitStats.rejected++;
        log('[jit] wasm rejected: ' + e.message);
        return 0;
      }
    },
    host_ei_callout: (p, n) => {
      eiResult = o.scriptAccess === false ? '<undefined/>' : eiCallOut(dec.decode(u8().slice(p, p + n)));
      return enc.encode(eiResult).length;
    },
    host_ei_eval: (p, n) => {
      eiResult = '';
      if (o.scriptAccess !== false) {
        try {
          const r = (0, eval)(dec.decode(u8().slice(p, p + n)));
          eiResult = r == null ? '' : String(r);
        } catch (e) {}
      }

      return enc.encode(eiResult).length;
    },
    host_lc_sync: (dir, p, n) => {
      const m = u8().subarray(p, p + n);
      if (dir === 0) {
        if (lc.seg && lc.seg.length === n) {
          m.set(lc.seg);
        } else if (!lc.seg) {
          lc.created(m);
        }

        lcBase = m.slice();
        return;
      }

      if (!lcBase || lcBase.length !== n) {
        return;
      }

      const r = [];
      for (let i = 0; i < n; i++) {
        if (m[i] === lcBase[i]) {
          continue;
        }

        let j = i + 1;
        while (j < n && m[j] !== lcBase[j]) {
          j++;
        }

        r.push([i, m.slice(i, j)]);
        i = j;
      }

      lcBase = null;
      if (!r.length) {
        return;
      }

      if (o.lcTrace) {
        log(
          '[lc] push ' +
            r
              .map(
                ([a, b]) =>
                  a + ':' + b.length + ':' + dec.decode(b.filter((c) => c >= 32 && c < 127)).slice(0, 40),
              )
              .join(' | '),
        );
      }

      if (!lc.seg || lc.seg.length !== n) {
        lc.created(m);
      } else {
        for (const [off, b] of r) {
          lc.seg.set(b, off);
        }
      }

      if (lc.ch) {
        lc.ch.postMessage({ t: 'diff', n, r });
      }
    },
    // FlashVars for the root movie (o.flashVars: "a=1&b=2" or an object), as an <embed>'s FlashVars
    // attribute
    host_flashvars: (p, n) => {
      const fv = o.flashVars;
      if (verbose) {
        log('[flashvars] ' + JSON.stringify(fv));
      }

      if (!fv) {
        return 0;
      }

      const t =
        typeof fv === 'string'
          ? fv
          : Object.entries(fv)
              .map(([k, v]) => encodeURIComponent(k) + '=' + encodeURIComponent(v))
              .join('&');

      putStr(p, n, t);
      return Math.min(enc.encode(t).length, n - 1);
    },
    host_lc_ticks: () => Math.floor(Date.now() * 0.06) >>> 0,
    host_ei_result: (p, n) => {
      u8().set(enc.encode(eiResult).subarray(0, n), p);
    },
    // the mouse cursor (plat/cursor.c): WindowCursorType -> CSS
    host_file_read: (id, pos, p, n) => {
      let b = held[id - 1];
      if (!b) {
        b = o.swfAgain() || new Uint8Array(0);
        log('the movie is read again: fetched again');
      }

      u8().set(b.subarray(pos, pos + n), p);
      // read to its end: the player has its own copy now
      if (id === movieHeld && o.swfAgain) {
        held[id - 1] = pos + n >= b.length ? null : b;
      }
    },
    host_cursor: (t) => {
      clearInterval(cursorTimer);
      if (!o.canvas) {
        return;
      }

      const own = cursors.get(t - 100);

      const css = (f) => {
        o.canvas.style.cursor = f || { 0: 'none', 2: 'pointer', 3: 'grab', 4: 'text' }[t] || 'default';
      };

      let i = 0;
      css(own && own.frames[0]);
      if (own && own.frames.length > 1 && own.fps > 0) {
        cursorTimer = setInterval(
          () => css(own.frames[(i = (i + 1) % own.frames.length)]),
          1000 / Math.min(own.fps, 60),
        );
      }
    },
    // Mouse.registerCursor: one frame of the movie's own cursor n, straight ARGB
    host_cursor_image: (n, frame, frames, w, h, p, hx, hy, fps) => {
      if (!o.canvas) {
        return;
      }

      if (!frame || !cursors.has(n)) {
        cursors.set(n, { frames: [], fps });
      }

      const c = document.createElement('canvas');
      c.width = w;
      c.height = h;

      const g = c.getContext('2d');
      const im = g.createImageData(w, h);
      const s = u8();

      for (let i = 0; i < w * h * 4; i += 4) {
        im.data[i] = s[p + i + 2];
        im.data[i + 1] = s[p + i + 1];
        im.data[i + 2] = s[p + i];
        im.data[i + 3] = s[p + i + 3];
      }

      g.putImageData(im, 0, 0);
      cursors.get(n).frames[frame] =
        `url(${c.toDataURL()}) ${Math.max(0, Math.min(w - 1, hx))} ${Math.max(0, Math.min(h - 1, hy))}, default`;
    },
    host_ei_object_id: (p, n) => {
      const id = o.objectId ?? (o.canvas && o.canvas.id) ?? '';
      if (!id) {
        return 0;
      }

      putStr(p, n, id);
      return Math.min(enc.encode(id).length, n - 1);
    },
    host_ei_add_callback: (p, n) => eiAddCallback(dec.decode(u8().slice(p, p + n))),
    // OpenGL ES on the page's WebGL2 context
    host_gl: (n, a) => airgl.call(n, a),
    host_gl_drawable: (w, h) => airgl.drawable(w, h),
    host_gl_present: () => airgl.present(),
    // ActionScript workers (plat/green.c): threads on wasm stacks of their own
    host_threads: () =>
      o.workers !== false &&
      typeof WebAssembly.Suspending === 'function' &&
      typeof WebAssembly.promising === 'function'
        ? 1
        : 0,
    host_thread_code: () => {
      if (o.workers !== false && typeof WebAssembly.Suspending === 'function') {
        waitable = true;
        trial = -1;
      }
    },
    host_thread_new: (id) => {
      threaded = true;
      fresh.add(id);
      kick();
    },
    host_thread_wake: () => {
      kick();
    },
    host_suspend: 0,
    // EAGAIN: one thread
    host_thread_create: (f, arg) => {
      if (o.onThread) {
        o.onThread(f, arg);
      }

      return 35;
    },
    host_trace: (p) => {
      const k = str(p);
      const c = (traceCount.get(k) || 0) + 1;
      traceCount.set(k, c);
      if (
        c <= (o.traceN || 3) ||
        (o.traceAfter && performance.now() - t0 > o.traceAfter && lateLines++ < 4000)
      ) {
        log('[fn] ' + k);
        if (airgl && airgl.stats.log) {
          airgl.stats.log.push('[fn] ' + k);
        }
      }
    },
    air_asm_trap: (id) => {
      throw new Error('ARM asm with no port, id ' + id);
    },
  };

  for (const f of ['sin', 'cos', 'tan', 'asin', 'acos', 'atan', 'exp', 'log']) {
    env['m_' + f] = Math[f];
  }

  env.m_atan2 = Math.atan2;
  env.m_pow = Math.pow;
  env.m_fmod = (a, b) => a % b;

  // cameras and microphones
  const capture = makeAIRCapture({
    u8,
    log: verbose ? log : () => {},
    privacy: o.privacy || (() => 'ask'),
    ask: o.askPrivacy,
    prompt: o.capturePrompt,
    setting: o.setting,
  });

  Object.assign(env, capture.env);

  // the page is not kept waiting long for the list of devices
  const captureReady = () =>
    capture ? Promise.race([capture.ready, new Promise((ok) => setTimeout(ok, 300))]) : null;

  const imports = {
    env: new Proxy(env, {
      get: (t, k) =>
        t[k] ||
        (t[k] = (...a) => {
          const n = String(k);
          missing.set(n, (missing.get(n) || 0) + 1);
          log(`[missing] ${n}(${a.join(', ')})`);
          if (o.soft) {
            return 0;
          }

          throw new Error('missing ' + n);
        }),
    }),
  };

  const BUNDLE = '/var/mobile/Containers/Bundle/Application/AIR/AIRApp.app';

  // The app's home directory (SharedObjects, files the movie writes under Documents and Library) lasts
  // between visits: o.store (a Storage, normally localStorage) keeps each file as base64 under
  // "reflashed:<o.storeKey>:<path in home>", written once per frame for the files that changed.
  // o.storeKey scopes it, as Flash Player scopes SharedObjects to the SWF's domain and path. The
  // Settings panel (airsettings.js) shows and clears it. SharedObjects
  // (Documents/#SharedObjects/<random>/<site>/<path>/<name>.sol, Flash Player's layout) are kept for
  // every movie on the page's origin under "reflashed:so:<path in home>", so movies of one site share
  // them through localPath as in Flash Player; the app's other files stay per movie under
  // "reflashed:<o.storeKey>:<path in home>".
  const HOME = '/var/mobile/Containers/Data/Application/AIR';
  const store = o.store || null;
  const prefix = 'reflashed:' + (o.storeKey || '') + ':';
  const soPrefix = 'reflashed:so:';

  const keyOf = (rel) => (rel.startsWith('/Documents/#SharedObjects/') ? soPrefix : prefix) + rel;
  const dirty = new Map();
  let restoring = false;

  const b64 = (u) => {
    let t = '';
    for (let i = 0; i < u.length; i += 8192) {
      t += String.fromCharCode.apply(null, u.subarray(i, i + 8192));
    }

    return btoa(t);
  };

  // (the site's storage limit is the runtime's: SharedObject's own checks, plat/sostore.c)
  const readFile = (path) => {
    const pp = alloc(enc.encode(path + '\0'));
    const sp = x.malloc(4);
    const d = x.fw_vfs_data(pp, sp);
    const n = new Int32Array(mem.buffer, sp, 1)[0];

    x.free(pp);
    x.free(sp);
    return d ? u8().slice(d, d + n) : null;
  };

  const flushStore = () => {
    if (!dirty.size) {
      return;
    }

    for (const [path, what] of dirty) {
      const k = keyOf(path.slice(HOME.length));
      try {
        if (what === 2) {
          store.removeItem(k);
          continue;
        }

        const d = readFile(path);
        if (!d) {
          store.removeItem(k);
          continue;
        }

        const v = b64(d);
        const was = store.getItem(k);

        if (was === v) {
          continue;
        }

        store.setItem(k, v);
      } catch (e) {
        log('[store] ' + e.message);
      }
    }

    dirty.clear();
  };

  const restoreStore = () => {
    if (!store) {
      return;
    }

    restoring = true;
    try {
      for (let i = 0; i < store.length; i++) {
        const k = store.key(i);
        if (!k) {
          continue;
        }

        const rel = k.startsWith(soPrefix)
          ? k.slice(soPrefix.length)
          : k.startsWith(prefix)
            ? k.slice(prefix.length)
            : null;

        if (rel === null || keyOf(rel) !== k) {
          continue;
        }

        const t = atob(store.getItem(k));
        const u = new Uint8Array(t.length);

        for (let j = 0; j < t.length; j++) {
          u[j] = t.charCodeAt(j);
        }

        addFile(HOME + rel, u);
      }
    } finally {
      restoring = false;
    }
  };

  const addFile = (p, bytes) => {
    const ptr = alloc(bytes);
    const pp = alloc(enc.encode(p + '\0'));
    x.fw_vfs_add_file(pp, ptr, bytes.length);
    x.free(pp);
  };

  // the bundle ADT makes for iOS: the SWF, META-INF/AIR/application.xml, and an Info.plist carrying the
  // descriptor
  function bundle(swfName, swf, opts = {}) {
    const ver = Math.max(swf[3] || 0, 44);
    const mode = opts.renderMode || 'direct';

    // a big movie stays here (plat/vfs.c reads it in pieces): the player keeps its own decompressed
    // copy, and wasm memory ends at 2 GB
    if (swf.length > 1 << 20) {
      movieHeld = held.push(swf);
      const pp = alloc(enc.encode(BUNDLE + '/' + swfName + '\0'));
      x.fw_vfs_add_held(pp, held.length, swf.length);
      x.free(pp);
    } else {
      addFile(BUNDLE + '/' + swfName, swf);
    }

    addFile(
      BUNDLE + '/META-INF/AIR/application.xml',
      enc.encode(`<?xml version="1.0" encoding="utf-8"?>
<application xmlns="http://ns.adobe.com/air/application/32.0"><id>com.example.reflashed</id><filename>AIRApp</filename><name>AIRApp</name><versionNumber>1.0.0</versionNumber>
<initialWindow><content>${swfName}</content><renderMode>${mode}</renderMode><depthAndStencil>true</depthAndStencil><fullScreen>false</fullScreen><autoOrients>false</autoOrients><aspectRatio>landscape</aspectRatio></initialWindow><iPhone><requestedDisplayResolution>${o.screen && o.screen[2] > 1 ? 'high' : 'standard'}</requestedDisplayResolution></iPhone></application>`),
    );
    addFile(
      BUNDLE + '/Info.plist',
      enc.encode(`<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>com.example.reflashed</string><key>CFBundleExecutable</key><string>AIRApp</string><key>CFBundleName</key><string>AIRApp</string>
<key>CFBundleShortVersionString</key><string>1.0.0</string><key>CFBundleVersion</key><string>1.0.0</string>
<key>CTInitialWindowContent</key><string>${swfName}</string><key>CTInitialWindowTitle</key><string>AIRApp</string>
<key>CTNamespaceURI</key><string>http://ns.adobe.com/air/application/32.0</string><key>CTMaxSWFMajorVersion</key><integer>${ver}</integer>
<key>CTAutoOrients</key><false/><key>CTAspectRatio</key><string>landscape</string><key>renderMode</key><string>${mode}</string>
<key>CTRequestedDisplayResolution</key><string>${o.screen && o.screen[2] > 1 ? 'high' : 'standard'}</string><key>UIStatusBarHidden</key><false/><key>UILaunchStoryboardName</key><string>LaunchScreen</string><key>UIDeviceFamily</key><array><integer>2</integer></array>
</dict></plist>`),
    );
    addFile(BUNDLE + '/mimetype', enc.encode('application/vnd.adobe.air-application-installer-package+zip'));
    restoreStore();
  }

  // ---- threads (plat/green.c). One runs at a time: until it finishes, or parks in host_suspend, whose
  // promise continues it.
  // Of the page's own thread, frame() runs through WebAssembly.promising once there are workers, so it
  // can wait for them too.
  let threaded = false;
  let kicked = false;
  let timer = 0;
  let stopped = null;
  let turning = false;

  const fresh = new Set();
  const parked = new Map();

  const chan =
    typeof MessageChannel === 'function' && typeof WebAssembly.Suspending === 'function'
      ? new MessageChannel()
      : null;

  if (chan) {
    chan.port1.onmessage = () => {
      kicked = false;
      pump().catch((e) => {
        fatal = fatal || e;
      });
    };

    if (chan.port1.unref) {
      chan.port1.unref();
      chan.port2.unref();
    }
  }

  const kick = () => {
    if (!kicked && threaded && !closed) {
      kicked = true;
      chan.port2.postMessage(0);
    }
  };

  // the running thread stopped
  const halt = () => {
    const f = stopped;
    stopped = null;
    if (f) {
      f();
    }
  };

  const suspend =
    typeof WebAssembly.Suspending === 'function'
      ? new WebAssembly.Suspending(
          (id) =>
            new Promise((f) => {
              parked.set(id, f);
              if (turning) {
                halt();
              } else {
                kick();
              }
            }),
        )
      : () => {
          throw new Error('no threads');
        };

  // calls an export that may wait; the answer comes as a promise
  const waiting = (name) => {
    const f = WebAssembly.promising(x[name]);
    return async (...a) => {
      x.air_main_may_wait(1);
      try {
        return await f(...a);
      } finally {
        x.air_main_may_wait(0);
        halt();
      }
    };
  };

  let wait = {};

  const spawn = (id) =>
    WebAssembly.promising(x.air_thread_main)(id)
      .catch((e) => {
        log('worker stopped: ' + (e.stack || e.message));
        x.air_thread_died(id);
      })
      .then(halt);

  async function pump() {
    if (turning || closed) {
      return;
    }

    turning = true;
    const end = performance.now() + 8;
    try {
      while (!closed) {
        let id = -1;
        for (const f of fresh) {
          id = f;
          fresh.delete(f);
          break;
        }

        const go = id >= 0 ? () => spawn(id) : (id = x.air_thread_next()) >= 0 ? parked.get(id) : null;
        if (!go) {
          break;
        }

        parked.delete(id);

        const p = new Promise((f) => {
          stopped = f;
        });

        go();
        await p;
        if (performance.now() >= end) {
          kick();
          break;
        }
      }

      // what workers asked of the main thread
      if (!closed && !framing && x.fw_next_timer() <= performance.now() - t0) {
        frame(true).catch((e) => {
          fatal = e;
        });
      }
    } finally {
      turning = false;
    }

    if (closed || kicked) {
      return;
    }

    const due = x.air_thread_due();
    if (timer) {
      clearTimeout(timer);
      timer = 0;
    }

    if (due >= 0) {
      const ms = due - (performance.now() - t0);
      if (ms <= 1) {
        kick();
      } else {
        timer = setTimeout(
          () => {
            timer = 0;
            kick();
          },
          Math.min(ms, 1e9),
        );
      }
    }
  }

  // Whether frame() goes through WebAssembly.promising before there is a worker: for the first frame's
  // code may start one and wait for it. That makes every call into WebGL dearer, so it ends after a
  // second unless the movie's code names createWorker.
  let waitable = typeof WebAssembly.Suspending === 'function' && o.workers !== false;
  let trial = 60;
  let framing = false;
  let fatal = null;
  imports.env.host_suspend = suspend;
  // what the page calls straight into runs ActionScript that can't wait, even while the main thread
  // itself is parked
  const DIRECT = ['air_ei_callin', 'air_player_cmd', 'air_file_dialog_done', 'air_storage_answer'];

  function attach(inst) {
    x = { ...inst.exports };
    mem = x.memory;
    if (x.air_main_may_wait) {
      for (const n of DIRECT) {
        if (x[n]) {
          const f = x[n];
          x[n] = (...a) => {
            if (!threaded && !waitable) {
              return f(...a);
            }

            const w = x.air_main_may_wait(0);
            try {
              return f(...a);
            } finally {
              x.air_main_may_wait(w);
            }
          };
        }
      }
    }

    // ?jit=0: AIR's interpreter only
    if (o.jit === false && x.airjit_enabled) {
      new Int32Array(mem.buffer, x.airjit_enabled.value, 1)[0] = 0;
    }

    // 4: print every error thrown
    if (o.jitTrace && x.airjit_trace) {
      new Int32Array(mem.buffer, x.airjit_trace.value, 1)[0] = o.jitTrace;
    }

    airgl = makeAIRGL(
      o.gl,
      () => mem.buffer,
      o.sigs,
      (n) => x.malloc(n),
      o.canvas,
    );
    if (o.trace) {
      new Int32Array(mem.buffer, x.objc_trace.value, 1)[0] = +o.trace || 1;
    }

    if (o.vfsTrace) {
      new Int32Array(mem.buffer, x.fw_vfs_trace.value, 1)[0] = 1;
    }

    if (o.asTrace) {
      new Uint8Array(mem.buffer)[x.air_astrace.value] = 1;
    }
  }

  function boot() {
    x.__wasm_call_ctors();
    x.objc_run_loads();

    const a0 = alloc(enc.encode('AIRApp\0'));
    const argv = x.malloc(8);

    new Uint32Array(mem.buffer, argv, 2).set([a0, 0]);
    return x.main(1, argv);
  }

  // one turn of the run loop: timers and sources, then the display link keyboard: DOM key events ->
  // FlashKey (tools/air/keyevent.py), delivered at the start of the next frame
  const KEYS = {
    Enter: 13,
    Tab: 18,
    Backspace: 8,
    ' ': 32,
    Escape: 19,
    Shift: 101,
    Control: 102,
    Alt: 104,
    CapsLock: 23,
    Pause: 22,
    PageUp: 16,
    PageDown: 17,
    End: 4,
    Home: 3,
    ArrowLeft: 1,
    ArrowUp: 14,
    ArrowRight: 2,
    ArrowDown: 15,
    Insert: 5,
    Delete: 6,
    Clear: 7,
    Meta: 56,
    ContextMenu: 58,
    NumLock: 24,
    ScrollLock: 25,
    AltGraph: 104,
  };

  for (let i = 1; i <= 15; i++) {
    KEYS['F' + i] = 40 + i;
  }

  // keysDown: key codes held now (Key.isDown, plat/keystate.c); keysOn: Key.isToggled, which each press
  // flips for every key, as Windows' GetKeyState
  const keyQueue = [];
  const keysDown = new Set();
  const keysOn = new Set();

  // Firefox numbers these keys differently from Windows (and so from Flash)
  const VK = { 59: 186, 61: 187, 173: 189, 163: 222, 60: 226 };

  // a dead key's own character: the page is not told, so the US layout's
  const DEAD = {
    186: ';:',
    187: '=+',
    188: ',<',
    189: '-_',
    190: '.>',
    191: '/?',
    192: '`~',
    219: '[{',
    220: '\\|',
    221: ']}',
    222: `'"`,
    50: '2@',
    54: '6^',
  };

  // it changes in order with the events (Windows' GetKeyState goes by the message queue too)
  const keyState = (code, down) => {
    keyQueue.push(['s', code, down]);
  };

  const setState = (code, down) => {
    code = VK[code] || code;
    if (code === null) {
      keysDown.clear();
    } else if (!down) {
      keysDown.delete(code);
    } else if (!keysDown.has(code)) {
      keysDown.add(code);
      if (!keysOn.delete(code)) {
        keysOn.add(code);
      }
    }
  };

  // Caps Lock (20), Num Lock (144) and Scroll Lock (145) as the system has them
  const lockState = (code, on) => {
    keyQueue.push(['l', code, on]);
  };

  const setLock = (code, on) => {
    if (on) {
      keysOn.add(code);
    } else {
      keysOn.delete(code);
    }
  };

  // the player got or lost the keyboard focus
  const focus = (on) => {
    keyQueue.push(['f', on ? 1 : 0]);
  };

  // text that no key of its own typed (an input method, characters outside the BMP), as Windows'
  // WM_CHAR: per UTF-16 unit
  const text = (s, mods) => {
    for (let i = 0; i < s.length; i++) {
      keyQueue.push(['k', s.charCodeAt(i), 0, 1 | (1 << 16) | ((mods & 7) << 3)]);
    }
  };

  // k: a KeyboardEvent's key; mods: 1 Shift, 2 Control, 4 Alt; loc and vk: its location and keyCode (0
  // when not known); returns false when the key has no Flash mapping
  const key = (down, k, mods, loc, vk) => {
    if (/^[\ud800-\udbff][\udc00-\udfff]$/.test(k)) {
      if (down) {
        text(k);
      }

      return true;
    }

    if (k === 'Dead') {
      const c = DEAD[(vk = VK[vk] || vk)];
      if (!vk) {
        return false;
      }

      keyQueue.push([
        'k',
        c ? c.charCodeAt(mods & 1) : mods & 1 || vk < 65 ? vk : vk + 32,
        0,
        (down ? 1 | (1 << 17) : 2) | ((mods & 7) << 3) | (vk << 8),
      ]);
      return true;
    }

    let code = KEYS[k];
    let special = 1;
    if (code === undefined) {
      if (k.length !== 1 || k.charCodeAt(0) < 33) {
        return false;
      }

      code = k.charCodeAt(0);
      special = 0;
    }

    keyQueue.push([
      'k',
      code,
      special,
      (down ? 1 : 2) |
        ((mods & 7) << 3) |
        ((k === 'NumLock' ? 0 : loc & 3) << 6) |
        ((special || !vk || vk > 254 || vk === 229 ? 0 : VK[vk] || vk) << 8),
    ]);
    return true;
  };

  // mouse: type 0 move, 1/2 left down/up, 3/4 right, 5/6 middle, 8 left the movie; x, y in
  // drawing-buffer pixels (plat/extif.c air_mouse). Moves in a row collapse to the last one; everything
  // goes in order with the keys at the start of the next frame. A right press may take a callback: it
  // gets null when the movie took the right button (Flash Player then shows no menu), else { builtins,
  // items: [{ index, caption, separator, enabled }] } for the menu to show (the movie's ContextMenu,
  // when the object under the mouse or one above it has one; builtins = bits of save zoom quality play
  // loop rewind forwardAndBack print).
  const mouse = (type, mx, my, buttons, onMenu) => {
    if (type > 0 && type < 7) {
      keyState([1, 2, 4][(type - 1) >> 1], !!(type & 1));
    }

    const l = keyQueue[keyQueue.length - 1];
    if (type === 0 && l && l[0] === 'm' && l[1] === 0) {
      l[2] = mx;
      l[3] = my;
      l[4] = buttons;
      return;
    }

    keyQueue.push(['m', type, mx, my, buttons, onMenu]);
  };

  // Captions of a movie's own items, by Flash Player 32's rules (CorePlayer::ProcessCaption): trimmed,
  // at most 100 characters; dropped when empty, the same as an earlier one or as one of the player's own
  // commands, or naming the player. Up to SWF 10 the start of a command's name ("Zoom") is dropped too.
  // '&' marks an access key. The first 15 count.
  const OWN = [
    'Save',
    'Zoom In',
    'Zoom Out',
    '100%',
    'Show All',
    'Quality',
    'Play',
    'Loop',
    'Rewind',
    'Forward',
    'Back',
    'Movie not loaded',
    'Settings',
    'About',
    'Print',
    'Show Redraw Regions',
    'Debugger',
    'Undo',
    'Cut',
    'Copy',
    'Paste',
    'Delete',
    'Select All',
    'Open',
    'Open in new window',
    'Copy link location',
  ].map((s) => s.toLowerCase());

  const OWN_NOW = new Set([
    ...OWN.filter((s) => s !== 'save' && s !== 'undo' && s !== 'about'),
    'global settings',
  ]);

  const caption = (s, seen, version) => {
    s = s.replace(/^[\0-\x20\x7f]+|[\0-\x20\x7f]+$/g, '').slice(0, 100);

    const plain = s.replace(/&/g, '');
    const low = plain.toLowerCase();

    if (
      !plain ||
      OWN_NOW.has(low.replace(/\.+$/, '')) ||
      (version < 11 && (OWN.some((o) => o.startsWith(low)) || /^(print|settings)\./.test(low)))
    ) {
      return null;
    }

    if (seen.has(plain) || /macromedia|flash player|settings|adobe/.test(low)) {
      return null;
    }

    seen.add(plain);
    return s.replace(/&(.?)/g, '$1');
  };

  const readMenu = () => {
    if (!x.air_ctxmenu_wanted || !x.air_ctxmenu_wanted()) {
      return null;
    }

    // edit: textdraw.c air_edit_items
    const p = x.air_ctxmenu_items();
    const menu = { builtins: 255, items: [], edit: x.air_ctxmenu_edit ? x.air_ctxmenu_edit() : 0 };

    if (!p) {
      return menu;
    }

    const lines = str(p).split('\n');
    const [bits, version] = lines[0].slice(1).split(' ');
    const seen = new Set();

    menu.builtins = +bits;
    for (const ln of lines.slice(1)) {
      if (!ln || seen.size === 15) {
        continue;
      }

      const [i, f, text] = ln.split('\t');
      const cap = caption(text, seen, +version);

      if (cap !== null && +f & 4) {
        menu.items.push({ index: +i, caption: cap, separator: !!(+f & 1), enabled: !!(+f & 2) });
      }
    }

    return menu;
  };

  // the menu's built-in commands (plat/extif.c air_player_cmd): 'zoomIn' 'zoomOut' 'zoom100' 'showAll'
  // 'play' 'loop' 'rewind' 'forward' 'back', ['quality', 'low'|'medium'|'high'|'best'], ['item', index];
  // ['fullscreen', 0|2]; 'state' -> { loop, playing, zoomed, at100 }
  let isFull = false;

  const CMDS = {
    zoomIn: 1,
    zoomOut: 2,
    zoom100: 3,
    showAll: 14,
    play: 4,
    loop: 5,
    rewind: 6,
    quality: 7,
    forward: 8,
    back: 9,
    item: 10,
    state: 11,
    edit: 12,
    storage: 13,
    fullscreen: 15,
  };

  const cmd = (name, arg) => {
    if (!x.air_player_cmd) {
      return 0;
    }

    const c = CMDS[name] || +name;
    let a = 0;
    if (typeof arg === 'string') {
      const b = new TextEncoder().encode(arg + '\0');
      a = x.malloc(b.length);
      new Uint8Array(x.memory.buffer).set(b, a);
    } else if (typeof arg === 'number') {
      a = arg;
    }

    const r = x.air_player_cmd(c, a);
    if (typeof arg === 'string') {
      x.free(a);
    }

    return name === 'state'
      ? { loop: !!(r & 1), playing: !!(r & 2), zoomed: !!(r & 65536), at100: !!(r & 131072) }
      : r;
  };

  // the plug-in's methods (plat/pageapi.c, which has the numbers): strings a and b, a number, four more;
  // a string when text is set
  const pageCall = (op, { a, b, n = 0, v = [], text } = {}) => {
    if (!x.air_page_call || closed || fatal) {
      return text ? null : -1;
    }

    const ptrs = [a, b].map((s) => {
      if (s === undefined || s === null) {
        return 0;
      }

      const e = enc.encode(s + '\0');
      const p = x.malloc(e.length);

      u8().set(e, p);
      return p;
    });

    const r = x.air_page_call(op, ptrs[0], ptrs[1], n | 0, v[0] | 0, v[1] | 0, v[2] | 0, v[3] | 0);
    for (const p of ptrs) {
      if (p) {
        x.free(p);
      }
    }

    if (!text) {
      return r;
    }

    const t = x.air_page_text();
    return t ? str(t) : null;
  };

  // the player's element changed size: [CSS width, CSS height, devicePixelRatio] (objc/fw/UIKit.m
  // fw_resize)
  const resize = (w, h, scale) => {
    keyQueue.push(['r', [w, h, scale || 1]]);
  };

  // one turn of the page's thread. With workers it is a promise, and does nothing while the last turn
  // still waits for one
  const frame = (timersOnly) => {
    if (threaded || waitable) {
      return framing ? undefined : slowFrame(timersOnly);
    }

    while (!timersOnly && keyQueue.length) {
      const e = keyQueue.shift();
      const t = PLAIN[e[0]];

      if (t) {
        t(e);
      } else {
        const [n, ...a] = event(e);
        if (n && x[n]) {
          x[n](...a);
        }

        if (e[0] === 'm' && e[5]) {
          e[5](readMenu());
        }

        if (e[0] === 'r' && x.air_invalidate) {
          x.air_invalidate();
        }
      }
    }

    x.fw_tick();
    if (timersOnly) {
      return 0;
    }

    const r = x.fw_display_tick((performance.now() - t0) / 1000);
    flushStore();
    return r;
  };

  const PLAIN = { s: (e) => setState(e[1], e[2]), l: (e) => setLock(e[1], e[2]) };

  const event = (e) => {
    switch (e[0]) {
      case 'k':
        return ['air_key', e[1], e[2], e[3]];
      case 'f':
        return ['air_focus', e[1]];
      case 'r':
        o.screen = e[1];
        return ['fw_resize'];
      default:
        return ['air_mouse', e[1], e[2] | 0, e[3] | 0, e[4]];
    }
  };

  async function slowFrame(timersOnly) {
    if (fatal) {
      throw fatal;
    }

    framing = true;
    const call = (n, ...a) => (wait[n] || (wait[n] = waiting(n)))(...a);
    try {
      while (!timersOnly && keyQueue.length) {
        const e = keyQueue.shift();
        const t = PLAIN[e[0]];

        if (t) {
          t(e);
        } else {
          const [n, ...a] = event(e);
          if (n && x[n]) {
            await call(n, ...a);
          }

          if (e[0] === 'm' && e[5]) {
            e[5](readMenu());
          }

          if (e[0] === 'r' && x.air_invalidate) {
            x.air_invalidate();
          }
        }
      }

      await call('fw_tick');
      if (timersOnly) {
        return 0;
      }

      const r = await call('fw_display_tick', (performance.now() - t0) / 1000);
      flushStore();
      if (trial > 0 && airgl.stats.presents > 0 && --trial === 0 && !threaded) {
        waitable = false;
      }

      return r;
    } finally {
      framing = false;
      kick();
    }
  }

  const lastMessages = () => {
    try {
      x.objc_debug_last();
    } catch (e) {
      /* ignore */
    }
  };

  // the player stopped for good (another movie replaces it): its sound ends now, not when the queued
  // buffers run out nothing the browser keeps alive (a port or timer with a handler) may point here
  // afterwards: it would hold the wasm memory
  const close = () => {
    closed = true;
    onSound = null;
    if (typeof document !== 'undefined') {
      for (const t of WAKE) {
        document.removeEventListener(t, wake, true);
      }
    }

    for (const [n, f] of eiAdded) {
      if (o.eiTarget[n] === f) {
        delete o.eiTarget[n];
      }
    }

    if (eiAdded.size) {
      o.eiTarget.__eiCbs = null;
    }

    eiAdded.clear();
    clearInterval(cursorTimer);
    if (chan) {
      chan.port1.onmessage = null;
      chan.port1.close();
      chan.port2.close();
    }

    if (capture) {
      capture.close();
    }

    for (const id of [...socks.keys()]) {
      imports.env.host_sock_close(id);
    }

    for (const id of [...vdecs.keys()]) {
      imports.env.host_vdec_close(id);
    }

    for (const id of [...vencs.keys()]) {
      imports.env.host_venc_close(id);
    }

    if (actx) {
      try {
        actx.close().catch(() => {});
      } catch (e) {
        /* closed */
      }
    }

    actx = null;
    audio.clear();
  };

  return {
    fullscreen: () => isFull,
    captureReady,
    capture,
    privacyChanged: () => {
      if (capture) {
        capture.privacyChanged();
      }
    },
    env,
    imports,
    attach,
    bundle,
    addFile,
    boot,
    frame,
    key,
    text,
    keyState,
    lockState,
    focus,
    setClipboard: (t) => {
      clip = t;
    },
    getClipboard: () => clip,
    mouse,
    resize,
    cmd,
    pageCall,
    setVolume,
    setOnSound: (f) => {
      onSound = f;
    },
    close,
    memBytes: () => (mem ? mem.buffer.byteLength : 0),
    lastMessages,
    missing,
    stats: () => airgl.stats,
    jitStats,
    videoStats: vdecStats,
  };
}

export type FlashHost = ReturnType<typeof makeAIRHost>;
