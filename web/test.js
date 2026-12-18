// Headless browser test: serves web/ + wasm assets, loads SWFs in Chromium (Playwright) and screenshots the canvas.
// usage: node web/test.js   (env GEN=/home/user/work/gen32p ELF_DIR=/home/user/work/fp32)
const http = require('http'), fs = require('fs'), path = require('path');
const { chromium } = require('playwright');
const R = path.join(__dirname, '..'), GEN = process.env.GEN || '/home/user/work/gen32p', ELFD = process.env.ELF_DIR || '/home/user/work/fp32';
const OUT = path.join(R, 'docs');
const map = (u) => {
  if (u.startsWith('/assets/')) { const n = u.slice(8); return ['flash.wasm', 'flash.wasm.gz', 'flash.wasm.br', 'got.json'].includes(n) ? path.join(GEN, n) : path.join(ELFD, n); }
  if (u.startsWith('/tests/')) return path.join(R, 'tools/tests', u.slice(7));
  return path.join(__dirname, u === '/' ? 'index.html' : u.slice(1));
};
const types = { '.gz': 'application/octet-stream', '.br': 'application/octet-stream', '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.json': 'application/json' };
// WASM_ENC=br serves flash.wasm.br as Content-Encoding: br (transparent to fetch); WASM_ENC=gz lets the page inflate flash.wasm.gz itself
const ENC = process.env.WASM_ENC || '';
const srv = http.createServer((q, r) => { let f = map(q.url.split('?')[0]);
  if (f.endsWith('/flash.wasm.gz') && ENC !== 'gz') f += '.nonexistent';
  if (f.endsWith('/flash.wasm') && ENC === 'br' && fs.existsSync(f + '.br')) { r.writeHead(200, { 'content-type': 'application/wasm', 'content-encoding': 'br' }); return fs.createReadStream(f + '.br').pipe(r); }
  if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
  r.writeHead(200, { 'content-type': types[path.extname(f)] || 'application/octet-stream' }); fs.createReadStream(f).pipe(r); });
(async () => {
  await new Promise((r) => srv.listen(0, r)); const base = `http://localhost:${srv.address().port}`;
  const br = await chromium.launch(); let fail = 0;
  const frames = (pg) => pg.evaluate(() => +document.getElementById('stage').dataset.frames || 0);
  const open = async (swf) => { const pg = await br.newPage(); pg.on('console', (m) => process.env.V && console.log('[page]', m.text()));
    pg.on('pageerror', (e) => console.log('[pageerror]', e.message));
    await pg.goto(`${base}/index.html?swf=/tests/${swf}`);
    await pg.waitForFunction(() => +document.getElementById('stage').dataset.frames >= 5, null, { timeout: 120000 }); return pg; };
  const shot = (pg, n) => pg.locator('#stage').screenshot({ path: path.join(OUT, n) });
  for (const [swf, png] of [['shapes.swf', 'web-shapes.png'], ['as3.swf', 'web-as3.png']]) {
    try { const pg = await open(swf); await pg.waitForTimeout(1500); await shot(pg, png); console.log('ok', swf, 'frames', await frames(pg)); await pg.close(); }
    catch (e) { console.log('FAIL', swf, e.message); fail++; }
  }
  try { const pg = await open('click.swf'); await pg.waitForTimeout(1500); await shot(pg, 'web-click-before.png');
    const b = await pg.locator('#stage').boundingBox(); await pg.mouse.move(b.x + 100, b.y + 100); await pg.mouse.down(); await pg.mouse.up(); await pg.waitForTimeout(1500);
    await shot(pg, 'web-click-after.png');
    const px = await pg.evaluate(() => { const c = document.getElementById('stage'); return Array.from(c.getContext('2d').getImageData(100, 100, 1, 1).data); });
    console.log('click pixel', px, (px[1] > 150 && px[0] < 100) ? 'ok' : 'FAIL'); if (!(px[1] > 150 && px[0] < 100)) fail++; await pg.close(); }
  catch (e) { console.log('FAIL click', e.message); fail++; }
  const px = async (pg, x, y) => pg.evaluate(([x, y]) => Array.from(document.getElementById('stage').getContext('2d').getImageData(x, y, 1, 1).data), [x, y]);
  try { const pg = await open('load.swf'); await pg.waitForTimeout(2500); const p = await px(pg, 100, 100); const ok = p[1] > 150 && p[0] < 100; console.log('load pixel', p, ok ? 'ok' : 'FAIL'); if (!ok) fail++; await pg.close(); }
  catch (e) { console.log('FAIL load', e.message); fail++; }
  try { const pg = await open('key.swf'); await pg.waitForTimeout(1000); await pg.locator('#stage').click({ position: { x: 5, y: 5 } }); await pg.waitForTimeout(500);
    const p0 = await px(pg, 100, 100); await pg.keyboard.press('b'); await pg.waitForTimeout(1000); const p1 = await px(pg, 100, 100);
    await pg.keyboard.press('a'); await pg.waitForTimeout(1000); const p2 = await px(pg, 100, 100); await shot(pg, 'web-key.png');
    const ok = p0[0] > 150 && p1[2] > 150 && p1[0] < 100 && p2[1] > 150 && p2[0] < 100; console.log('key pixels', p0, p1, p2, ok ? 'ok' : 'FAIL'); if (!ok) fail++; await pg.close(); }
  catch (e) { console.log('FAIL key', e.message); fail++; }
  try { const pg = await open('perf.swf'); const f0 = await frames(pg), t0 = Date.now(); await pg.waitForTimeout(10000); const f1 = await frames(pg);
    const first = await pg.evaluate(() => +document.getElementById('stage').dataset.first);
    console.log(`perf: first_frame_ms=${first} fps=${((f1 - f0) * 1000 / (Date.now() - t0)).toFixed(1)}`); await pg.close(); }
  catch (e) { console.log('FAIL perf', e.message); fail++; }
  await br.close(); srv.close(); process.exit(fail ? 1 : 0);
})();
