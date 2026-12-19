// Ruffle regression corpus runner (PPAPI wasm player, headless Chromium, trace() captured via flashlog.txt sink, see docs/NOTES.md Session 15).
//   node tools/ruffle_run.js <kind> [name-substring-filter] ; env: RC=/home/user/work/ruffle_corpus/ruffle/tests/tests/swfs  OUTD=/home/user/work/ruffle_runs
//   PAR=3 LIMIT=n (first n tests) OFFSET=k GEN WASM BR  MAXMS=90000  SKIPDONE=1 (default; resumes from OUTD/<kind>.jsonl)
// Test files are untrusted: they are only fed to the player as SWF bytes (never executed, never copied into the repo).
const http = require('http'), fs = require('fs'), path = require('path'), zlib = require('zlib');
const { chromium } = require('playwright');
const R = path.join(__dirname, '..'), GEN = process.env.GEN || '/home/user/work/gen_pp', ELFD = process.env.ELF_DIR || '/home/user/work/pp403';
const RC = process.env.RC || '/home/user/work/ruffle_corpus/ruffle/tests/tests/swfs', OUTD = process.env.OUTD || '/home/user/work/ruffle_runs';
const kind = process.argv[2] || 'avm2', filt = process.argv[3] || '', PAR = +process.env.PAR || 3, MAXMS = +process.env.MAXMS || 90000;
const map = (u) => { if (u.startsWith('/assets/')) { const n = u.slice(8); if (n === 'gles2_sigs.json') return path.join(R, 'host/gles2_sigs.json'); return ['flash.wasm', 'got.json'].includes(n) ? path.join(GEN, n === 'flash.wasm' ? (process.env.WASM || n) : n) : path.join(ELFD, n); }
  if (u.startsWith('/rc/')) { const p = u.slice(4).split('/'); if (p.some((x) => x === '..' || x === '')) return null; return path.join(RC, ...p); } return path.join(R, 'web', u === '/' ? 'pp.html' : u.slice(1)); };
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.json': 'application/json' };
const srv = http.createServer((q, r) => { let f = map(decodeURIComponent(q.url.split('?')[0])), enc = null; if (!f) { r.writeHead(404); return r.end(); }
  if (process.env.BR && f.endsWith('.wasm') && fs.existsSync(f + '.br')) { f += '.br'; enc = 'br'; }
  if (!fs.existsSync(f) || fs.statSync(f).isDirectory()) { r.writeHead(404); return r.end(); }
  r.writeHead(200, { 'content-type': types[path.extname(f.replace(/\.br$/, ''))] || 'application/octet-stream', ...(enc ? { 'content-encoding': enc } : {}), 'cache-control': 'max-age=3600' }); fs.createReadStream(f).pipe(r); });
