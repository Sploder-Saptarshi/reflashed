// A drag that leaves the player, step by step: NODE_PATH=$(npm root -g) CHROME=<chromium> node tools/tests/dragtest.js [drag|drag2]
// The movies are drag.swf (AS3, tools/tests/hx/drag.hx) and drag2.swf (AS2, its script is in it); <movie>.txt is what Adobe's Flash Player 32 for Windows traced for the same steps (docs/NOTES.md, Session 96).
'use strict';
const http = require('http'),
  fs = require('fs'),
  path = require('path'),
  { chromium } = require('playwright'),
  { map, types } = require('../../reflashed/web/sitesrv.js');
const SWF = process.argv[2] || 'drag';
const PAGE =
  '<!doctype html><body style="margin:0"><script src="/reflashed.js"></script><script>const e = Reflashed.createPlayer({ autoplay: "on", trace: true }); e.style.cssText = "position:absolute;left:0;top:0;width:320px;height:240px"; e.addEventListener("reflashed-trace", (t) => { for (const l of t.detail.split(/\\r|\\n/)) console.log("T " + l.trim()); }); document.body.append(e); e.load("/tests/' +
  SWF +
  '.swf");</script>';
const STEPS = [
  [50, 50],
  [120, 120],
  'down',
  [160, 130],
  [250, 130],
  [300, 130],
  [400, 140],
  [500, 300],
  [200, 130],
  [400, 130],
  'up outside',
  [450, 130],
  [200, 150],
  [100, 100],
  'down',
  [150, 150],
  'up inside',
  [180, 180],
  [500, 200],
];
const srv = http.createServer((q, r) => {
  const u = q.url.split('?')[0];
  if (u === '/') {
    r.writeHead(200, { 'content-type': 'text/html' });
    return r.end(PAGE);
  }
  fs.readFile(map(u) || '/none', (e, d) => {
    r.writeHead(e ? 404 : 200, { 'content-type': types[path.extname(u)] || 'application/octet-stream' });
    r.end(e ? '' : d);
  });
});
(async () => {
  await new Promise((f) => srv.listen(0, f));
  const b = await chromium.launch({
      ...(process.env.CHROME ? { executablePath: process.env.CHROME } : {}),
      args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'],
    }),
    p = await b.newPage(),
    got = [];
  let ready;
  const up = new Promise((f) => {
    ready = f;
  });
  p.on('console', (m) => {
    const t = m.text();
    if (t === 'T ready') ready();
    else if (t.startsWith('T ') && t !== 'T ') got.push(t.slice(2));
    else if (process.env.LOG) console.log(t);
  });
  p.on('pageerror', (e) => console.log('page: ' + e.message));
  await p.goto(`http://localhost:${srv.address().port}/`);
  await Promise.race([up, p.waitForTimeout(30000)]);
  await p.waitForTimeout(500);
  got.length = 0;
  for (const s of STEPS) {
    if (s === 'down') await p.mouse.down();
    else if (typeof s === 'string') await p.mouse.up();
    else await p.mouse.move(s[0], s[1]);
    await p.waitForTimeout(250);
    got.push('# ' + (typeof s === 'string' ? s : s.join(' ')));
  }
  if (!got.some((x) => x[0] !== '#'))
    console.log(
      'no trace; player: ' +
        (await p.evaluate(() => e.state + ' ' + (e.instance ? e.instance.player.frames : ''))),
    );
  await b.close();
  srv.close();
  if (process.env.OUT) fs.writeFileSync(process.env.OUT, got.join('\n') + '\n');
  const cut = (l) => {
    const o = [[]];
    for (const x of l)
      if (x[0] === '#') o.push([]);
      else if (x) o[o.length - 1].push(x);
    return o;
  };
  const want = cut(fs.readFileSync(path.join(__dirname, SWF + '.txt'), 'utf8').split('\n')),
    have = cut(got);
  let bad = 0;
  STEPS.forEach((s, i) => {
    const w = want[i].join('; '),
      h = have[i].join('; ');
    if (w !== h) bad++;
    console.log((w === h ? 'ok   ' : 'FAIL ') + s + ': ' + h + (w === h ? '' : '\n     Flash: ' + w));
  });
  process.exitCode = bad ? 1 : 0;
})();
