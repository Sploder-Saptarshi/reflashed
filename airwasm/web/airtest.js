// Headless Chromium test for the AIR player: node airwasm/web/airtest.js <swf> [out.png]
// Prints the centre pixel of the stage once frames are running (st3d.swf: [26,153,51,255] when it renders).
// Env: WASM=<air_player.wasm> (default /home/user/dl/air/w/pl/air_player.wasm), TESTDIR=<dir with SWFs>,
//      WAIT=ms (default 20000), QS=extra query (e.g. &trace=1), LOG=1 (print the page log).
const http = require('http'), fs = require('fs'), path = require('path');
const { chromium } = require('playwright');
const R = path.join(__dirname, '../..'), swf = process.argv[2] || 'st3d.swf', out = process.argv[3];
const WASM = process.env.WASM || '/home/user/dl/air/w/pl/air_player.wasm';
const map = (u) => {
  if (u === '/air_player.wasm') return WASM;
  if (u.startsWith('/tests/')) return path.join(process.env.TESTDIR || path.join(R, 'tools/tests'), u.slice(7));
  if (u === '/gles2.js' || u === '/gles2_sigs.json') return path.join(R, 'web', u.slice(1));
  if (u === '/gl_extra.json') return path.join(R, 'airwasm/plat/gl_extra.json');
  return path.join(__dirname, u === '/' ? 'air.html' : u.slice(1));
};
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.json': 'application/json', '.swf': 'application/x-shockwave-flash' };
const srv = http.createServer((q, r) => {
  const f = map(decodeURIComponent(q.url.split('?')[0]));
  fs.readFile(f, (e, d) => { if (e) { r.writeHead(404); r.end(); return; } r.writeHead(200, { 'Content-Type': types[path.extname(f)] || 'application/octet-stream' }); r.end(d); });
});
(async () => {
  await new Promise((r) => srv.listen(0, r));
  const base = `http://localhost:${srv.address().port}`;
  const br = await chromium.launch({ args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--js-flags=--stack-size=60000'] });
  const pg = await (await br.newContext()).newPage();
  pg.on('console', (m) => { if (process.env.LOG) console.log('[page] ' + m.text()); });
  pg.on('pageerror', (e) => console.log('[pageerror] ' + e.message));
  const t0 = Date.now();
  await pg.goto(`${base}/air.html?swf=/tests/${swf}&test=1&log=0${process.env.QS || ''}`);
  let px = null, st = null;
  while (Date.now() - t0 < (+process.env.WAIT || 20000)) {
    await pg.waitForTimeout(500);
    st = await pg.evaluate(() => { const p = window.player; if (!p) return null; let c = null; if (p.gl && p.frames > 2) { const a = new Uint8Array(4); p.gl.readPixels(p.canvas.width >> 1, p.canvas.height >> 1, 1, 1, p.gl.RGBA, p.gl.UNSIGNED_BYTE, a); c = Array.from(a); } return { frames: p.frames, error: p.error, px: c, size: [p.canvas.width, p.canvas.height], gl: p.host && p.host.stats ? (() => { try { return p.host.stats(); } catch (e) { return null; } })() : null }; });
    if (st && st.error) break;
    if (st && st.px && st.px.some((v, i) => i < 3 && v)) { px = st.px; if (Date.now() - t0 > (+process.env.SETTLE || 3000)) break; }
  }
  console.log('state:', JSON.stringify(st), 'time', Date.now() - t0, 'ms');
  console.log('px:', JSON.stringify(px || (st && st.px)));
  if (out) await pg.locator('#stage').screenshot({ path: out });
  if (process.env.LOG) { const l = await pg.evaluate(() => window.player && window.player.log.join('\n')); console.log(l); }
  await br.close(); srv.close();
})();
