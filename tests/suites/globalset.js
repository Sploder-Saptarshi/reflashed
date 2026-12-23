// Global Settings on a site that brings the player itself (no extension): NODE_PATH=$(npm root -g) node tools/tests/globalset.js [shots dir]
'use strict';
const http = require('http'),
  fs = require('fs'),
  path = require('path'),
  { chromium } = require('playwright'),
  R = path.join(__dirname, '../..'),
  W = process.env.AIRW || '/home/user/dl/air/w',
  SHOTS = process.argv[2];
const file = (u) =>
  u === '/reflashed.js'
    ? 'web/reflashed.js'
    : u.startsWith('/js/air/')
      ? 'reflashed/web/' + u.slice(8)
      : u.startsWith('/js/')
        ? 'web/' + u.slice(4)
        : u === '/assets/air_player.wasm'
          ? W + '/pl/air_player.wasm'
          : u === '/assets/settings.swf'
            ? W + '/fp35/settings.swf'
            : u === '/assets/gl_extra.json'
              ? 'reflashed/plat/gl_extra.json'
              : u.startsWith('/assets/fonts/')
                ? 'reflashed/web/' + u.slice(8)
                : u.startsWith('/assets/')
                  ? 'web/' + u.slice(8)
                  : /\.swf$/.test(u)
                    ? 'tools/tests' + u
                    : null;
