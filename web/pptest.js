// Headless Chromium test for the PPAPI player: node web/pptest.js <swf> <out.png>  (env GEN=/home/user/work/gen_pp ELF_DIR=/home/user/work/pp403)
const http = require('http'), fs = require('fs'), path = require('path');
const { chromium } = require('playwright');
const R = path.join(__dirname, '..'), GEN = process.env.GEN || '/home/user/work/gen_pp', ELFD = process.env.ELF_DIR || '/home/user/work/pp403';
const swf = process.argv[2] || 'st3d.swf', out = process.argv[3] || path.join(R, 'docs/pp-st3d.png');
const map = (u) => { if (u.startsWith('/assets/')) { const n = u.slice(8); if (n === 'gles2_sigs.json') return path.join(R, 'host/gles2_sigs.json'); return ['flash.wasm', 'got.json'].includes(n) ? path.join(GEN, n === 'flash.wasm' ? (process.env.WASM || n) : n) : path.join(ELFD, n); }
  if (u.startsWith('/tests/')) return path.join(R, 'tools/tests', u.slice(7)); return path.join(__dirname, u === '/' ? 'pp.html' : u.slice(1)); };
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.json': 'application/json' };
const srv = http.createServer((q, r) => { let f = map(q.url.split('?')[0]); let enc = null; if (process.env.BR && f.endsWith('.wasm') && fs.existsSync(f + '.br')) { f += '.br'; enc = 'br'; }  /* BR=1: serve <wasm>.br with Content-Encoding: br */ if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); } r.writeHead(200, { 'content-type': types[path.extname(f.replace(/\.br$/, ''))] || 'application/octet-stream', ...(enc ? { 'content-encoding': enc } : {}) }); fs.createReadStream(f).pipe(r); });
(async () => {
  await new Promise((r) => srv.listen(0, r)); const base = `http://localhost:${srv.address().port}`;
  const br = await chromium.launch({ args: ['--js-flags=--wasm-stack-switching-stack-size=131072 --liftoff-only --stack-size=60000', '--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--autoplay-policy=no-user-gesture-required'] }); const pg = await br.newPage();
  pg.on('console', (m) => console.log('[page]', m.text().slice(0, 300))); pg.on('pageerror', (e) => console.log('[pageerror]', e.message));
  if (process.env.GLSRC) await pg.addInitScript(() => { for (const C of [WebGL2RenderingContext, WebGLRenderingContext]) { const o = C.prototype.shaderSource; C.prototype.shaderSource = function (sh, src) { console.log('SHADER:\n' + src); return o.call(this, sh, src); }; const d = C.prototype.drawElements; C.prototype.drawElements = function (...a) { console.log('DRAWEL ' + a.join(',') + ' err=' + this.getError()); return d.apply(this, a); }; const e = C.prototype.getProgramParameter; } });
  if (process.env.AUDIO) await pg.addInitScript(() => { window.__aud = []; const o = AudioBufferSourceNode.prototype.start; AudioBufferSourceNode.prototype.start = function (...a) { try { window.__aud.push(new Float32Array(this.buffer.getChannelData(0))); } catch (e) {} return o.apply(this, a); }; });
  await pg.goto(`${base}/pp.html?swf=/tests/${swf}${process.env.PPB_TRACE ? '&trace=1' : ''}${process.env.GLLOG ? '&gllog=1' : ''}${process.env.QS || ''}`);
  await pg.waitForTimeout(+process.env.WAIT || 20000);
  if (process.env.PERF) { // PERF=ms: fps + frame-time stats over the window; PROF=file.json: CPU profile (CDP) of the same window
    const cdp = process.env.PROF ? await pg.context().newCDPSession(pg) : null; if (cdp) { await cdp.send('Profiler.enable'); await cdp.send('Profiler.setSamplingInterval', { interval: 500 }); await cdp.send('Profiler.start'); }
    const n0 = await pg.evaluate(() => (window.player.swapT || []).length); const t0 = Date.now(); await pg.waitForTimeout(+process.env.PERF);
    if (cdp) { const { profile } = await cdp.send('Profiler.stop'); fs.writeFileSync(process.env.PROF, JSON.stringify(profile)); }
    console.log('perf:', JSON.stringify(await pg.evaluate(([n0, ms]) => { const t = window.player.swapT.slice(n0), d = []; for (let i = 1; i < t.length; i++) d.push(t[i] - t[i - 1]); d.sort((a, b) => a - b);
      return { swaps: t.length, fps: +(t.length * 1000 / ms).toFixed(1), meanMs: +(d.reduce((a, b) => a + b, 0) / (d.length || 1)).toFixed(1), p50: d[d.length >> 1], p95: d[Math.floor(d.length * 0.95)], max: d[d.length - 1] }; }, [n0, Date.now() - t0])));
  }
  if (process.env.DIFF) { // DIFF=x,y,w,h (top-left coords): count canvas pixels that change between 4 snapshots 600 ms apart (video/animation check)
    const [x, y, w, h] = process.env.DIFF.split(',').map(Number); const snap = () => pg.evaluate(([x, y, w, h]) => { const g = window.player.gl, H = window.player.canvas.height, b = new Uint8Array(w * h * 4); g.readPixels(x, H - y - h, w, h, g.RGBA, g.UNSIGNED_BYTE, b); return Array.from(b); }, [x, y, w, h]);
    let prev = await snap(); const res = []; for (let i = 0; i < 4; i++) { await pg.waitForTimeout(600); const cur = await snap(); let n = 0; for (let j = 0; j < cur.length; j += 4) if (Math.abs(cur[j] - prev[j]) + Math.abs(cur[j + 1] - prev[j + 1]) + Math.abs(cur[j + 2] - prev[j + 2]) > 30) n++; res.push(n); prev = cur; } console.log('diff:', JSON.stringify(res), 'of', w * h);
  }
  if (process.env.CLICK) { const [cx, cy] = process.env.CLICK.split(',').map(Number); await pg.locator('#stage').click({ position: { x: cx, y: cy } }); await pg.waitForTimeout(+process.env.CLICKWAIT || 8000); }
  if (process.env.KEYS) { for (const k of process.env.KEYS.split(',')) { await pg.keyboard.press(k); await pg.waitForTimeout(300); } await pg.waitForTimeout(+process.env.CLICKWAIT || 8000); }
  if (process.env.WHEEL) { const [wx, wy, dy] = process.env.WHEEL.split(',').map(Number); await pg.mouse.move(wx, wy); await pg.mouse.wheel(0, dy); await pg.waitForTimeout(+process.env.CLICKWAIT || 3000); }  // WHEEL=x,y,deltaY (page coords; canvas is at 0,0)
  console.log('log:', (await pg.locator('#log').textContent()).split(/(?=import call:|\[pp\]|TRAP)/).filter((l) => !/mmap addr|PPB_GetInterface/.test(l)).join('').slice(-(+process.env.LOGN || 2500)));
  console.log('canvas:', JSON.stringify(await pg.evaluate(() => ({ ...document.getElementById('stage').dataset, glCalls: window.player && window.player.glCalls }))));
  if (process.env.GLLOG) console.log('gllog:', await pg.evaluate(() => (window.player.glLog || []).join(' ')));
  console.log('px:', JSON.stringify(await pg.evaluate(() => { const g = window.player.gl; const b = new Uint8Array(4); g.readPixels(160, 120, 1, 1, g.RGBA, g.UNSIGNED_BYTE, b); return Array.from(b); })));
  if (process.env.PX) console.log('pxs:', JSON.stringify(await pg.evaluate((l) => { const g = window.player.gl, H = window.player.canvas.height; return l.split(';').map((q) => { const [x, y] = q.split(',').map(Number); const b = new Uint8Array(4); g.readPixels(x, H - 1 - y, 1, 1, g.RGBA, g.UNSIGNED_BYTE, b); return [x, y, ...b]; }); }, process.env.PX)));
  if (process.env.AUDIO) console.log('audio:', JSON.stringify(await pg.evaluate(() => { const c = window.__aud, n = c.reduce((a, b) => a + b.length, 0), all = new Float32Array(n); let o = 0; for (const b of c) { all.set(b, o); o += b.length; }
    let s2 = 0, pk = 0, zc = 0, f = -1, l = -1; for (let i = 0; i < n; i++) { s2 += all[i] * all[i]; pk = Math.max(pk, Math.abs(all[i])); if (i && all[i - 1] < 0 && all[i] >= 0) { zc++; if (f < 0) f = i; l = i; } }
    const rate = window.player && window.player.audio && window.player.audio.ctx ? window.player.audio.ctx.sampleRate : 0; return { chunks: c.length, frames: n, rate, rms: Math.sqrt(s2 / (n || 1)), peak: pk, hz: l > f ? (zc - 1) * rate / (l - f) : 0, ctxState: window.player.audio && window.player.audio.ctx && window.player.audio.ctx.state }; })));
  console.log('events:', await pg.evaluate(() => document.getElementById('stage').dataset.events));
  await pg.locator('#stage').screenshot({ path: out }); await br.close(); srv.close();
})();
