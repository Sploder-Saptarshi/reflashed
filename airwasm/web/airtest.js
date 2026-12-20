// Headless Chromium test for the AIR player: node airwasm/web/airtest.js <swf> [out.png]
// Prints the stage pixel at PX (default 160,120 from the top left) once frames run (st3d.swf: [26,153,51,255]).
// Env: WASM=<air_player.wasm> (default /home/user/dl/air/w/pl/air_player.wasm), TESTDIR=<dir with SWFs>,
//      WAIT=ms (default 20000), QS=extra query (e.g. &trace=1, &flashvars=role%3Drecv), LOG=1 (print the page log),
//      PAGE2=<swf>&<query> (a second player in another tab).
const http = require('http'), fs = require('fs'), path = require('path');
const { chromium } = require('playwright');
const R = path.join(__dirname, '../..'), swf = process.argv[2] || 'st3d.swf', out = process.argv[3];
const PXY = (process.env.PX || '160,120').split(',').map(Number);   // stage point to sample, from the top left (the Flash 32 test's point)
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
  const br = await chromium.launch({ ...(process.env.CHROME ? { executablePath: process.env.CHROME } : {}), args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--autoplay-policy=no-user-gesture-required', '--js-flags=--stack-size=60000'] });
  const pg = await (await br.newContext()).newPage();
  pg.on('console', (m) => { if (process.env.LOG || /^EIREPORT|^LCREPORT/.test(m.text())) console.log('[page] ' + m.text()); });
  if (process.env.INIT) await pg.addInitScript({ path: process.env.INIT });   // INIT=file.js: page script run first (tools/tests/eitest_init.js)
  pg.on('pageerror', (e) => console.log('[pageerror] ' + e.message));
  const t0 = Date.now();
  await pg.goto(`${base}/air.html?swf=/tests/${swf}&test=1&log=0${process.env.QS || ''}`);
  // PAGE2=<swf and query>: a second player in another tab of the same browser (LocalConnection between players)
  if (process.env.PAGE2) {
    const p2 = await pg.context().newPage();
    p2.on('console', (m) => { if (process.env.LOG || /^EIREPORT|^LCREPORT/.test(m.text())) console.log('[page2] ' + m.text()); });
    if (process.env.INIT) await p2.addInitScript({ path: process.env.INIT });
    await p2.goto(`${base}/air.html?swf=/tests/${process.env.PAGE2}&test=1&log=0`);
  }
  let px = null, st = null;
  while (Date.now() - t0 < (+process.env.WAIT || 20000)) {
    await pg.waitForTimeout(500);
    st = await pg.evaluate((PX) => { const p = window.player; if (!p) return null; let c = null; if (p.gl && p.frames > 2) { const g = p.gl, a = new Uint8Array(4), rf = g.getParameter(g.READ_FRAMEBUFFER_BINDING); g.bindFramebuffer(g.READ_FRAMEBUFFER, null); g.readPixels(PX[0], p.canvas.height - 1 - PX[1], 1, 1, g.RGBA, g.UNSIGNED_BYTE, a); g.bindFramebuffer(g.READ_FRAMEBUFFER, rf); c = Array.from(a); } return { frames: p.frames, error: p.error, px: c, size: [p.canvas.width, p.canvas.height], gl: p.host && p.host.stats ? (() => { try { return p.host.stats(); } catch (e) { return null; } })() : null }; }, PXY);
    if (st && st.error) break;
    if (st && st.px && st.px.some((v, i) => i < 3 && v)) { px = st.px; if (Date.now() - t0 > (+process.env.SETTLE || 3000)) break; }
  }
  if (process.env.FBREAD) console.log('fb:', JSON.stringify(await pg.evaluate((PX) => { const p = window.player, g = p.gl, f = p.host.stats().fb && p.host.stats().fb(); if (!f) return 'no fb'; const a = new Uint8Array(4), rf = g.getParameter(g.READ_FRAMEBUFFER_BINDING); g.bindFramebuffer(g.READ_FRAMEBUFFER, f); g.readPixels(PX[0], p.canvas.height - 1 - PX[1], 1, 1, g.RGBA, g.UNSIGNED_BYTE, a); const st = g.checkFramebufferStatus(g.READ_FRAMEBUFFER); g.bindFramebuffer(g.READ_FRAMEBUFFER, rf); return [Array.from(a), st, g.getError()]; }, PXY)));
  console.log('state:', JSON.stringify(st), 'time', Date.now() - t0, 'ms');
  console.log('px:', JSON.stringify(px || (st && st.px)));
  if (process.env.EVALEND) console.log('evalend:', await pg.evaluate((e) => { try { return String((0, eval)(e)); } catch (x) { return 'error: ' + x.message; } }, process.env.EVALEND));
  if (out) await pg.locator('#stage').screenshot({ path: out });
  if (process.env.LOG) { const l = await pg.evaluate(() => window.player && window.player.log.join('\n')); console.log(l); }
  if (process.env.GLLOG) console.log((await pg.evaluate(() => (window.player.host.stats().log || []).join('\n'))));
  await br.close(); srv.close();
})();
