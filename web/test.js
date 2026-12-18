// Headless browser test: serves web/ + wasm assets, loads SWFs in Chromium (Playwright) and screenshots the canvas.
// usage: node web/test.js   (env GEN=/home/user/work/gen32p ELF_DIR=/home/user/work/fp32)
const http = require('http'), fs = require('fs'), path = require('path');
const { chromium } = require('playwright');
const R = path.join(__dirname, '..'), GEN = process.env.GEN || '/home/user/work/gen32p', ELFD = process.env.ELF_DIR || '/home/user/work/fp32';
const OUT = path.join(R, 'docs');
const map = (u) => {
  if (u.startsWith('/assets/')) { const n = u.slice(8); return ['flash.wasm', 'got.json'].includes(n) ? path.join(GEN, n) : path.join(ELFD, n); }
  if (u.startsWith('/tests/')) return path.join(R, 'tools/tests', u.slice(7));
  return path.join(__dirname, u === '/' ? 'index.html' : u.slice(1));
};
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.json': 'application/json' };
const srv = http.createServer((q, r) => { const f = map(q.url.split('?')[0]); if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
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
  await br.close(); srv.close(); process.exit(fail ? 1 : 0);
})();
