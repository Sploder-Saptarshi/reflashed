// node tools/tests/menustyle.js [shots dir]: the context menu, the windows and the Settings panel must look the same, and do the same,
// whatever styles the page has: rules for every element with !important, what the page's root hands down, transforms and filters around the player.
'use strict';
const fs = require('fs'),
  path = require('path'),
  { chromium } = require('playwright'),
  rd = (f) => fs.readFileSync(path.join(__dirname, '../..', f), 'utf8'),
  OUT = process.argv[2];
const HAND = `html, body { text-align: justify !important; text-transform: uppercase !important; letter-spacing: 3px !important; word-spacing: 9px !important; text-indent: 20px !important; font: italic bold 20px/40px serif !important; color: red !important;
  cursor: wait !important; text-shadow: 1px 1px red !important; white-space: pre !important; direction: rtl !important; visibility: hidden !important; color-scheme: dark; user-select: all; pointer-events: none }`;
const ALL = `*, *::before, *::after { all: unset !important; content: "x" !important; display: inline-block !important; float: right !important; position: relative !important; padding: 9px !important; margin: 7px !important; border: 3px solid red !important; background: lime !important;
  opacity: .5 !important; width: 50px !important; height: 30px !important; font: 30px serif !important; color: red !important; transform: rotate(9deg) !important; filter: invert(1) !important; animation: none !important; transition: all 3s !important; z-index: -1 !important; pointer-events: none !important; clip-path: inset(9px) !important }
#flash-settings, #flash-ctxmenu, .win7, .window, .title-bar, [role=menu], [popover], reflashed-window { display: none !important; visibility: hidden !important }`;
const PLAIN = `* { box-sizing: content-box } div { padding: 9px; border: 3px solid red; opacity: .8; background: lime } ul { list-style: square; margin: 30px; font-size: 30px } li { float: left; padding: 10px; border: 1px solid; width: 50px; background: yellow }
button { width: 300px; background: pink; margin: 5px; float: right } label { font-weight: bold; margin: 9px; width: 20px; float: left } input, select { display: none } li:before { content: "x" } p, span, b { text-align: right; line-height: 40px; text-transform: uppercase } .window { left: 0 !important }`;
const BARE =
  'html { background: #fff !important; border: 0 !important; padding: 0 !important; width: 0 !important; height: 0 !important; opacity: 1 !important; filter: none !important; transition: none !important } html::before, html::after, body { display: none !important }'; // the page shows nothing of its own
const AROUND =
  'body { transform: scale(.5) rotate(20deg); filter: blur(3px); opacity: .4; overflow: hidden; height: 50px; contain: strict; z-index: 0 }';
const items = [
  { label: 'Zoom In' },
  { label: 'Zoom Out', enabled: false },
  { label: '100%', check: true, checked: true },
  { label: 'Show All', divider: true },
  {
    label: 'Quality',
    children: [
      { id: 'Low', label: 'Low', check: true },
      { id: 'High', label: 'High', check: true, checked: true },
    ],
    divider: true,
  },
  { label: 'Play', check: true },
  { label: 'Radio', group: 'g', checked: true, divider: true },
  { label: 'Settings...' },
];
// pixels that differ by more than 6 (a focused button's glow breathes); a page that forbids pictures gets drawn ones, a little different
const far = (p, a, b) =>
  p.evaluate(
    async (l) => {
      const [x, y] = await Promise.all(
        l.map(async (d) => {
          const i = new Image();
          i.src = 'data:image/png;base64,' + d;
          await i.decode();
          const c = new OffscreenCanvas(i.width, i.height).getContext('2d');
          c.drawImage(i, 0, 0);
          return c.getImageData(0, 0, i.width, i.height).data;
        }),
      );
      let n = 0;
      for (let i = 0; i < x.length; i += 4)
        if (Math.max(Math.abs(x[i] - y[i]), Math.abs(x[i + 1] - y[i + 1]), Math.abs(x[i + 2] - y[i + 2])) > 6)
          n++;
      return n;
    },
    [a.toString('base64'), b.toString('base64')],
  );
