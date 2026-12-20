// Corpus runner: one headless Chromium, every SWF in tools/tests/corpus (or the names given) in its own page with a timeout.
//   node tools/corpus.js [names...]   env: GEN=/home/user/work/gen_pp ELF_DIR=... WASM= BR= TMO=ms(30000) PAR=2 OUT=/tmp/corpus.json MD=/tmp/corpus.md
// Per SWF: verdict (pass = centre pixel (0,204,0); FAIL(code) = (204,code,err) from T.hx / as2gen.py; TRAP; HANG = no verdict), time to verdict, presented frames
// (SwapBuffers/2D presents counted by window.player.swapT / canvas dataset), `TRAP: ...` / call_ind_miss addresses, unimplemented PPB calls (log lines "unhandled"/"unimpl"), page errors.
const http = require('http'), fs = require('fs'), path = require('path');
const { chromium } = require('playwright');
const R = path.join(__dirname, '..'), GEN = process.env.GEN || '/home/user/work/gen_pp', ELFD = process.env.ELF_DIR || '/home/user/work/pp403', CDIR = process.env.CDIR || 'corpus', CD = path.join(R, 'tools/tests', CDIR);
const map = (u) => { if (u.startsWith('/assets/')) { const n = u.slice(8); if (n === 'gles2_sigs.json') return path.join(R, 'host/gles2_sigs.json'); return ['flash.wasm', 'got.json'].includes(n) ? path.join(GEN, n === 'flash.wasm' ? (process.env.WASM || n) : n) : path.join(ELFD, n); }
  if (u.startsWith('/tests/')) return path.join(R, 'tools/tests', u.slice(7)); return path.join(R, 'web', u === '/' ? 'pp.html' : u.slice(1)); };
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.json': 'application/json' };
const LOGS = {};
const srv = http.createServer((q, r) => { const lm = q.url.match(new RegExp('^/tests/' + CDIR + '/__log\\?(.*)$')); if (lm) { const sw = (q.headers.referer || '').match(/swf=\/tests\/\w+\/(\w+)\.swf/); const k = sw ? sw[1] : '?'; (LOGS[k] = LOGS[k] || []).push(decodeURIComponent(lm[1])); r.writeHead(200); return r.end('ok'); }
  let f = map(q.url.split('?')[0]); let enc = null; if (process.env.BR && f.endsWith('.wasm') && fs.existsSync(f + '.br')) { f += '.br'; enc = 'br'; }
  if (!fs.existsSync(f) || fs.statSync(f).isDirectory()) { r.writeHead(404); return r.end(); } r.writeHead(200, { 'content-type': types[path.extname(f.replace(/\.br$/, ''))] || 'application/octet-stream', ...(enc ? { 'content-encoding': enc } : {}) }); fs.createReadStream(f).pipe(r); });
