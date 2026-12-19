// THREADS=1: threads backend (GEN defaults to gen_ppt, serves COOP/COEP, page ?threads=1; Session 52)
// <flash-wasm-player> element API test (Session 50): node web/eltest.js  (env GEN=/home/user/work/gen_pp, BROWSER=firefox, PAGE=eltest|lcpage)
// Serves web/ as the site layout (/flashwasm.js, /js/*, /assets/*) and the test pages from tools/tests/pages/.
const http = require('http'), fs = require('fs'), path = require('path');
const { chromium, firefox } = require('playwright');
const R = path.join(__dirname, '..'), TH = !!process.env.THREADS, GEN = process.env.GEN || (process.env.THREADS ? '/home/user/work/gen_ppt' : '/home/user/work/gen_pp'), ELFD = process.env.ELF_DIR || '/home/user/work/pp403';
const map = (u) => { if (u === '/flashwasm.js') return path.join(__dirname, 'flashwasm.js'); if (u.startsWith('/js/')) return path.join(__dirname, u.slice(4));
  if (u.startsWith('/assets/')) { const n = u.slice(8); if (n === 'gles2_sigs.json') return path.join(R, 'host/gles2_sigs.json'); return (n === 'flash.wasm' || n === 'flash_t.wasm') ? path.join(GEN, process.env.WASM || 'flash.wasm') : n === 'got.json' ? path.join(GEN, n) : path.join(ELFD, n); }
  if (u.startsWith('/tests/')) return path.join(R, 'tools/tests', u.slice(7)); if (u.startsWith('/pages/')) return path.join(R, 'tools/tests/pages', u.slice(7)); return null; };
const types = { '.css': 'text/css', '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.json': 'application/json' };
const srv = http.createServer((q, r) => { const f = map(q.url.split('?')[0]); if (!f || !fs.existsSync(f)) { console.log('404', q.url); r.writeHead(404); return r.end(); } r.writeHead(200, { ...(TH ? { 'cross-origin-opener-policy': 'same-origin', 'cross-origin-embedder-policy': 'require-corp' } : {}), 'content-length': fs.statSync(f).size, 'content-type': types[path.extname(f)] || 'application/octet-stream' }); fs.createReadStream(f).pipe(r); });
(async () => {
  await new Promise((r) => srv.listen(0, r)); const base = `http://localhost:${srv.address().port}`, page = process.env.PAGE || 'eltest';
  const br = await (process.env.BROWSER === 'firefox' ? firefox.launch({ firefoxUserPrefs: { 'javascript.options.wasm_js_promise_integration': true, 'webgl.force-enabled': true, 'webgl.enable-webgl2': true } })
    : chromium.launch({ args: ['--js-flags=--wasm-stack-switching-stack-size=131072 --liftoff-only --stack-size=60000', '--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--autoplay-policy=no-user-gesture-required'] }));
  const ctx = await br.newContext(); const pg = await ctx.newPage(); pg.on('console', (m) => console.log('[page]', m.text().slice(0, 400))); pg.on('pageerror', (e) => console.log('[pageerror]', e.message));
  await pg.goto(`${base}/pages/${page}.html${process.env.QS || (TH ? '?threads=1' : '')}`);
  // PAGES='lcrole.html?role=recv,lcrole.html?role=send': extra tabs of the same browser context (BroadcastChannel is shared), opened 1 s apart; results printed per tab
  const extra = []; for (const u of (process.env.PAGES || '').split(',').filter(Boolean)) { await pg.waitForTimeout(1000); const p2 = await ctx.newPage(); p2.on('console', (m) => { if (/EIREPORT|CHK/.test(m.text())) console.log('[tab ' + u + ']', m.text().slice(0, 300)); }); await p2.goto(`${base}/pages/${u}`); extra.push([u, p2]); }
  const t0 = Date.now(); while (Date.now() - t0 < (+process.env.WAIT || 100000)) { if (await pg.evaluate(() => window.TESTDONE)) break; await pg.waitForTimeout(300); }
  for (const [u, p2] of extra) { const t1 = Date.now(); while (Date.now() - t1 < 30000 && !(await p2.evaluate(() => window.TESTDONE))) await p2.waitForTimeout(300); console.log('TABRESULT', u, JSON.stringify(await p2.evaluate(() => window.RESULTS))); }
  console.log('RESULT', JSON.stringify(await pg.evaluate(() => window.RESULTS)));
  await pg.screenshot({ path: process.env.SHOT || '/tmp/claude-0/s/038445781107/scratchpad/s50/' + page + '.png' }); await br.close(); srv.close();
})();
