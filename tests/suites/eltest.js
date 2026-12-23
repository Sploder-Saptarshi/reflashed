// <reflashed-player> element API test (Session 50): node web/eltest.js  (env AIRW=<AIR work dir>, WASM=<player>, BROWSER=firefox, PAGE=eltest|lcpage)
// Serves web/ as the site layout (/reflashed.js, /js/*, /assets/*) and the test pages from tools/tests/pages/.
const http = require('http'),
  fs = require('fs'),
  path = require('path');
const { chromium, firefox } = require('playwright');
const R = path.join(__dirname, '..'),
  W = process.env.AIRW || '/home/user/dl/air/w';
// the site layout from the source tree: /reflashed.js, /js/* (web/, js/air/* = reflashed/web/), /assets/* (the AIR player and its tables, fonts)
const map = (u) => {
  if (u === '/reflashed.js') return path.join(__dirname, 'reflashed.js');
  if (u.startsWith('/js/air/')) return path.join(R, 'reflashed/web', u.slice(8));
  if (u.startsWith('/js/')) return path.join(__dirname, u.slice(4));
  if (u.startsWith('/assets/')) {
    const n = u.slice(8);
    if (n === 'air_player.wasm') return process.env.WASM || path.join(W, 'pl/air_player.wasm');
    if (n === 'air_player_nt.wasm') return process.env.WASM_NT || path.join(W, 'v_nt/pl/air_player.wasm');
    if (n === 'gles2_sigs.json') return path.join(__dirname, n);
    if (n === 'gl_extra.json') return path.join(R, 'reflashed/plat', n);
    if (n.startsWith('fonts/')) return path.join(R, 'reflashed/web', n);
    return null;
  }
  if (u.startsWith('/tests/')) return path.join(R, 'tools/tests', u.slice(7));
  if (u.startsWith('/pages/')) return path.join(R, 'tools/tests/pages', u.slice(7));
  return null;
};
const types = {
  '.css': 'text/css',
  '.html': 'text/html',
  '.js': 'text/javascript',
  '.wasm': 'application/wasm',
  '.json': 'application/json',
};
const srv = http.createServer((q, r) => {
  if (/\/report\?/.test(q.url)) {
    console.log('REPORT', decodeURIComponent(q.url.split('m=')[1] || '').slice(0, 200));
    r.writeHead(200, { 'content-length': 0 });
    return r.end();
  }
  const f = map(q.url.split('?')[0]);
  if (!f || !fs.existsSync(f)) {
    console.log('404', q.url);
    r.writeHead(404);
    return r.end();
  }
  r.writeHead(200, {
    'content-length': fs.statSync(f).size,
    'content-type': types[path.extname(f)] || 'application/octet-stream',
  });
  fs.createReadStream(f).pipe(r);
});
(async () => {
  await new Promise((r) => srv.listen(0, r));
  const base = `http://localhost:${srv.address().port}`,
    page = process.env.PAGE || 'eltest';
  const br = await (process.env.BROWSER === 'firefox'
    ? firefox.launch({
        firefoxUserPrefs: {
          'javascript.options.wasm_js_promise_integration': true,
          'webgl.force-enabled': true,
          'webgl.enable-webgl2': true,
        },
      })
    : chromium.launch({
        ...(process.env.CHROME ? { executablePath: process.env.CHROME } : {}),
        args: [
          '--js-flags=--stack-size=60000',
          '--use-gl=angle',
          '--use-angle=swiftshader',
          '--enable-unsafe-swiftshader',
          '--ignore-gpu-blocklist',
          '--autoplay-policy=no-user-gesture-required',
        ],
      }));
  const ctx = await br.newContext();
  // NOTAIL=1: act like a browser without wasm tail calls (Firefox 115): the polyfill's probe fails, so it loads air_player_nt.wasm
  if (process.env.NOTAIL)
    await ctx.addInitScript(() => {
      const v = WebAssembly.validate;
      WebAssembly.validate = (b) => (b && b.length === 26 && b[23] === 18 ? false : v(b));
    });
  const pg = await ctx.newPage();
  const T00 = Date.now();
  pg.on('console', (m) => console.log('[page ' + (Date.now() - T00) + ']', m.text().slice(0, 400)));
  pg.on('pageerror', (e) => console.log('[pageerror]', e.message));
  await pg.goto(`${base}/pages/${page}.html${process.env.QS || ''}`);
  // PAGES='lcrole.html?role=recv,lcrole.html?role=send': extra tabs of the same browser context (BroadcastChannel is shared), opened 1 s apart; results printed per tab
  const extra = [];
  for (const u of (process.env.PAGES || '').split(',').filter(Boolean)) {
    await pg.waitForTimeout(1000);
    const p2 = await ctx.newPage();
    p2.on('console', (m) => {
      if (/EIREPORT|CHK|RenameFile.*settings.sxx/.test(m.text()))
        console.log('[tab ' + u + ' ' + (Date.now() - T00) + ']', m.text().slice(0, 300));
    });
    await p2.goto(`${base}/pages/${u}`);
    extra.push([u, p2]);
  }
  // STEPS='w:ms;z:640,400;r:200,150;m:Settings...;s:file.png;t:text' (page swfpage): wait ms, resize the element, right-click at page x,y, click menu item(s) ('>' = submenu path), screenshot, print page text/dataset (Session 52)
  if (process.env.STEPS) {
    for (let i = 0; i < 200 && !(await pg.evaluate(() => window.READY)); i++) await pg.waitForTimeout(300);
    for (const st of process.env.STEPS.split(';')) {
      const k = st[0],
        v = st.slice(2);
      if (k === 'w') await pg.waitForTimeout(+v);
      else if (k === 'z') {
        const [a, b] = v.split(',').map(Number);
        await pg.evaluate(
          ([a, b]) => {
            const e = document.getElementById('p');
            e.style.width = a + 'px';
            e.style.height = b + 'px';
          },
          [a, b],
        );
      } else if (k === 'r') {
        const [x, y] = v.split(',').map(Number);
        await pg.mouse.click(x, y, { button: 'right' });
        await pg.waitForTimeout(1200);
        console.log(
          'menu:',
          JSON.stringify(
            await pg.evaluate(() =>
              [
                ...(
                  (document.getElementById('flash-ctxmenu-host') || {}).shadowRoot || document
                ).querySelectorAll('[role=menuitem]'),
              ].map((e) => e.textContent.trim()),
            ),
          ),
        );
      } else if (k === 'c') {
        const [x, y] = v.split(',').map(Number);
        await pg.mouse.click(x, y);
      } else if (k === 'm') {
        for (const t of v.split('>')) {
          await pg
            .locator('.win7 [role=menuitem] >> text="' + t + '"')
            .first()
            .click();
          await pg.waitForTimeout(600);
        }
      } else if (k === 's') await pg.screenshot({ path: v });
      else if (k === 't')
        console.log(
          'state:',
          JSON.stringify(
            await pg.evaluate(() => {
              const e = document.getElementById('p');
              const c = e.shadowRoot ? e.shadowRoot.querySelector('canvas') : e.querySelector('canvas');
              return { menu: c && c.dataset.menu, cw: c && c.width, ch: c && c.height, px: null };
            }),
          ),
        );
      else if (k === 'p')
        console.log(
          'px:',
          JSON.stringify(
            await pg.evaluate((a) => document.getElementById('p').probe(...a.split(',').map(Number)), v),
          ),
        );
    }
    await br.close();
    srv.close();
    return;
  }
  const t0 = Date.now();
  while (Date.now() - t0 < (+process.env.WAIT || 100000)) {
    if (await pg.evaluate(() => window.TESTDONE)) break;
    await pg.waitForTimeout(300);
  }
  for (const [u, p2] of extra) {
    const t1 = Date.now();
    while (Date.now() - t1 < 30000 && !(await p2.evaluate(() => window.TESTDONE)))
      await p2.waitForTimeout(300);
    console.log('TABRESULT', u, JSON.stringify(await p2.evaluate(() => window.RESULTS)));
  }
  console.log('RESULT', JSON.stringify(await pg.evaluate(() => window.RESULTS)));
  await pg.screenshot({
    path: process.env.SHOT || '/tmp/claude-0/s/038445781107/scratchpad/s50/' + page + '.png',
  });
  await br.close();
  srv.close();
})();
