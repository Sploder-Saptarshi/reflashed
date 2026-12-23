// The player's VP6 decoder alone against FFmpeg's, frame by frame: node tools/tests/vp6cmp.js <movie.swf>...   (W=<work dir>; needs the retargeted modules and ffmpeg)
// Every VP6 video embedded in the movies (with alpha: the picture and the mask) must have the same YUV pixels.
'use strict';
const fs = require('fs'),
  os = require('os'),
  path = require('path'),
  zlib = require('zlib'),
  { execFileSync } = require('child_process');
const W = process.env.W || '/home/user/dl/air/w',
  B = process.env.LLVM_BIN || '/usr/lib/llvm-18/bin',
  tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'vp6cmp'));
process.on('exit', () => fs.rmSync(tmp, { recursive: true, force: true }));
const MODULES =
  'DFrameR DSystemDependant DecompressVP6Dispatch FrameIni TokenEntropy boolhuff build cmisc context crecon deblock decodembs decodemode decodemv dering doptsystemdependant dquantize entropysetup gconst idctpart loopfilter on2_huffman on2_mem pb_globals postproc readtokens reconstruct-8B93F206F33747A0 simpledeblocker uoptsystemdependant vfwpbdll_if vp6_filters vp6c vputil yv12config yv12extend';
execFileSync(B + '/clang', [
  '--target=wasm32',
  '-O2',
  '-c',
  path.join(__dirname, '../../reflashed/plat/codec.c'),
  '-o',
  tmp + '/codec.o',
]);
execFileSync(B + '/wasm-ld', [
  '--no-entry',
  '--allow-undefined',
  '--export-all',
  ...MODULES.split(' ').map((m) => `${W}/wa/${m}.o`),
  tmp + '/codec.o',
  '-o',
  tmp + '/vp6.wasm',
]);
const mod = new WebAssembly.Module(fs.readFileSync(tmp + '/vp6.wasm'));
function decoder() {
  let x, heap;
  const u8 = () => new Uint8Array(x.memory.buffer),
    env = {};
  const alloc = (n) => {
    const p = heap;
    heap += (n + 31) & ~15;
    if (heap > x.memory.buffer.byteLength)
      x.memory.grow(Math.ceil((heap - x.memory.buffer.byteLength) / 65536) + 64);
    return p;
  }; // fresh memory is zero
  const known = {
    _Z13SMAllocPtrSetjh: (n, v) => {
      const p = alloc(n);
      u8().fill(v, p, p + n);
      return p;
    },
    _Z10SMAllocPtrj: alloc,
    _Znam: alloc,
    exp: Math.exp,
    mach_absolute_time: () => 0n,
    _Z18OpenColorConverter25ColorConverter_ColorSpaceb: () => 16,
    memcpy: (d, s, n) => {
      u8().copyWithin(d, s, s + n);
      return d;
    },
    memmove: (d, s, n) => {
      u8().copyWithin(d, s, s + n);
      return d;
    },
    memset: (d, v, n) => {
      u8().fill(v, d, d + n);
      return d;
    },
  };
  for (const i of WebAssembly.Module.imports(mod)) env[i.name] = known[i.name] || (() => 0);
  x = new WebAssembly.Instance(mod, { env }).exports;
  heap = (x.__heap_base.value + 15) & ~15;
  x.__wasm_call_ctors();
  const f = (n) => x[Object.keys(x).find((k) => k.includes('DecompressVP6' + n))],
    h = f('Open')(),
    out = alloc(64);
  let w = 0,
    ht = 0;
  f('SetPostProcessLevel')(h, 1, 0);
  return (d) => {
    const p = alloc(d.length + 16);
    u8().set(d, p);
    if (!(d[0] & 128)) {
      const o = d[0] & 1 || !(d[1] & 6) ? 4 : 2;
      ht = d[o] * 16;
      w = d[o + 1] * 16;
    }
    const r = [];
    if (f('Frame')(h, p, d.length) === 0) {
      f('PostProcess')(h, 0, w, ht, 0, 0);
      f('GetYUVPlanes')(h, out, out + 16, out + 20, out + 24);
      const v = new DataView(x.memory.buffer);
      for (let i = 0; i < 3; i++)
        for (let y = 0, s = v.getInt32(out + (i ? 20 : 16), true), c = i ? 1 : 0; y < ht >> c; y++) {
          const q = v.getUint32(out + 4 * i, true) + y * s;
          r.push(Buffer.from(u8().slice(q, q + (w >> c))));
        }
    }
    return Buffer.concat(r);
  };
}
function reference(frames) {
  const u24 = (n) => Buffer.from([(n >> 16) & 255, (n >> 8) & 255, n & 255]),
    t = [Buffer.from('464c5601010000000900000000', 'hex')];
  frames.forEach((d, i) => {
    const ms = i * 40,
      tag = Buffer.concat([
        Buffer.from([9]),
        u24(d.length + 2),
        u24(ms),
        Buffer.from([ms >>> 24, 0, 0, 0, d[0] & 128 ? 0x24 : 0x14, 0]),
        d,
      ]),
      n = Buffer.alloc(4);
    n.writeUInt32BE(tag.length);
    t.push(tag, n);
  });
  fs.writeFileSync(tmp + '/v.flv', Buffer.concat(t));
  return execFileSync(
    'ffmpeg',
    [
      '-v',
      'error',
      '-i',
      tmp + '/v.flv',
      '-fps_mode',
      'passthrough',
      '-pix_fmt',
      'yuv420p',
      '-f',
      'rawvideo',
      '-',
    ],
    { maxBuffer: 1 << 30 },
  );
}
function videos(file) {
  let b = fs.readFileSync(file);
  const sig = b.toString('latin1', 0, 3);
  b =
    sig === 'CWS'
      ? zlib.inflateSync(b.subarray(8), { finishFlush: zlib.constants.Z_SYNC_FLUSH })
      : sig === 'FWS'
        ? b.subarray(8)
        : null;
  if (!b) throw new Error(file + ': not FWS or CWS');
  const v = new Map();
  let p = ((5 + 4 * (b[0] >> 3) + 7) >> 3) + 4;
  while (p + 2 <= b.length) {
    const h = b.readUInt16LE(p);
    p += 2;
    let n = h & 63;
    if (n === 63) {
      n = b.readUInt32LE(p);
      p += 4;
    }
    if (h >> 6 === 39) {
      p += 4;
      continue;
    } // a sprite: its tags are read as if they were outside

    if (h >> 6 === 60) v.set(b.readUInt16LE(p), { codec: b[p + 9], frames: [] });
    else if (h >> 6 === 61 && v.has(b.readUInt16LE(p)))
      v.get(b.readUInt16LE(p)).frames.push(b.subarray(p + 4, p + n));
    p += n;
  }
  return v;
}
let bad = 0,
  seen = 0;
