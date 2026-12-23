// File dialogs with the browser's own file picker (docs/NOTES.md, Session 82): node reflashed/web/filetest.js
// Uses tools/tests/files.swf. Env: WASM=<player>, LOG=1. The browser's save dialog can't be driven, so saving takes the download way.
const http = require('http'),
  fs = require('fs'),
  path = require('path'),
  os = require('os');
const { chromium } = require('playwright');
const { map, types } = require('./sitesrv.js');
let up = null;
const srv = http.createServer((q, r) => {
  const u = new URL(q.url, 'http://x');
  if (u.pathname === '/page') {
    r.writeHead(200, { 'Content-Type': 'text/html' });
    return r.end(
      '<!DOCTYPE html><script>delete window.showSaveFilePicker;window.Reflashed={config:{autoplay:"on",trace:true,verbose:!!+(new URLSearchParams(location.search).get("v")||0)}};document.addEventListener("reflashed-trace",(e)=>console.log("TRACE "+e.detail),true)</script><script src="/reflashed.js"></script><embed type="application/x-shockwave-flash" id=p width=300 height=100 src="/tests/files.swf">',
    );
  }
  if (u.pathname === '/down') {
    r.writeHead(200, { 'Content-Type': 'text/plain' });
    return r.end('from the server');
  }
  if (u.pathname === '/up') {
    const b = [];
    q.on('data', (d) => b.push(d));
    q.on('end', () => {
      up = [q.headers['content-type'], Buffer.concat(b).toString('latin1')];
      r.writeHead(200);
      r.end('thanks');
    });
    return;
  }
  const f = map(u.pathname);
  fs.readFile(f || '/nonexistent', (e, d) => {
    r.writeHead(e ? 404 : 200, {
      'Content-Type': types[path.extname(f || '')] || 'application/octet-stream',
    });
    r.end(e ? '' : d);
  });
});
let bad = 0,
  n = 0;
const ok = (what, good, got) => {
  n++;
  if (!good) bad++;
  console.log(good ? 'ok  ' : 'FAIL', what, good ? '' : '\n     got  ' + got);
};
(async () => {
  await new Promise((r) => srv.listen(0, r));
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'files')),
    file = (name, data) => {
      const p = path.join(dir, name);
      fs.writeFileSync(p, data);
      return p;
    };
  const big = Buffer.alloc(200000, 1);
  big.write('hello');
  big[199999] = 9;
  const a = file('note.txt', big),
    b = file('b.png', 'xyz');
  fs.utimesSync(a, 1.6e9, 1.6e9);
  const br = await chromium.launch({ args: ['--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] }),
    pg = await br.newPage();
  let out = [];
  pg.on('console', (m) => {
    const t = m.text();
    if (process.env.LOG) console.log(t);
    if (t.startsWith('TRACE ')) out.push(t.slice(6).trim());
  });
  pg.on('pageerror', (e) => {
    console.log('pageerror', e.message);
    bad++;
  });
  await pg.goto(`http://localhost:${srv.address().port}/page?v=${process.env.V || 0}`);
  for (let i = 0; i < 100 && !out.includes('end'); i++) await pg.waitForTimeout(200);
  ok('no dialog without a click (#2176)', out.join('|') === 'without a click: 2176|end', out.join('|'));
  const at = await pg.locator('#p, reflashed-player').first().boundingBox();
  const step = async (what, col, answer, last, want) => {
    out = [];
    const c = pg.waitForEvent(answer ? 'filechooser' : 'download', { timeout: 8000 }).catch((e) => null);
    await pg.mouse.click(at.x + 50 * col + 25, at.y + 50);
    const d = await c;
    if (answer && d) await answer(d);
    for (let i = 0; i < 40 && !out.some((l) => l.startsWith(last)); i++) await pg.waitForTimeout(100);
    ok(what, out.join('|') === want, out.join('|'));
    return d;
  };
  await step(
    'open and load',
    0,
    async (c) => {
      ok(
        'its filters',
        (await c.element().getAttribute('accept')) === '.txt,.md,.png',
        await c.element().getAttribute('accept'),
      );
      await c.setFiles(a);
    },
    'data',
    'true|twice: 2041|select|note.txt 200000 .txt 1600000000000|open|open|complete|data 200000: hello 9',
  );
  const s = await step('save', 1, null, 'complete', 'select|game.sav|open|complete|game.sav');
  if (s) {
    const d = fs.readFileSync(await s.path());
    ok(
      'the saved file',
      s.suggestedFilename() === 'game.sav' &&
        d.length === 300000 &&
        d[299999] === 7 &&
        d.toString('latin1', 0, 5) === 'saved',
      d.length,
    );
  }
  await step('cancel', 2, (c) => c.element().dispatchEvent('cancel'), 'cancel', 'cancel');
  await step('several files', 3, (c) => c.setFiles([a, b]), 'note', 'select|note.txt 200000, b.png 3');
  const g = await step('download', 4, null, 'complete', 'select|open|complete');
  if (g) {
    const d = fs.readFileSync(await g.path(), 'latin1');
    ok(
      'the downloaded file',
      g.suggestedFilename() === 'got.txt' && d === 'from the server',
      g.suggestedFilename() + ' ' + d,
    );
  }
  out = [];
  await pg.mouse.click(at.x + 275, at.y + 50);
  for (let i = 0; i < 40 && !out.some((l) => l.startsWith('uploadC')); i++) await pg.waitForTimeout(100);
  ok('upload', out.join('|') === 'open|complete|uploadCompleteData thanks', out.join('|'));
  ok(
    'what the server got',
    up &&
      /^multipart\/form-data; boundary=/.test(up[0]) &&
      /name="Filename"\r\n\r\nnote\.txt/.test(up[1]) &&
      /name="Filedata"; filename="note\.txt"/.test(up[1]) &&
      up[1].includes(big.toString('latin1')),
    up && up[0] + ' ' + up[1].slice(0, 300),
  );
  console.log(`${n - bad}/${n}`);
  await br.close();
  srv.close();
  fs.rmSync(dir, { recursive: true });
  process.exit(bad ? 1 : 0);
})();
