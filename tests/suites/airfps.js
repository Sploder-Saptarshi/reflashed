// FPS run for the AIR player in headless Chromium: node reflashed/web/airfps.js <swf> [shotprefix]
// Counts presents (frames that reach the canvas) per 5 s window. Env: TESTDIR, WASM, CHROME, QS,
// PERF=total ms (default 60000), KEYS="ms:Key,ms:Key" (page.keyboard.press at those times), SHOTS="ms,ms" (screenshots), LOG=1.
const http = require('http'),
  fs = require('fs'),
  path = require('path');
const { chromium } = require('playwright');
const R = path.join(__dirname, '../..'),
  swf = process.argv[2],
  pre = process.argv[3];
const WASM = process.env.WASM || '/home/user/dl/air/w/pl/air_player.wasm';
const map = (u) => {
  if (u === '/air_player.wasm') return WASM;
  if (u.startsWith('/tests/'))
    return path.join(process.env.TESTDIR || path.join(R, 'tools/tests'), u.slice(7));
  if (u === '/gles2.js' || u === '/gles2_sigs.json' || u === '/swfsize.js')
    return path.join(R, 'web', u.slice(1));
  if (u === '/gl_extra.json') return path.join(R, 'reflashed/plat/gl_extra.json');
  return path.join(__dirname, u === '/' ? 'air.html' : u.slice(1));
};
const types = {
  '.html': 'text/html',
  '.js': 'text/javascript',
  '.wasm': 'application/wasm',
  '.json': 'application/json',
};
const srv = http.createServer((q, r) => {
  const f = map(decodeURIComponent(q.url.split('?')[0]));
  fs.readFile(f, (e, d) => {
    if (e) {
      r.writeHead(404);
      r.end();
      return;
    }
    r.writeHead(200, { 'Content-Type': types[path.extname(f)] || 'application/octet-stream' });
    r.end(d);
  });
});
const ev = (s) =>
  (s || '')
    .split(',')
    .filter(Boolean)
    .map((x) => {
      const [t, k] = x.split(':');
      return { t: +t, k };
    });
(async () => {
  await new Promise((r) => srv.listen(0, r));
  const br = await chromium.launch({
    ...(process.env.CHROME ? { executablePath: process.env.CHROME } : {}),
    args: [
      '--use-gl=angle',
      '--use-angle=swiftshader',
      '--enable-unsafe-swiftshader',
      '--ignore-gpu-blocklist',
      '--autoplay-policy=no-user-gesture-required',
      '--js-flags=--stack-size=60000',
    ],
  });
  const pg = await (await br.newContext()).newPage();
  pg.on('console', (m) => {
    if (process.env.LOG) console.log('[page] ' + m.text());
  });
  pg.on('pageerror', (e) => console.log('[pageerror] ' + e.message));
  const t0 = Date.now(),
    PERF = +process.env.PERF || 60000,
    keys = ev(process.env.KEYS),
    shots = ev(process.env.SHOTS);
  await pg.goto(
    `http://localhost:${srv.address().port}/air.html?swf=/tests/${swf}&log=0${process.env.QS || ''}`,
  );
  const get = () =>
    pg.evaluate(() => {
      const p = window.player;
      if (!p) return null;
      const s = p.host && p.host.stats ? p.host.stats() : {};
      return {
        frames: p.frames,
        presents: s.presents,
        draws: s.draws,
        audio: s.audioFrames,
        jit: p.host.jitStats ? p.host.jitStats.n : 0,
        error: p.error,
      };
    });
  let last = { t: Date.now(), presents: 0, frames: 0 },
    first = null;
  const win = [];
  while (Date.now() - t0 < PERF) {
    await pg.waitForTimeout(250);
    const el = Date.now() - t0;
    for (const k of keys)
      if (!k.done && el >= k.t) {
        k.done = 1;
        await pg.keyboard.press(k.k, { delay: +process.env.KEYHOLD || 100 });
        console.log(`t=${(el / 1000).toFixed(1)}s key ${k.k}`);
      }
    for (const s of shots)
      if (!s.done && el >= s.t) {
        s.done = 1;
        if (pre) await pg.locator('#stage').screenshot({ path: `${pre}_${Math.round(s.t / 1000)}s.png` });
      }
    const st = await get();
    if (!st) continue;
    if (st.error) {
      console.log('error:', st.error);
      break;
    }
    if (first === null && st.presents > 2) first = el;
    const now = Date.now();
    if (now - last.t >= 5000) {
      const fps = ((st.presents - last.presents) * 1000) / (now - last.t),
        tick = ((st.frames - last.frames) * 1000) / (now - last.t);
      win.push(fps);
      console.log(
        `t=${(el / 1000).toFixed(0)}s presents/s ${fps.toFixed(1)} rAF/s ${tick.toFixed(1)} draws ${st.draws} audioFrames ${st.audio || 0} jit ${st.jit}`,
      );
      last = { t: now, presents: st.presents, frames: st.frames };
    }
  }
  console.log('summary:', JSON.stringify({ firstPresentMs: first, windows: win.map((x) => +x.toFixed(1)) }));
  if (process.env.LOG) console.log(await pg.evaluate(() => window.player && window.player.log.join('\n')));
  await br.close();
  srv.close();
})();