const TYPE = {
  '.js': 'text/javascript',
  '.css': 'text/css',
  '.wasm': 'application/wasm',
  '.json': 'application/json',
};
const srv = http.createServer((q, r) => {
  const u = q.url.split('?')[0];
  if (u === '/') {
    r.writeHead(200, { 'content-type': 'text/html' });
    return r.end(
      '<!doctype html><body style="background:#567"><script>window.Reflashed={config:{autoplay:"on",volume:0.9,quality:"low"}}</script><script src="/reflashed.js"></script><embed id="m" src="/pageapi.swf" width="560" height="380">',
    );
  }
  const f = file(u),
    p = f && path.resolve(R, f);
  if (!p || !fs.existsSync(p)) {
    r.writeHead(404);
    return r.end();
  }
  r.writeHead(200, { 'content-type': TYPE[path.extname(p)] || 'application/octet-stream' });
  fs.createReadStream(p).pipe(r);
});
(async () => {
  await new Promise((ok) => srv.listen(0, ok));
  const b = await chromium.launch({
    ...(process.env.CHROME ? { executablePath: process.env.CHROME } : {}),
    args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'],
  });
  const c = await b.newContext({ viewport: { width: 640, height: 460 }, deviceScaleFactor: 2 }),
    p = await c.newPage();
  let bad = 0;
  const ok = (n, v, x) => {
    if (!v) bad++;
    console.log((v ? 'ok   ' : 'FAIL ') + n + (v ? '' : ' ' + JSON.stringify(x)));
  };
  p.on('pageerror', (e) => ok('no error', false, e.message));
  let tabs = 0;
  c.on('page', () => tabs++);
  const load = async () => {
    await p.goto(`http://localhost:${srv.address().port}/`);
    await p.waitForFunction(() => document.getElementById('m').state === 'running', null, { timeout: 60000 });
    await p.waitForTimeout(400);
  };
  const menu = async (t) => {
    await p.mouse.click(200, 150, { button: 'right' });
    await p
      .locator('.win7 [role=menuitem] >> text="' + t + '"')
      .first()
      .click();
    await p.waitForTimeout(900);
  };
  const opt = (k) => p.evaluate((k) => document.getElementById('m').option(k), k),
    title = () =>
      p.evaluate(() => {
        const t = (
          document.getElementById('flash-settings-host') || { shadowRoot: document }
        ).shadowRoot.querySelector('.title-bar-text');
        return t && t.textContent;
      }),
    shot = (n) => SHOTS && p.screenshot({ path: `${SHOTS}/${n}.png` });
  await load();
  ok('the page decides at first', (await opt('volume')) === 0.9 && (await opt('quality')) === 'low');
  await p.evaluate(() => {
    const P = 'reflashed:so:/Documents/#SharedObjects/ABCDEFGH/';
    localStorage.setItem(P + '#localhost/game.swf/save.sol', 'A'.repeat(40000));
    localStorage.setItem(P + 'cdn.example.com/a.sol', 'A'.repeat(4000));
    localStorage.setItem('mine', 'x');
  });
  await p.evaluate(() => {
    const t = [0, 0],
      m = document.getElementById('m');
    window.T = t;
    const f = () => {
      if (!t[0] && document.getElementById('flash-ctxmenu-picked-host')) t[0] = performance.now();
      if (document.getElementById('flash-settings-host')) t[1] = performance.now();
      else requestAnimationFrame(f);
    };
    f();
  });
  await menu('About Reflashed...');
  const gap = await p.evaluate(() => T[1] - T[0]);
  ok('the chosen item fades before the window comes', gap > 290 && gap < 420, gap);
  await p.keyboard.press('Escape');
  await p.waitForTimeout(350);
  await menu('Global Settings...');
  ok('the window opens, no new tab', (await title()) === 'Reflashed Global Settings' && !tabs, [
    await title(),
    tabs,
  ]);
  await shot('playing');
  await p.selectOption('[data-opt=volume]', { label: '25%' });
  await p.selectOption('[data-opt=quality]', { label: 'high' });
  await p.selectOption('[data-opt=hwVideo]', { label: 'off' });
  await p.click('text=Privacy');
  await p.selectOption('[data-opt=storage]', { label: 'never' });
  await p.selectOption('[data-opt=camera]', { label: 'never' });
  await shot('privacy');
  await p.click('text=Stored Data');
  const rows = () =>
    p.evaluate(() =>
      [
        ...(
          document.getElementById('flash-settings-host') || { shadowRoot: document }
        ).shadowRoot.querySelectorAll('.fs-site'),
      ].map((r) => r.children[0].textContent + ' ' + r.children[1].textContent),
    );
  ok(
    'sites and sizes',
    JSON.stringify(await rows()) === '["cdn.example.com 2.9 KB","localhost 29 KB"]',
    await rows(),
  );
  await shot('data');
  await p.locator('.fs-site select').first().selectOption('deny');
  ok(
    'camera of one site',
    (await p.evaluate(() => FlashSettings.privacy('https://cdn.example.com/x.swf'))) === 'deny' &&
      (await p.evaluate(() => FlashSettings.privacy())) === 'ask',
  );
  const del = p.locator('.fs-site button').last();
  await del.click();
  ok('one click deletes nothing', (await rows()).length === 2);
  await del.click();
  ok('the second does', (await rows()).length === 1, await rows());
  ok(
    "only that site's",
    await p.evaluate(
      () =>
        Object.keys(localStorage).filter((k) => /\.sol$/.test(k)).length === 1 && localStorage.mine === 'x',
    ),
  );
  await p.click('.fs-delall');
  await p.click('.fs-delall');
  ok(
    'Delete all',
    (await rows()).length === 0 && (await p.evaluate(() => localStorage.mine === 'x')),
    await rows(),
  );
  await p.click('.fs-ok');
  ok('Close', (await title()) === null);
  await load();
  ok(
    "kept, and before the page's own",
    (await opt('volume')) === 0.25 &&
      (await opt('quality')) === 'high' &&
      (await opt('hwVideo')) === false &&
      (await opt('storage')) === 'deny' &&
      (await opt('camera')) === 'deny',
    [await opt('volume'), await opt('quality')],
  );
  await menu('Global Settings...');
  ok(
    'shown as chosen',
    (await p.evaluate(
      () =>
        (document.getElementById('flash-settings-host') || { shadowRoot: document }).shadowRoot.querySelector(
          '[data-opt=volume]',
        ).selectedOptions[0].textContent,
    )) === '25%',
  );
  await p.selectOption('[data-opt=volume]', { label: 'as the site asks' });
  await p.keyboard.press('Escape');
  await load();
  ok("back to the page's", (await opt('volume')) === 0.9);
  await menu('Settings...');
  await p.waitForTimeout(1500);
  const r = await p.evaluate(() => {
    const c = document
        .querySelector('#m')
        .shadowRoot.getElementById('flash-settings-host')
        .shadowRoot.querySelector('canvas'),
      b = c.getBoundingClientRect();
    return [b.left, b.top];
  });
  await shot('panel');
  await p.mouse.click(r[0] + 195, r[1] + 25, { delay: 80 });
  await p.waitForTimeout(900);
  ok(
    "the panel's help button leads here, not to Adobe",
    (await title()) === 'Reflashed Global Settings' && !tabs,
    [await title(), tabs],
  );
  await p.keyboard.press('Escape');
  await p.evaluate(() => {
    window.n = 0;
    document.getElementById('m').instance.player.startOpts.globalSettings = () => {
      n++;
    };
  });
  await menu('Global Settings...');
  ok('a page can put its own in place', (await p.evaluate(() => n)) === 1 && (await title()) === null);
  await p.setViewportSize({ width: 300, height: 260 });
  await p.evaluate(() => {
    delete document.getElementById('m').instance.player.startOpts.globalSettings;
    FlashSettings.show(document.getElementById('m').instance.player, 4);
  });
  await p.waitForTimeout(400);
  await shot('small');
  await b.close();
  srv.close();
  console.log(bad ? bad + ' failed' : 'all passed');
  process.exit(bad ? 1 : 0);
})();
