// The Settings/About windows and the menu as windows: title-bar dragging, modality, focus, and what text can be selected.
//   NODE_PATH=$(npm root -g) node tools/tests/menuwin.js [about.png]
'use strict';
const fs = require('fs'), path = require('path'), { chromium } = require('playwright'), R = path.join(__dirname, '../..'), rd = (f) => fs.readFileSync(path.join(R, f), 'utf8');
(async () => {
  const b = await chromium.launch(process.env.CHROME ? { executablePath: process.env.CHROME } : {}), p = await b.newPage({ viewport: { width: 700, height: 500 } }); let bad = 0;
  const ok = (n, v, x) => { if (!v) bad++; console.log((v ? 'ok   ' : 'FAIL ') + n + (v ? '' : ' ' + JSON.stringify(x))); };
  await p.route('**/*', (r) => r.fulfill({ contentType: 'text/html', body: '<!doctype html><body style="background:#8c5"><p>Text of the page</p><p style="margin-top:430px">More text</p></body>' })); await p.goto('http://x.test/');
  for (const f of ['web/vendor/7css/7.scoped.css', 'web/ctxmenu.css']) await p.addStyleTag({ content: rd(f) });
  for (const f of ['web/ctxmenu.js', 'airwasm/web/airsettings.js']) await p.addScriptTag({ content: rd(f) });
  const box = () => p.evaluate(() => { const w = document.querySelector('#flash-settings .window'); if (!w) return null; return [w.offsetLeft, w.offsetTop, w.offsetWidth, w.offsetHeight]; });
  const sel = () => p.evaluate(() => String(getSelection())), eq = (x, y) => JSON.stringify(x) === JSON.stringify(y), m = p.mouse;
  const dragTo = async (x, y, dx, dy, up = true) => { await m.move(x, y); await m.down(); await m.move(x + dx / 2, y + dy / 2); await m.move(x + dx, y + dy); if (up) await m.up(); };
  await p.evaluate(() => FlashSettings.about(null)); await p.waitForTimeout(350); const a = await box(); if (process.argv[2]) await p.screenshot({ path: process.argv[2] });
  ok('About client area 500 x 117', eq(await p.evaluate(() => { const c = document.querySelector('#flash-settings .window-body'); return [c.clientWidth, c.clientHeight]; }), [500, 117]));
  ok('OK has the focus', await p.evaluate(() => document.activeElement.textContent === 'OK'));
  await dragTo(a[0] + 100, a[1] + 12, 37, -61); let n = await box(); ok('title bar drags', eq(n, [a[0] + 37, a[1] - 61, a[2], a[3]]), n);
  await m.move(300, 300); ok('released', eq(await box(), n));
  await dragTo(n[0] + 100, n[1] + 60, 50, 50); ok('the body does not drag', eq(await box(), n)); ok('nor select', await sel() === '', await sel());
  await m.dblclick(n[0] + 100, n[1] + 45); await p.keyboard.press('Control+a'); ok('double click and Ctrl+A select nothing', await sel() === '', await sel());
  await m.move(n[0] + 100, n[1] + 12); await m.down({ button: 'right' }); await m.move(n[0] + 150, n[1] + 40); await m.up({ button: 'right' }); ok('the right button does not drag', eq(await box(), n));
  await dragTo(n[0] + 100, n[1] + 12, 40, 40, false); await p.keyboard.press('Escape'); ok('Escape puts it back', eq(await box(), n), await box()); await m.move(200, 200); ok('and ends the drag', eq(await box(), n)); await m.up();
  await dragTo(n[0] + 100, n[1] + 12, -900, -900); let e = await box(); ok('cannot be lost', e[1] === 0 && e[0] === 120 - e[2], e);
  await dragTo(e[0] + e[2] - 90, 12, 1200, 1200); e = await box(); ok('nor at the other corner', e[0] === 580 && e[1] === 476, e);
  await p.setViewportSize({ width: 500, height: 400 }); await p.waitForTimeout(150); e = await box(); ok('follows a smaller page', e[0] === 380 && e[1] === 376, e); await p.setViewportSize({ width: 700, height: 500 });
  await m.click(5, 5); ok('modal: a click beside it keeps it', !!await box()); await p.waitForTimeout(600); ok('and it is active again', await p.evaluate(() => document.querySelector('#flash-settings .window').classList.contains('active')));
  await p.evaluate(() => FlashSettings.about(null)); await p.keyboard.press('Tab'); ok('Tab stays inside', await p.evaluate(() => document.activeElement.textContent === 'OK'));
  await p.keyboard.press('Enter'); ok('Enter is OK', !await box());
  await p.evaluate(() => FlashSettings.about(null)); await p.click('#flash-settings .is-close'); ok('the X closes', !await box());
  await p.evaluate(() => FlashSettings.openHtml(null)); await p.keyboard.press('Escape'); ok('Escape closes', !await box());
  await p.evaluate(() => { window.got = null; FlashContextMenu.show(50, 50, [{ id: 1, label: 'One' }, { id: 2, label: 'Two', check: true, checked: true }, { id: 3, label: 'Three' }]).then((i) => { got = i && i.id; }); });
  await p.waitForTimeout(300); await dragTo(100, 62, 0, 40, false); ok('the menu has no selection', await sel() === '', await sel()); await m.up(); await p.keyboard.press('Escape');
  await p.evaluate(() => { FlashSettings.about(null); }); await p.waitForTimeout(350);
  await p.evaluate(() => { FlashSettings.close(); }); ok('a closed window fades, out of the way', await p.evaluate(() => { const w = document.getElementById('flash-settings-closing'); return !!w && w.style.pointerEvents === 'none' && !document.getElementById('flash-settings'); }));
  await p.waitForTimeout(400); ok('and is gone', await p.evaluate(() => !document.getElementById('flash-settings-closing')));
  await b.close(); console.log(bad ? bad + ' failed' : 'all passed'); process.exit(bad ? 1 : 0);
})();