const compare = (name, frames) => {
  const dec = decoder(),
    ref = reference(frames);
  let at = 0,
    wrong = 0,
    first = -1;
  frames.forEach((d, i) => {
    const o = dec(d);
    if (!o.length || !o.equals(ref.subarray(at, at + o.length))) {
      wrong++;
      if (first < 0) first = i;
    }
    at += o.length;
  });
  seen++;
  if (wrong) bad++;
  console.log(
    `${wrong ? 'FAIL' : 'ok  '} ${name}: ${frames.length} frames` +
      (wrong ? `, ${wrong} differ from frame ${first} on` : ''),
  );
};
for (const file of process.argv.slice(2))
  for (const [id, v] of videos(file)) {
    const name = path.basename(file) + ' video ' + id,
      off = (d) => d.readUIntBE(0, 3),
      fr = v.frames.filter((d) => d.length > 8);
    if (v.codec === 4) compare(name, fr);
    else if (v.codec === 5) {
      compare(
        name + ' picture',
        fr.map((d) => d.subarray(3, 3 + off(d))),
      );
      compare(
        name + ' mask',
        fr.map((d) => d.subarray(3 + off(d))),
      );
    }
  }
console.log(!seen ? 'no VP6 video' : bad ? bad + ' failed' : 'all passed');
process.exitCode = bad || !seen ? 1 : 0;
