// AIR player corpus runner: every SWF in tools/tests/corpus (or the names given), each in its own page, same verdicts
// as the old Flash 32 corpus runner: pass = stage pixel (160,120) is (0,204,0); FAIL(code) = (204,code,err); TRAP = the page stopped
// with an error; HANG = no verdict before TMO. AS2 movies (as2_*) run on the AVM1 lifted from Flash Player 35 and count like the rest.
//   NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium node reflashed/web/aircorpus.js [names...]
//   env: WASM=<air_player.wasm> TMO=ms (30000) PAR=n (3) OUT=/tmp/aircorpus.json QS=&jit=0 (appended to the page URL)
const http = require('http'),
  fs = require('fs'),
  path = require('path');
const { chromium } = require('playwright');
const R = path.join(__dirname, '../..'),
  CD = path.join(R, 'tools/tests/corpus');
const WASM = process.env.WASM || '/home/user/dl/air/w/pl/air_player.wasm',
  TMO = +process.env.TMO || 30000,
  PAR = +process.env.PAR || 3;
const map = (u) => {
  if (u === '/air_player.wasm') return WASM;
  if (u.startsWith('/tests/')) return path.join(R, 'tools/tests', u.slice(7));
  if (/^\/(gles2\.js|gles2_sigs\.json|swfsize\.js|ctxmenu\.(js|css)|vendor\/7css\/[\w.]+)$/.test(u))
    return path.join(R, 'web', u.slice(1));
  if (u === '/gl_extra.json') return path.join(R, 'reflashed/plat/gl_extra.json');
  return path.join(__dirname, u === '/' ? 'air.html' : u.slice(1));
};
const types = {
  '.html': 'text/html',
  '.js': 'text/javascript',
  '.wasm': 'application/wasm',
  '.json': 'application/json',
  '.css': 'text/css',
  '.ttf': 'font/ttf',
  '.swf': 'application/x-shockwave-flash',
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
async function runOne(br, base, name) {
  const t0 = Date.now(),
    res = { name, verdict: 'HANG', ms: 0, frames: 0, presents: 0, error: null, missing: [] };
  const ctx = await br.newContext(),
    pg = await ctx.newPage(),
    logs = [];
  pg.on('console', (m) => logs.push(m.text()));
  pg.on('pageerror', (e) => {
    res.error = e.message.slice(0, 200);
  });
  try {
    await pg.goto(`${base}/air.html?swf=/tests/corpus/${name}.swf&test=1&log=0${process.env.QS || ''}`);
    while (Date.now() - t0 < TMO) {
      await pg.waitForTimeout(400);
      const st = await pg.evaluate(() => {
        const p = window.player;
        if (!p) return null;
        let px = null;
        if (p.gl && p.frames > 1) {
          const g = p.gl,
            a = new Uint8Array(4),
            rf = g.getParameter(g.READ_FRAMEBUFFER_BINDING);
          g.bindFramebuffer(g.READ_FRAMEBUFFER, null);
          g.readPixels(160, p.canvas.height - 121, 1, 1, g.RGBA, g.UNSIGNED_BYTE, a);
          g.bindFramebuffer(g.READ_FRAMEBUFFER, rf);
          px = Array.from(a);
        }
        let s = null;
        try {
          s = p.host.stats();
        } catch (e) {
          /* not attached */
        }
        return { px, frames: p.frames, error: p.error, presents: s ? s.presents : 0 };
      });
      if (!st) continue;
      res.frames = st.frames;
      res.presents = st.presents;
      if (st.error) {
        res.verdict = 'TRAP';
        res.error = st.error;
        break;
      }
      const p = st.px;
      if (!p) continue;
      if (p[0] === 0 && p[1] === 204 && p[2] === 0) {
        res.verdict = 'PASS';
        break;
      }
      if (p[0] === 204 && p[2] < 255) {
        res.verdict = 'FAIL(' + p[1] + (p[2] ? ',err' + p[2] : '') + ')';
        break;
      }
    }
  } catch (e) {
    res.verdict = 'TRAP';
    res.error = e.message.slice(0, 200);
  }
  res.ms = Date.now() - t0;
  res.missing = [
    ...new Set(
      logs.filter((l) => /^\[missing\]|^\[unrecognized\]/.test(l)).map((l) => l.replace(/\(.*$/, '')),
    ),
  ].slice(0, 6);
  if (!res.error) {
    const st = logs.find((l) => /^stopped:|^error:/.test(l));
    if (st) res.error = st.slice(0, 200);
  }
  await ctx.close();
  return res;
}
(async () => {
  await new Promise((r) => srv.listen(0, r));
  const base = `http://localhost:${srv.address().port}`;
  const names = process.argv.slice(2).length
    ? process.argv.slice(2)
    : fs
        .readdirSync(CD)
        .filter((f) => f.endsWith('.swf'))
        .map((f) => f.slice(0, -4))
        .sort();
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
  const out = [];
  let i = 0;
  await Promise.all(
    Array.from({ length: PAR }, async () => {
      while (i < names.length) {
        const n = names[i++];
        const r = await runOne(br, base, n);
        out.push(r);
        console.log(
          `${r.verdict.padEnd(12)} ${n.padEnd(22)} ${String(r.ms).padStart(6)} ms  frames ${r.frames} presents ${r.presents}${r.error ? '  ' + r.error : ''}${r.missing.length ? '  ' + r.missing.join(' ') : ''}`,
        );
      }
    }),
  );
  await br.close();
  srv.close();
  const pass = out.filter((r) => r.verdict === 'PASS').length,
    as2 = out.filter((r) => /^as2_/.test(r.name));
  console.log(
    `\n${pass}/${out.length} pass (AS2: ${as2.filter((r) => r.verdict === 'PASS').length}/${as2.length})`,
  );
  fs.writeFileSync(
    process.env.OUT || '/tmp/aircorpus.json',
    JSON.stringify(
      out.sort((a, b) => a.name.localeCompare(b.name)),
      null,
      1,
    ),
  );
})();
