// Headless Chromium test for the shared-memory/no-JSPI worker variant: node web/pptest_t.js <swf> <out.png>
// env GEN=/home/user/work/gen_ppt ELF_DIR=/home/user/work/pp403 TESTDIR WAIT=ms QS='&x=1'
const http = require('http'), fs = require('fs'), path = require('path'); const { chromium, firefox } = require('playwright');
const R = path.join(__dirname, '..'), GEN = process.env.GEN || '/home/user/work/gen_ppt', ELFD = process.env.ELF_DIR || '/home/user/work/pp403';
const swf = process.argv[2] || 'st3d.swf', out = process.argv[3] || '/tmp/ppt.png';
const map = (u) => { if (u.startsWith('/assets/')) { const n = u.slice(8); if (n === 'gles2_sigs.json') return path.join(R, 'host/gles2_sigs.json'); return (/^flash.*\.wasm$/.test(n) || n === 'got.json') ? path.join(GEN, n) : path.join(ELFD, n); }
  if (u.startsWith('/tests/')) return path.join(process.env.TESTDIR || path.join(R, 'tools/tests'), u.slice(7)); return path.join(__dirname, u === '/' ? 'pp_t.html' : u.slice(1)); };
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.json': 'application/json' };
const srv = http.createServer((q, r) => { const f = map(q.url.split('?')[0]); if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
  r.writeHead(200, { 'content-length': fs.statSync(f).size, 'content-type': types[path.extname(f)] || 'application/octet-stream', 'cross-origin-opener-policy': 'same-origin', 'cross-origin-embedder-policy': 'require-corp', 'cross-origin-resource-policy': 'same-origin' }); fs.createReadStream(f).pipe(r); });
(async () => {
  await new Promise((r) => srv.listen(0, r)); const base = `http://localhost:${srv.address().port}`;
  const jf = (process.env.JSF || '') + ' --liftoff-only' + (process.env.STACKKB ? ' --stack-size=' + process.env.STACKKB : '');   // NB: this V8 (Chromium 158) has no --no-experimental-wasm-jspi: an unrecognised flag makes V8 ignore ALL flags after it. JSPI is hidden inside the worker instead (pp_worker.js).
  const br = process.env.BROWSER === 'firefox' ? await firefox.launch({ firefoxUserPrefs: { 'javascript.options.wasm_js_promise_integration': false, 'webgl.force-enabled': true, 'webgl.enable-webgl2': true, 'gfx.offscreencanvas.enabled': true } })   // BROWSER=firefox: run under xvfb-run -a -s "-screen 0 1280x1024x24 +extension GLX"
    : await chromium.launch({ args: [...(process.env.XARGS ? process.env.XARGS.split('|') : []), '--js-flags=' + jf, '--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
  const pg = await (await br.newContext()).newPage(); pg.on('console', (m) => console.log('[page]', m.text().slice(0, 300))); pg.on('pageerror', (e) => console.log('[pageerror]', e.message));
  const t0 = Date.now(); await pg.goto(`${base}/pp_t.html?swf=/tests/${swf}${process.env.QS || ''}`);
  let last = null; if (process.env.QUIET) await pg.waitForTimeout(+process.env.WAIT || 10000);   // QUIET=1: no polling, one probe at the end
  while (Date.now() - t0 < (+process.env.WAIT || 60000) || process.env.QUIET && !last) { if (!process.env.QUIET) await pg.waitForTimeout(1000); last = await Promise.race([pg.evaluate(() => window.ppt.probe()), new Promise((r) => setTimeout(() => r(null), 3000))]); if (last && last.px && last.px[1] > 100 && last.px[0] < 80 && !process.env.FULL) break; if (process.env.QUIET) break; }
  if (process.env.CLICK || process.env.KEYS) {   // same CLICK=x,y / KEYS=Space@ms,... / CLICKWAIT semantics as web/pptest.js (real DOM events on the page canvas, forwarded to the worker)
    const kt0 = Date.now(); if (process.env.CLICK) { const [cx, cy] = process.env.CLICK.split(',').map(Number); await pg.locator('#stage').click({ position: { x: cx, y: cy } }); if (!(process.env.KEYS || '').includes('@')) await pg.waitForTimeout(+process.env.CLICKWAIT || 4000); }
    if (process.env.KEYS) { const ks = process.env.KEYS.split(',').map((k, i) => { const [n, t] = k.split('@'); return { n, t: t === undefined ? i * 300 : +t }; }).sort((x, y) => x.t - y.t);
  if (last && last.swapT && last.swapT.length > 40) { const t = last.swapT, a = t[t.length - 1], k = t.findIndex((x) => x > a - 5000); console.log('fps (last 5 s):', ((t.length - 1 - k) * 1000 / (a - t[k])).toFixed(1), 'swaps total', t.length); }
      for (const k of ks) { const w = kt0 + k.t - Date.now(); if (w > 0) await pg.waitForTimeout(w); await pg.keyboard.down(k.n); await pg.waitForTimeout(+process.env.KEYHOLD || 80); await pg.keyboard.up(k.n); if (!process.env.KEYS.includes('@')) await pg.waitForTimeout(220); }
      if (process.env.KEYS.includes('@')) { const w = kt0 + (+process.env.CLICKWAIT || 8000) - Date.now(); if (w > 0) await pg.waitForTimeout(w); } else await pg.waitForTimeout(+process.env.CLICKWAIT || 4000); }
    last = await Promise.race([pg.evaluate((a) => window.ppt.probe(...a), process.env.PX ? process.env.PX.split(',').map(Number) : []), new Promise((r) => setTimeout(() => r(null), 3000))]) || last; }
  if (process.env.SHOTS) { const [iv, n] = process.env.SHOTS.split(',').map(Number); for (let i = 0; i < n; i++) { await pg.waitForTimeout(iv); await pg.locator('#stage').screenshot({ path: out.replace(/\.png$/, '') + '-' + i + '.png' }); } }
  if (process.env.VFSDUMP) console.log('localStorage ppvfs:', JSON.stringify(await pg.evaluate(() => Object.keys(localStorage).filter((k) => k.startsWith('ppvfs:')).map((k) => k + ' (' + localStorage.getItem(k).length + ')'))));
  console.log('audio frames received by page:', await pg.evaluate(() => window.ppt.audioFrames || 0), 'ctx state:', await pg.evaluate(() => 'n/a'));
  console.log('info:', JSON.stringify(await pg.evaluate(() => window.ppt.info))); console.log('elapsed ms:', Date.now() - t0);
  console.log('log:', (await pg.evaluate(() => window.ppt.logs.join(''))).slice(-(+process.env.LOGN || 1500)));
  if (last) { console.log('marks:', JSON.stringify(last.marks), 'input events delivered:', last.nev); console.log('frames:', last.frames, 'glCalls:', last.glCalls); console.log('px:', JSON.stringify(last.px)); console.log('stats(worker0 host_block):', JSON.stringify(last.stats), 'hostGL:', JSON.stringify(last.gl), 'baton hold ms per role:', JSON.stringify(last.holdMs), 'acquisitions:', JSON.stringify(last.acqs)); } else console.log('worker unresponsive (blocked?)');
  if (last && last.prof) fs.writeFileSync(process.env.PROFOUT || '/tmp/prof.json', JSON.stringify({ ring: last.ring, prof: last.prof, swapT: last.swapT }));
  await pg.locator('#stage').screenshot({ path: out }); await br.close(); srv.close(); process.exit(0);
})();