function fps(f) { try { let b = fs.readFileSync(f); const sig = b.toString('latin1', 0, 3); if (sig === 'CWS') b = Buffer.concat([b.subarray(0, 8), zlib.inflateSync(b.subarray(8))]); else if (sig !== 'FWS') return 12; const nb = b[8] >> 3, rl = Math.ceil((5 + 4 * nb) / 8); return Math.max(1, b[8 + rl + 1] + b[8 + rl] / 256) || 12; } catch (e) { return 12; } }
const norm = (s) => s.replace(/\r/g, '').split('\n').map((l) => l.replace(/\s+$/, '')).join('\n').replace(/\n+$/, '');
async function runOne(br, base, name) {
  const d = path.join(RC, kind, name), exp = fs.readFileSync(path.join(d, 'output.txt'), 'utf8'), toml = fs.existsSync(path.join(d, 'test.toml')) ? fs.readFileSync(path.join(d, 'test.toml'), 'utf8') : '';
  const ticks = +((toml.match(/num_ticks\s*=\s*(\d+)/) || [])[1] || 1), fr = fps(path.join(d, 'test.swf'));
  const t0 = Date.now(), res = { name, kind, verdict: 'TIMEOUT', ticks, fps: fr, ms: 0, trap: '', miss: [], unimpl: [], errors: [] };
  let trace = '', lastTr = Date.now(), started = 0, logs = [];
  const ctx = await br.newContext(); const pg = await ctx.newPage();
  const tmo = (p, ms) => Promise.race([p, new Promise((_, rj) => setTimeout(() => rj(new Error('blocked')), ms))]);
  pg.on('console', (m) => { const t = m.text(); if (t.startsWith('[trace] ')) { try { trace += JSON.parse(t.slice(8)); } catch (e) {} lastTr = Date.now(); } else { logs.push(t); if (/started/.test(t) && !started) started = Date.now(); } });
  pg.on('pageerror', (e) => res.errors.push(e.message.slice(0, 160))); pg.on('crash', () => res.errors.push('renderer crash'));
  try {
    await pg.goto(`${base}/pp.html?swf=/rc/${kind}/${name}/test.swf${process.env.QS || ''}`);
    const wantEnd = () => norm(trace) === norm(exp);
    let hang = false;
    while (true) {
      await pg.waitForTimeout(400); const now = Date.now();
      if (logs.some((l) => /TRAP|ERR /.test(l)) && !/^ERR/.test(logs[0] || '')) { await pg.waitForTimeout(300); break; }
      if (res.errors.length) break;
      if (started && wantEnd() && now - lastTr > 1200 && now - started > 1000 + 1000 * (ticks > 1 ? Math.min(ticks / fr, 30) : 0)) break;   // matched and quiet
      if (started && now - started > 6000 + 1000 * ticks / fr * 1.5 && now - lastTr > 5000 + 1000 * ticks / fr) break;                       // ticks done, no more output
      if (now - t0 > MAXMS || (!started && now - t0 > 120000)) break;
      try { await tmo(pg.evaluate(() => 1), started ? 8000 : 120000); } catch (e) { hang = true; break; }
    }
    if (process.env.DUMP) console.log(logs.filter((l) => new RegExp(process.env.DUMP).test(l)).join('\n').slice(-(+process.env.DUMPN || 3000)));
    if (process.env.PPBSUM) { const c = {}; for (const l of logs) { const m = l.match(/import call: (?:PPB )?(\S+)/); if (m) c[m[1]] = (c[m[1]] || 0) + 1; } console.log(JSON.stringify(c)); }
    res.ms = Date.now() - t0; res.startMs = started ? started - t0 : -1;
    const lg = logs.join('\n') + '\n' + (await tmo(pg.locator('#log').textContent(), 3000).catch(() => ''));
    for (const l of lg.split('\n')) { if (/TRAP/.test(l) && !res.trap) res.trap = l.trim().slice(0, 140); const m = l.match(/call_ind_miss @0x([0-9a-f]+)/); if (m && !res.miss.includes(m[1])) res.miss.push(m[1]); if (/unhandled|unimpl|not implemented/i.test(l) && /PPB|ppb/.test(l)) res.unimpl.push(l.trim().slice(0, 120)); }
    res.unimpl = [...new Set(res.unimpl)].slice(0, 6);
    const exact = trace === exp, nm = norm(trace) === norm(exp);
    const loose = (x) => norm(x).replace(/(Error #\d+):[^\n]*/g, '$1'); res.loose = loose(trace) === loose(exp);   // release player drops Error #NNNN message text
    res.exact = exact; res.norm = nm; res.traceLen = trace.length; res.expLen = exp.length;
    res.verdict = nm ? 'PASS' : res.loose ? 'PASS_LOOSE' : hang ? 'TIMEOUT' : (res.trap || res.errors.length) ? 'CRASH' : !started ? 'TIMEOUT' : 'MISMATCH';
    if (!nm && !res.loose) { const a = norm(trace).split('\n'), b = norm(exp).split('\n'); let i = 0; while (i < a.length && i < b.length && a[i] === b[i]) i++; res.diffLine = i + 1; res.got = (a[i] === undefined ? '<end>' : a[i]).slice(0, 160); res.want = (b[i] === undefined ? '<end>' : b[i]).slice(0, 160); res.tail = logs.filter((l) => !/mmap addr|PPB_GetInterface|GetSetting/.test(l)).slice(-4).map((l) => l.slice(0, 160)); }
  } catch (e) { res.errors.push('runner: ' + e.message.slice(0, 120)); res.verdict = 'CRASH'; }
  await tmo(ctx.close(), 5000).catch(() => {}); return res;
}
(async () => {
  fs.mkdirSync(OUTD, { recursive: true }); const of = path.join(OUTD, kind + '.jsonl'); const done = new Set(fs.existsSync(of) && process.env.SKIPDONE !== '0' ? fs.readFileSync(of, 'utf8').split('\n').filter(Boolean).map((l) => JSON.parse(l).name) : []);
  let names = fs.readdirSync(path.join(RC, kind)).filter((n) => fs.existsSync(path.join(RC, kind, n, 'test.swf')) && fs.existsSync(path.join(RC, kind, n, 'output.txt')) && n.includes(filt)).sort();
  if (process.env.STRIDE) names = names.filter((n, i) => i % +process.env.STRIDE === 0); names = names.slice(+process.env.OFFSET || 0); if (process.env.LIMIT) names = names.slice(0, +process.env.LIMIT); names = names.filter((n) => !done.has(n));
  console.log(`${kind}: ${names.length} tests to run (${done.size} done)`);
  await new Promise((r) => srv.listen(0, r)); const base = `http://localhost:${srv.address().port}`;
  const br = await chromium.launch({ args: ['--js-flags=--wasm-stack-switching-stack-size=131072 --liftoff-only --stack-size=60000', '--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--autoplay-policy=no-user-gesture-required'] });
  const q = names.slice(); let n = 0; await Promise.all(Array.from({ length: PAR }, async () => { while (q.length) { const nm = q.shift(); const r = await runOne(br, base, nm); fs.appendFileSync(of, JSON.stringify(r) + '\n'); n++; console.log(`${n}/${names.length} ${r.verdict.padEnd(8)} ${nm} ${r.ms}ms ${r.verdict.startsWith('PASS') ? '' : (r.trap || r.errors[0] || `L${r.diffLine} got=${JSON.stringify(r.got)} want=${JSON.stringify(r.want)}`)}`); } }));
  await br.close().catch(() => {}); srv.close();
  const all = fs.readFileSync(of, 'utf8').split('\n').filter(Boolean).map((l) => JSON.parse(l)), c = {}; for (const r of all) c[r.verdict] = (c[r.verdict] || 0) + 1; console.log('SUMMARY', kind, all.length, JSON.stringify(c));
})();
