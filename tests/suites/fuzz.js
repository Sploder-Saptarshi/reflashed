// node tools/tests/fuzz.js <first seed> <count> <swf...>: plays damaged copies of movies and prints those that trap or hang, which it keeps as
// $OUT/f<seed>.swf (OUT: here). DATA=1: the files are what movies load (pictures, MP3, FLV and MP4, anything else as data), read by fuzzdata.swf.
// A seed always gives the same damage to the same list. Scripts that never end are not reported: the player
// ends them after 15 seconds. Env: WASM, CHROME, SHOW=1 (every result), STACK=30 (lines of the stack), HANG (ms, 40000).
const http = require('http'),
  fs = require('fs'),
  path = require('path'),
  zlib = require('zlib'),
  { chromium } = require('playwright');
const R = path.join(__dirname, '../..'),
  OUT = process.env.OUT || '.',
  D = R + '/reflashed/web',
  types = { '.html': 'text/html', '.js': 'text/javascript', '.json': 'application/json', '.css': 'text/css' };
const [s0, cnt, ...files] = process.argv.slice(2);
let cur = null;
const plain = (f) => {
  let b = fs.readFileSync(f);
  if (b[0] === 0x43) {
    b = Buffer.concat([Buffer.from('FWS'), b.subarray(3, 8), zlib.inflateSync(b.subarray(8))]);
  }
  return b[0] === 0x46 ? b : null;
};
const DATA = process.env.DATA,
  kind = (f) =>
    ({
      '.png': 'pic',
      '.jpg': 'pic',
      '.gif': 'pic',
      '.swf': 'swf',
      '.mp3': 'mp3',
      '.flv': 'video',
      '.mp4': 'video',
      '.f4v': 'video',
    })[path.extname(f)] || 'data';
const movies = files.map((f) => [path.basename(f), DATA ? fs.readFileSync(f) : plain(f)]).filter((x) => x[1]);
const rng = (s) => () => {
  s = (s + 0x6d2b79f5) | 0;
  let t = Math.imul(s ^ (s >>> 15), 1 | s);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const mutate = (b, seed) => {
  const r = rng(seed);
  b = Buffer.from(b);
  const n = 1 + Math.floor(r() * r() * 12),
    o = DATA ? 0 : 8;
  for (let i = 0; i < n; i++) {
    const p = o + Math.floor(r() * (b.length - o));
    const k = Math.floor(r() * 5);
    if (k === 0) b[p] = Math.floor(r() * 256);
    else if (k === 1) b[p] ^= 1 << Math.floor(r() * 8);
    else if (k === 2) b[p] = [0, 255, 127, 128][Math.floor(r() * 4)];
    else if (k === 3) {
      b[p] = 255;
      if (p + 1 < b.length) b[p + 1] = [255, 127][Math.floor(r() * 2)];
    } else {
      const q = o + Math.floor(r() * (b.length - o)),
        l = 1 + Math.floor(r() * 16);
      b.copy(b, p, q, Math.min(b.length, q + l));
    }
  }
  return b;
};
const srv = http.createServer((q, r) => {
  const u = q.url.split('?')[0];
  if (u.startsWith('/z')) {
    r.writeHead(200, { 'Content-Length': cur.length });
    return r.end(cur);
  }
  const f =
    u === '/fuzzdata.swf'
      ? path.join(__dirname, 'fuzzdata/fuzzdata.swf')
      : u === '/air_player.wasm'
        ? process.env.WASM || '/home/user/dl/air/w/pl/air_player.wasm'
        : u === '/gl_extra.json'
          ? R + '/reflashed/plat/gl_extra.json'
          : /^\/(gles2\.js|gles2_sigs\.json|swfsize\.js|ctxmenu)/.test(u)
            ? R + '/web' + u
            : D + u;
  fs.readFile(f, (e, d) => {
    r.writeHead(e ? 404 : 200, { 'Content-Type': types[path.extname(u)] || 'application/octet-stream' });
    r.end(d);
  });
});
srv.listen(0, async () => {
  const url = `http://localhost:${srv.address().port}/ruffle.html`;
  let b, p;
  const open = async () => {
    if (b) await b.close().catch(() => {});
    b = await chromium.launch({
      executablePath: process.env.CHROME,
      args: [
        '--use-gl=angle',
        '--use-angle=swiftshader',
        '--enable-unsafe-swiftshader',
        '--ignore-gpu-blocklist',
        '--mute-audio',
      ],
    });
    p = await (await b.newContext()).newPage();
    await p.goto(url);
  };
  await open();
  const seen = {};
  for (let i = +s0; i < +s0 + +cnt; i++) {
    const [m, src] = movies[i % movies.length];
    cur = mutate(src, i);
    let res, left;
    try {
      res = await Promise.race([
        p.evaluate((j) => run(j), {
          ...(DATA
            ? { url: 'fuzzdata.swf', flashVars: `f=z${i}${path.extname(m)}&k=${kind(m)}` }
            : { url: 'z' + i + '.swf' }),
          ticks: DATA ? 30 : 12,
          stack: +process.env.STACK || 0,
          fps: 24,
          expect: '\0',
        }),
        new Promise((_, n) => {
          left = setTimeout(() => n(new Error('HANG')), +process.env.HANG || 40000);
        }),
      ]);
      clearTimeout(left);
    } catch (e) {
      clearTimeout(left);
      res = { error: e.message };
      await open();
    }
    const t =
      JSON.stringify({ ...res, out: undefined }) +
      (/(RuntimeError|unreachable|out of bounds)[^\n]*/.exec(res.out || '') || [''])[0];
    if (process.env.SHOW) console.log(i, m, t.slice(0, 300), DATA ? res.out : '');
    if (/RuntimeError|HANG|unreachable|out of bounds|crash|closed/i.test(t)) {
      fs.writeFileSync(path.join(OUT, `f${i}${DATA ? path.extname(m) : '.swf'}`), cur);
      console.log('BAD', i, m, t.slice(0, +process.env.STACK ? 9e3 : 900));
    }
    if (i % 100 === 99) console.log('at', i);
    if (i % 25 === 24) {
      await open();
    }
  }
  await b.close();
  srv.close();
  console.log('done');
});
