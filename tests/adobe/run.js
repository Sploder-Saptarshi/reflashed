// node tools/tests/adobe/run.js [name ...]: our trace output of each movie here against Adobe's (<name>.txt). Env: WASM, CHROME, V=1.
const http = require('http'),
  fs = require('fs'),
  path = require('path'),
  { chromium } = require('playwright');
const R = path.join(__dirname, '../../..'),
  D = path.join(R, 'reflashed/web'),
  types = { '.html': 'text/html', '.js': 'text/javascript', '.json': 'application/json', '.css': 'text/css' };
const WASM = process.env.WASM || '/home/user/dl/air/w/pl/air_player.wasm',
  TZ = { dates: 'Europe/Berlin' },
  TICKS = { endless: 1100 };
const map = (u) =>
  u === '/air_player.wasm'
    ? WASM
    : u.startsWith('/t/')
      ? path.join(__dirname, u.slice(3))
      : u === '/gl_extra.json'
        ? path.join(R, 'reflashed/plat/gl_extra.json')
        : /^\/(gles2\.js|gles2_sigs\.json|swfsize\.js|ctxmenu)/.test(u)
          ? path.join(R, 'web', u.slice(1))
          : path.join(D, u);
const names = process.argv.slice(2).length
  ? process.argv.slice(2)
  : ['.', 'as2stress'].flatMap((d) =>
      fs
        .readdirSync(path.join(__dirname, d))
        .filter((f) => f.endsWith('.txt'))
        .map((f) => path.posix.join(d, f.slice(0, -4))),
    );
// Adobe's is the debug player, which adds the text of an uncaught error and its stack
const plain = (t) =>
  t
    .replace(/^\tat .*\n?/gm, '')
    .replace(/^((?:\w*Error: )?Error #\d+): .*/gm, '$1')
    .trim();
const srv = http.createServer((q, r) =>
  fs.readFile(map(decodeURIComponent(q.url.split('?')[0])), (e, d) => {
    r.writeHead(e ? 404 : 200, { 'Content-Type': types[path.extname(q.url)] || 'application/octet-stream' });
    r.end(d);
  }),
);
srv.listen(0, async () => {
  const b = await chromium.launch({
    executablePath: process.env.CHROME,
    args: [
      '--use-gl=angle',
      '--use-angle=swiftshader',
      '--enable-unsafe-swiftshader',
      '--ignore-gpu-blocklist',
      '--mute-audio',
    ],
  });
  let bad = 0;
  for (const n of names) {
    const c = await b.newContext({ timezoneId: TZ[n] || 'UTC' }),
      p = await c.newPage(),
      want = fs.readFileSync(path.join(__dirname, n + '.txt'), 'utf8'),
      text = plain(want);
    await p.goto(`http://localhost:${srv.address().port}/ruffle.html`);
    const r = await p.evaluate((j) => run(j), {
        url: `t/${n}.swf`,
        ticks: TICKS[n] || 72,
        long: n in TICKS,
        fps: 24,
        expect: '\0',
      }),
      got = plain(r.out),
      ok = got === text;
    if (!ok) bad++;
    console.log((ok ? 'ok   ' : 'FAIL ') + n);
    if (!ok && process.env.V) {
      const w = text.split('\n'),
        g = got.split('\n');
      for (let i = 0; i < Math.max(w.length, g.length); i++)
        if (w[i] !== g[i])
          console.log(`  ${i + 1}: adobe ${w[i]}\n  ${' '.repeat(String(i + 1).length)}   ours ${g[i]}`);
    }
    await c.close();
  }
  await b.close();
  srv.close();
  console.log(`${names.length - bad}/${names.length}`);
  process.exit(bad ? 1 : 0);
});
