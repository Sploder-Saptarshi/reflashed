// node airwasm/player/run.mjs <air_player.wasm> <movie.swf> [ms]: boot AIR's iOS player headless (no GL yet)
// with an app bundle made for the SWF, run its timers and frames for a while, and report what it calls that the
// browser layer does not provide yet.
import fs from 'fs';
import path from 'path';
const [wasmFile, swfFile, runMs = '3000'] = process.argv.slice(2);
const dec = new TextDecoder(), enc = new TextEncoder();
let mem, x;
const u8 = () => new Uint8Array(mem.buffer);
const str = (p) => { if (!p) return '(null)'; const b = u8(); let e = p; while (b[e]) e++; return dec.decode(b.subarray(p, e)); };
const putStr = (p, n, s) => { const b = enc.encode(s); const k = Math.min(b.length, n - 1); u8().set(b.subarray(0, k), p); u8()[p + k] = 0; };
const t0 = performance.now();
const missing = new Map();
const verbose = process.env.VERBOSE;

import zlib from 'zlib';
import { createRequire } from 'module';
const require = createRequire(import.meta.url);
const makeGLES2 = require('../../web/gles2.js');
const { makeAIRGL, mockWebGL2 } = require('../web/airgl.js');
const glSigs = { ...JSON.parse(fs.readFileSync(new URL('../../web/gles2_sigs.json', import.meta.url))), ...JSON.parse(fs.readFileSync(new URL('../plat/gl_extra.json', import.meta.url))) };
let airgl;
let clip = '', imageId = 0, httpId = 0;
const http = new Map(), traceCount = new Map();
const images = new Map();
function decodePNG(b) {
  if (b.length < 8 || b[0] !== 0x89 || b[1] !== 0x50) return null;
  const dv = new DataView(b.buffer, b.byteOffset, b.length);
  let o = 8, w, h, depth, type, interlace, pal, trns; const idat = [];
  while (o + 8 <= b.length) {
    const len = dv.getUint32(o), t = String.fromCharCode(...b.subarray(o + 4, o + 8)), d = b.subarray(o + 8, o + 8 + len);
    if (t === 'IHDR') { w = dv.getUint32(o + 8); h = dv.getUint32(o + 12); depth = d[8]; type = d[9]; interlace = d[12]; }
    else if (t === 'PLTE') pal = d; else if (t === 'tRNS') trns = d; else if (t === 'IDAT') idat.push(d); else if (t === 'IEND') break;
    o += 12 + len;
  }
  if (depth !== 8 || interlace) return null;   // 8-bit, non-interlaced only
  const ch = { 0: 1, 2: 3, 3: 1, 4: 2, 6: 4 }[type]; if (!ch) return null;
  const raw = zlib.inflateSync(Buffer.concat(idat)), bpp = ch, stride = w * bpp, px = new Uint8Array(w * h * 4);
  let prev = new Uint8Array(stride), cur = new Uint8Array(stride);
  for (let y = 0; y < h; y++) {
    const f = raw[y * (stride + 1)], line = raw.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1));
    for (let i = 0; i < stride; i++) {
      const a = i >= bpp ? cur[i - bpp] : 0, up = prev[i], c = i >= bpp ? prev[i - bpp] : 0;
      let v = line[i];
      if (f === 1) v += a; else if (f === 2) v += up; else if (f === 3) v += (a + up) >> 1;
      else if (f === 4) { const pp = a + up - c, pa = Math.abs(pp - a), pb = Math.abs(pp - up), pc = Math.abs(pp - c); v += pa <= pb && pa <= pc ? a : pb <= pc ? up : c; }
      cur[i] = v & 255;
    }
    for (let i = 0; i < w; i++) {
      let r, g, bl, al = 255; const s = i * bpp;
      if (type === 0) r = g = bl = cur[s]; else if (type === 4) { r = g = bl = cur[s]; al = cur[s + 1]; }
      else if (type === 2) { r = cur[s]; g = cur[s + 1]; bl = cur[s + 2]; } else if (type === 6) { r = cur[s]; g = cur[s + 1]; bl = cur[s + 2]; al = cur[s + 3]; }
      else { const k = cur[s]; r = pal[k * 3]; g = pal[k * 3 + 1]; bl = pal[k * 3 + 2]; al = trns && k < trns.length ? trns[k] : 255; }
      const q = (y * w + i) * 4;   // premultiplied RGBA, as CoreGraphics keeps decoded images
      px[q] = Math.round(r * al / 255); px[q + 1] = Math.round(g * al / 255); px[q + 2] = Math.round(bl * al / 255); px[q + 3] = al;
    }
    [prev, cur] = [cur, prev];
  }
  return { w, h, px };
}
const crcTab = new Int32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c; });
const crc32 = (b) => { let c = -1; for (const v of b) c = crcTab[(c ^ v) & 255] ^ (c >>> 8); return (c ^ -1) >>> 0; };
function encodePNG(px, w, h) {
  const raw = Buffer.alloc(h * (w * 4 + 1));
  for (let y = 0; y < h; y++) for (let i = 0; i < w; i++) {   // un-premultiply
    const s = (y * w + i) * 4, d = y * (w * 4 + 1) + 1 + i * 4, a = px[s + 3];
    for (let k = 0; k < 3; k++) raw[d + k] = a ? Math.min(255, Math.round(px[s + k] * 255 / a)) : 0; raw[d + 3] = a;
  }
  const chunk = (t, d) => { const c = Buffer.alloc(12 + d.length); c.writeUInt32BE(d.length); c.write(t, 4); d.copy(c, 8); c.writeUInt32BE(crc32(c.subarray(4, 8 + d.length)), 8 + d.length); return c; };
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(w); ihdr.writeUInt32BE(h, 4); ihdr[8] = 8; ihdr[9] = 6;
  return Buffer.concat([Buffer.from([0x89, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr), chunk('IDAT', zlib.deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]);
}
const fontCache = new Map();
function fontTables(name) {
  if (fontCache.has(name)) return fontCache.get(name);
  const n = name.toLowerCase(), bold = /bold/.test(n), mono = /courier|mono/.test(n), serif = /times|serif|georgia/.test(n) && !/sans/.test(n);
  const file = `/usr/share/fonts/truetype/dejavu/DejaVu${mono ? 'SansMono' : serif ? 'Serif' : 'Sans'}${bold ? '-Bold' : ''}.ttf`;
  const t = new Map();
  try {
    const b = fs.readFileSync(file), num = b.readUInt16BE(4);
    for (let i = 0; i < num; i++) { const r = 12 + i * 16; t.set(b.readUInt32BE(r), new Uint8Array(b.subarray(b.readUInt32BE(r + 8), b.readUInt32BE(r + 8) + b.readUInt32BE(r + 12)))); }
  } catch (e) { if (verbose) console.log('[font] none for ' + name); }
  fontCache.set(name, t); return t;
}

const env = {
  host_log: (p, n) => console.log('[NSLog] ' + dec.decode(u8().subarray(p, p + n))),
  host_write: (fd, p, n) => process.stdout.write(dec.decode(u8().subarray(p, p + n))),
  host_objc_unimpl: (c, w) => console.log(`[unimpl] ${str(c)} ${str(w)}`),
  host_objc_unrecognized: (c, s, meta) => { const m = `${meta ? '+' : '-'}[${str(c)} ${str(s)}]`; console.log('[unrecognized] ' + m); throw new Error('unrecognized selector ' + m); },
  host_objc_mutation: () => { throw new Error('collection mutated while enumerated'); },
  host_now: () => performance.now() - t0, host_date: () => Date.now(),
  host_wake_at: () => {},
  host_abort: (c) => { throw new Error('abort ' + c); },
  host_screen: (p) => { new Float32Array(mem.buffer, p, 3).set([1024, 768, 1]); },
  host_locale: (p, n) => putStr(p, n, 'en-US'),
  host_vfs_changed: (p, what) => { if (verbose) console.log(`[vfs] ${what === 1 ? 'write' : 'remove'} ${str(p)}`); },
  host_open_url: (p) => { console.log('[openURL] ' + str(p)); return 1; },
  host_set_status: () => {},
  // ---- clipboard, alerts and text measurement (node: in-memory clipboard, alert picks the first button)
  host_clipboard_get: (p, n) => { putStr(p, n, clip); return enc.encode(clip).length; },
  host_clipboard_set: (p) => { clip = str(p); },
  host_alert: (t, m, b) => { console.log(`[alert] ${str(t)}: ${str(m)} [${str(b)}]`); return 0; },
  host_text_width: (f, size, p) => str(p).length * size * 0.55,
  host_font_metrics: (f, size, out) => { new Float32Array(mem.buffer, out, 3).set([size * 0.93, size * 0.24, size * 1.17]); },
  // ---- images: PNG through zlib (node has no image codecs); other formats fail as undecodable
  host_image_decode: (p, n, wh) => { const img = decodePNG(u8().slice(p, p + n)); if (!img) return 0; images.set(++imageId, img); new Int32Array(mem.buffer, wh, 2).set([img.w, img.h]); return imageId; },
  host_image_pixels: (id, out) => { const img = images.get(id); u8().set(img.px, out); images.delete(id); },
  host_png_encode: (p, w, h, outp) => { const png = encodePNG(u8().slice(p, p + w * h * 4), w, h); const q = x.malloc(png.length); u8().set(png, q); new Uint32Array(mem.buffer, outp, 1)[0] = q; return png.length; },
  // ---- fonts: TrueType tables from a system font picked by family name; glyph drawing is the browser host's job
  host_font_tags: (f, out, max) => { const t = fontTables(str(f)); const tags = [...t.keys()].slice(0, max); new Uint32Array(mem.buffer, out, tags.length).set(tags); return tags.length; },
  host_font_table: (f, tag, outp) => { const b = fontTables(str(f)).get(tag >>> 0); if (!b) return 0; const q = x.malloc(b.length); u8().set(b, q); new Uint32Array(mem.buffer, outp, 1)[0] = q; return b.length; },
  host_glyphs: () => {},
  host_parse_float: (p) => Number(str(p).replace(/^\s*\+/, '').replace(/^(-?)inf(inity)?$/i, '$1Infinity').replace(/^-?nan.*$/i, 'NaN')),
  // ---- HTTP over fetch: each request runs async; the wasm side polls state, headers and body bytes
  host_http_start: (m, u, h, body, len, tmo) => {
    const id = ++httpId, r = { state: 0, status: 0, url: str(u), headers: '', chunks: [], len: -1, err: 0 };
    http.set(id, r);
    const headers = {}; for (const line of str(h).split('\n')) { const i = line.indexOf(':'); if (i > 0 && !/^x-fw-/i.test(line)) headers[line.slice(0, i)] = line.slice(i + 1).trim(); }
    const method = str(m), init = { method, headers, redirect: 'follow' };
    if (len && method !== 'GET' && method !== 'HEAD') init.body = u8().slice(body, body + len);
    if (verbose) console.log(`[http] ${method} ${r.url}`);
    fetch(r.url, init).then(async (res) => {
      r.status = res.status; r.url = res.url || r.url; r.headers = [...res.headers].map(([k, v]) => `${k}: ${v}`).join('\n');
      r.len = +(res.headers.get('content-length') ?? -1); r.state = 1;
      if (res.body) for await (const c of res.body) r.chunks.push(c);
      r.state = 2;
    }).catch((e) => { r.state = 3; r.err = /ENOTFOUND|EAI_AGAIN/.test(String(e.cause?.code)) ? -1003 : /ECONNREFUSED/.test(String(e.cause?.code)) ? -1004 : -1005; if (verbose) console.log('[http] failed', r.url, e.cause?.code || e.message); });
    return id;
  },
  host_http_state: (id) => http.get(id)?.state ?? 3,
  host_http_status: (id) => http.get(id)?.status ?? 0,
  host_http_text: (id, what, p, n) => { const r = http.get(id); const t = r ? (what ? r.headers : r.url) : ''; if (p) putStr(p, n, t); return enc.encode(t).length; },
  host_http_read: (id, p, n) => {
    const r = http.get(id); if (!r) return 0;
    if (!p) return r.chunks.reduce((a, c) => a + c.length, 0);
    let k = 0; while (k < n && r.chunks.length) { const c = r.chunks[0], t = Math.min(c.length, n - k); u8().set(c.subarray(0, t), p + k); k += t; if (t === c.length) r.chunks.shift(); else r.chunks[0] = c.subarray(t); }
    return k;
  },
  host_http_error: (id) => http.get(id)?.err || -1005,
  host_http_length: (id) => http.get(id)?.len ?? -1,
  host_http_close: (id) => { http.delete(id); },
  host_online: () => 1,
  host_random: (p, n) => crypto.getRandomValues(u8().subarray(p, p + n)),
  host_save_image: (p, n) => { const f = `saved-${Date.now()}.png`; fs.writeFileSync('/tmp/' + f, u8().slice(p, p + n)); console.log('[photo] saved /tmp/' + f); },
  // ---- OpenGL ES: a mock WebGL2 under node (headless boot); the browser host passes its canvas's context
  host_gl: (n, a) => airgl.call(n, a),
  host_gl_drawable: (w, h) => airgl.drawable(w, h),
  host_gl_present: () => airgl.present(),
  host_thread_create: (f, arg) => { console.log('[thread] pthread_create refused\n' + new Error().stack.split('\n').slice(2, 12).join('\n')); return 35; },
  host_trace: (p) => { const n = str(p); traceCount.set(n, (traceCount.get(n) || 0) + 1); if (traceCount.get(n) <= (+process.env.TRACEN || 3)) console.log('[fn] ' + n); },
  host_tz_offset: (ms) => -new Date(ms).getTimezoneOffset() * 60,
  host_tz_dst: (ms) => { const d = new Date(ms), j = new Date(d.getFullYear(), 0, 1), u = new Date(d.getFullYear(), 6, 1); return d.getTimezoneOffset() < Math.max(j.getTimezoneOffset(), u.getTimezoneOffset()) ? 1 : 0; },
  air_asm_trap: (id) => { throw new Error('ARM asm with no port, id ' + id); },
};
for (const f of ['sin', 'cos', 'tan', 'asin', 'acos', 'atan', 'exp', 'log']) env['m_' + f] = Math[f];
env.m_atan2 = Math.atan2; env.m_pow = Math.pow; env.m_fmod = (a, b) => a % b;

const mod = new WebAssembly.Module(fs.readFileSync(wasmFile));
const proxy = new Proxy(env, { get: (o, k) => o[k] || (o[k] = (...a) => {
  const n = String(k); missing.set(n, (missing.get(n) || 0) + 1);
  console.log(`[missing] ${n}(${a.join(', ')})`);
  if (process.env.SOFT) return 0;
  throw new Error('missing ' + n);
}) });
const inst = new WebAssembly.Instance(mod, { env: proxy });
x = inst.exports; mem = x.memory;
airgl = makeAIRGL(mockWebGL2(), () => mem.buffer, glSigs, (n) => x.malloc(n), makeGLES2, null);

// ---- the app bundle: the SWF, an application descriptor and Info.plist, as ADT would package them
const BUNDLE = '/var/mobile/Containers/Data/Application/AIR'.replace('Data', 'Bundle') + '/AIRApp.app';
const addFile = (p, bytes) => {
  const ptr = x.malloc(bytes.length + 1); u8().set(bytes, ptr);
  const pp = x.malloc(p.length * 3 + 1); putStr(pp, p.length * 3 + 1, p);
  x.fw_vfs_add_file(pp, ptr, bytes.length); x.free(pp);
};
const swfName = path.basename(swfFile);
addFile(BUNDLE + '/' + swfName, fs.readFileSync(swfFile));
addFile(BUNDLE + '/META-INF/AIR/application.xml', enc.encode(`<?xml version="1.0" encoding="utf-8"?>
<application xmlns="http://ns.adobe.com/air/application/32.0">
  <id>com.example.airwasm</id><filename>AIRApp</filename><name>AIRApp</name><versionNumber>1.0.0</versionNumber>
  <initialWindow><content>${swfName}</content><renderMode>direct</renderMode><fullScreen>false</fullScreen><autoOrients>false</autoOrients><aspectRatio>landscape</aspectRatio></initialWindow>
</application>`));
// Info.plist as ADT writes it for iOS: the app descriptor's settings are read from these keys
const swfVersion = (() => { const b = fs.readFileSync(swfFile); return b[3]; })();
addFile(BUNDLE + '/Info.plist', enc.encode(`<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
  <key>CFBundleIdentifier</key><string>com.example.airwasm</string><key>CFBundleExecutable</key><string>AIRApp</string>
  <key>CFBundleName</key><string>AIRApp</string><key>CFBundleShortVersionString</key><string>1.0.0</string><key>CFBundleVersion</key><string>1.0.0</string>
  <key>CTInitialWindowContent</key><string>${swfName}</string><key>CTInitialWindowTitle</key><string>AIRApp</string>
  <key>CTNamespaceURI</key><string>http://ns.adobe.com/air/application/32.0</string><key>CTMaxSWFMajorVersion</key><integer>${Math.max(swfVersion, 44)}</integer>
  <key>CTAutoOrients</key><false/><key>CTAspectRatio</key><string>landscape</string><key>renderMode</key><string>direct</string>
  <key>UIStatusBarHidden</key><true/><key>UIDeviceFamily</key><array><integer>2</integer></array>
</dict></plist>`));
addFile(BUNDLE + '/mimetype', enc.encode('application/vnd.adobe.air-application-installer-package+zip'));

let phase = 'ctors';
try {
  if (process.env.TRACE) new Int32Array(mem.buffer, x.objc_trace.value, 1)[0] = 1;
  if (process.env.VFSTRACE) new Int32Array(mem.buffer, x.fw_vfs_trace.value, 1)[0] = 1;
  x.__wasm_call_ctors();
  phase = 'loads'; x.objc_run_loads();
  phase = 'main';
  const argv = x.malloc(16), a0 = x.malloc(16); putStr(a0, 16, 'AIRApp'); new Uint32Array(mem.buffer, argv, 2).set([a0, 0]);
  console.log('main ->', x.main(1, argv));
  phase = 'run';
  const end = performance.now() + +runMs;
  let frames = 0;
  while (performance.now() < end) {
    x.fw_tick();
    if (x.fw_display_tick((performance.now() - t0) / 1000) >= 0) frames++;
    await new Promise((r) => setTimeout(r, 16));
  }
  console.log(`ran ${runMs} ms, ${frames} frame callbacks; GL: ${airgl.stats.calls} calls, ${airgl.stats.draws} draws, ${airgl.stats.presents} presents`);
} catch (e) {
  console.log(`stopped in ${phase}: ${e.message}`);
  if (e instanceof WebAssembly.RuntimeError) { console.log('last messages:'); try { x.objc_debug_last(); } catch {} }
  if (process.env.STACK) console.log(e.stack.split('\n').slice(0, 30).join('\n'));
}
if (missing.size) console.log('missing functions called:', [...missing.keys()].join(' '));