const TMO = +process.env.TMO || 30000, PAR = +process.env.PAR || 2;
async function runOne(br, base, name) {
  const t0 = Date.now(), res = { name, verdict: 'HANG', ms: 0, frames: 0, traps: [], misses: [], unimpl: [], errors: [] };
  const ctx = await br.newContext(); const pg = await ctx.newPage(); const logs = []; const tmo = (p, ms) => Promise.race([p, new Promise((_, rj) => setTimeout(() => rj(new Error('blocked')), ms))]);
  pg.on('console', (m) => logs.push(m.text())); pg.on('pageerror', (e) => res.errors.push(e.message.slice(0, 160)));
  try {
    await pg.goto(`${base}/pp.html?swf=/tests/${CDIR}/${name}.swf${process.env.QS || ''}`);
    let last = null, stable = 0;
    while (Date.now() - t0 < TMO) {
      await pg.waitForTimeout(500);
      let st; try { st = await tmo(pg.evaluate(() => { try { const g = window.player.gl, b = new Uint8Array(4); g.readPixels(160, 120, 1, 1, g.RGBA, g.UNSIGNED_BYTE, b); return { px: Array.from(b), sw: (window.player.swapT || []).length }; } catch (e) { return { px: null, sw: 0 }; } }), logs.some((l) => /^started|\] started/.test(l)) ? 20000 : 120000); } catch (e) { res.verdict = 'HANG(main thread blocked)'; try { const cdp = await tmo(ctx.newCDPSession(pg), 4000); await tmo(cdp.send('Debugger.enable'), 4000); const pa = new Promise((r) => cdp.once('Debugger.paused', r)); cdp.send('Debugger.pause').catch(() => {}); const ev = await tmo(pa, 6000); res.stack = ev.callFrames.slice(0, 14).map((c) => c.functionName || ('wasm@' + c.location.columnNumber)); } catch (e2) { res.stack = ['(no stack: ' + e2.message.slice(0, 50) + ')']; } break; }
      res.frames = st.sw; const p = st.px; if (!p) continue;
      if (p[0] === 0 && p[1] === 204 && p[2] === 0) { res.verdict = 'PASS'; break; }
      if (p[0] === 204 && p[2] < 255) { res.verdict = 'FAIL(' + p[1] + (p[2] ? ',err' + p[2] : '') + ')'; break; }
      if (logs.some((l) => /TRAP/.test(l))) { await pg.waitForTimeout(300); res.verdict = 'TRAP'; break; }
    }
    res.ms = Date.now() - t0;
    try { res.jit = await tmo(pg.evaluate(() => window.player.jit && window.player.jit.stats), 3000); } catch (e) {}   // QS='&jit=1': NanoJIT bridge stats
    const lg = logs.join('\n') + '\n' + (await tmo(pg.locator('#log').textContent(), 3000).catch(() => ''));
    for (const l of lg.split('\n')) { if (/TRAP/.test(l)) res.traps.push(l.trim().slice(0, 140)); const m = l.match(/call_ind_miss @0x([0-9a-f]+)/); if (m && !res.misses.includes(m[1])) res.misses.push(m[1]); if (/unhandled|unimpl|not implemented/i.test(l) && /PPB|ppb/.test(l)) res.unimpl.push(l.trim().slice(0, 140)); }
    res.traps = [...new Set(res.traps)].slice(0, 4); res.unimpl = [...new Set(res.unimpl)].slice(0, 6);
    if (res.verdict.startsWith('HANG') && res.traps.length) res.verdict = 'TRAP';
  } catch (e) { res.errors.push('runner: ' + e.message.slice(0, 120)); }
  res.msgs = LOGS[name] || []; if (res.verdict !== 'PASS') res.tail = logs.filter((l) => !/mmap addr|PPB_GetInterface|GetSetting|SharedObjects/.test(l)).slice(-6).map((l) => l.slice(0, 160)); await tmo(ctx.close(), 5000).catch(() => {}); return res;
}
(async () => {
  await new Promise((r) => srv.listen(0, r)); const base = `http://localhost:${srv.address().port}`;
  const names = process.argv.length > 2 ? process.argv.slice(2).map((s) => s.replace(/\.swf$/, '')) : fs.readdirSync(CD).filter((f) => f.endsWith('.swf')).map((f) => f.slice(0, -4)).sort();
  const br = await chromium.launch({ ...(process.env.CHROME ? { executablePath: process.env.CHROME } : {}), args: ['--js-flags=--wasm-stack-switching-stack-size=131072 --liftoff-only --stack-size=60000', '--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--autoplay-policy=no-user-gesture-required'] });
  const out = [], q = names.slice(); await Promise.all(Array.from({ length: PAR }, async () => { while (q.length) { const n = q.shift(); const r = await runOne(br, base, n); out.push(r); fs.writeFileSync(process.env.OUT || '/tmp/corpus.json', JSON.stringify(out, null, 1)); console.log(`${r.verdict.padEnd(12)} ${n.padEnd(18)} ${String(r.ms).padStart(6)}ms frames=${r.frames} ${r.misses.length ? 'miss=' + r.misses.join(',') : ''} ${r.traps[0] || ''} ${(r.tail || []).slice(-3).join(' ## ')} ${r.stack ? 'stack: ' + r.stack.join(' < ') : ''}`); } }));
  out.sort((a, b) => a.name.localeCompare(b.name)); br.close().catch(() => {}); srv.close();
  fs.writeFileSync(process.env.OUT || '/tmp/corpus.json', JSON.stringify(out, null, 1));
  const md = ['| test | result | ms | frames | lift misses | traps / unimplemented PPB / errors |', '|---|---|---|---|---|---|', ...out.map((r) => `| ${r.name} | ${r.verdict} | ${r.ms} | ${r.frames} | ${r.misses.join(' ')} | ${[...r.traps, ...r.unimpl, ...r.errors, ...(r.msgs || []).slice(0, 2), ...(r.stack ? ['stack: ' + r.stack.slice(0, 8).join(' < ')] : [])].join('; ').replace(/\|/g, '/')} |`)];
  fs.writeFileSync(process.env.MD || '/tmp/corpus.md', md.join('\n') + '\n'); console.log(`pass ${out.filter((r) => r.verdict === 'PASS').length}/${out.length}`);
})();