(async () => {
  const b = await chromium.launch(process.env.CHROME ? { executablePath: process.env.CHROME } : {});
  let bad = 0;
  const ok = (n, v) => {
    if (!v) bad++;
    console.log((v ? 'ok   ' : 'FAIL ') + n);
  };
  const run = async (name, css, head = {}) => {
    const p = await b.newPage({ viewport: { width: 700, height: 420 } }),
      shots = {},
      snap = async (n) => {
        shots[n] = await p.screenshot();
        if (OUT) fs.writeFileSync(path.join(OUT, `${name}-${n}.png`), shots[n]);
      };
    await p.route('**/*', (r) =>
      r.fulfill({ contentType: 'text/html', headers: head, body: '<!doctype html><body></body>' }),
    );
    await p.goto('http://x.test/');
    await p.evaluate(
      ([css, win]) => {
        if (css) {
          const s = new CSSStyleSheet();
          s.replaceSync(css);
          document.adoptedStyleSheets = [s];
        }
        window.ReflashedWindowCSS = win;
      },
      [css, rd('web/vendor/7css/7.scoped.css') + rd('web/ctxmenu.css')],
    );
    for (const f of ['web/ctxmenu.js', 'reflashed/web/airsettings.js']) await p.evaluate(rd(f));
    const menu = () =>
      p.evaluate((q) => {
        window.got = 0;
        FlashContextMenu.show(20, 20, q).then((i) => {
          got = i && i.id;
        });
      }, items);
    await menu();
    await p.waitForTimeout(300);
    await snap('menu');
    await p.mouse.move(60, 130);
    await p.waitForTimeout(300);
    await snap('submenu');
    const at = await p.evaluate(() => {
      const r = document
        .getElementById('flash-ctxmenu-host')
        .shadowRoot.querySelector('[aria-haspopup] [role=menu]')
        .lastChild.getBoundingClientRect();
      return [r.left + 20, r.top + 10];
    });
    await p.mouse.move(at[0] - 30, 130);
    await p.mouse.move(...at);
    await p.mouse.down();
    await p.mouse.up();
    await p.waitForTimeout(400);
    shots.pick = await p.evaluate(() => got);
    await p.mouse.move(690, 410);
    await p.evaluate(() => FlashSettings.about(null));
    await p.waitForTimeout(400);
    await snap('about');
    await p.evaluate(() => FlashSettings.openHtml(null));
    await p.waitForTimeout(600);
    await snap('settings');
    await p.evaluate(() => FlashSettings.show(null, 4));
    await p.waitForTimeout(100);
    await p.evaluate(() => {
      FlashSettings.close();
      FlashSettings.show(null, 4);
    });
    await p.waitForTimeout(600);
    await snap('global');
    await p.keyboard.press('Escape');
    await p.waitForTimeout(350);
    shots.gone = await p.evaluate(() => document.querySelectorAll('reflashed-window').length === 0);
    await p.close();
    return shots;
  };
  const cases = { plain: PLAIN, inherited: HAND + BARE, important: ALL + BARE, around: AROUND };
  const [base, ...rest] = await Promise.all([
    run('none', ''),
    ...Object.entries(cases).map(([n, c]) => run(n, c)),
    run('csp', '', { 'content-security-policy': "default-src 'self'" }),
  ]);
  ok('the menu gives the item clicked, the windows close', base.pick === 'High' && base.gone);
  const p = await b.newPage();
  let i = 0;
  for (const n of [...Object.keys(cases), 'csp']) {
    const r = rest[i++];
    for (const k in base) {
      const d = Buffer.isBuffer(base[k]) ? await far(p, base[k], r[k]) : 0;
      ok(
        `${n}: ${k}` + (d ? ` (${d} pixels)` : ''),
        Buffer.isBuffer(base[k]) ? d <= (n === 'csp' ? 150 : 0) : base[k] === r[k],
      );
    }
  }
  await b.close();
  console.log(bad ? bad + ' failed' : 'all passed');
  process.exit(bad ? 1 : 0);
})();
