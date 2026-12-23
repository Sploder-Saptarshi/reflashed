// node tools/tests/menustyle.js [shot.png]: the context menu and our dialogs must look the same whatever styles the page has
// (rules for div and button are only tried on the menu)
const fs = require('fs'), path = require('path'), { chromium } = require('playwright'), W = path.join(__dirname, '../../web/');
const PAGE = `* { box-sizing: content-box } body { text-align: center; text-transform: uppercase; letter-spacing: 3px; word-spacing: 9px; text-indent: 20px; font: italic bold 20px/40px serif; color: red; cursor: wait; text-shadow: 1px 1px red; white-space: pre; direction: rtl }
div { padding: 9px; border: 3px solid red; opacity: .8; background: lime } ul { list-style: square; margin: 30px; text-align: right; font-size: 30px } li { float: left; padding: 10px; margin: 5px; border: 1px solid; width: 50px; background: yellow; display: inline-block; text-align: center }
button { width: 300px; background: pink; margin: 5px; float: right } label { font-weight: bold; margin: 9px; width: 20px; float: left } input { display: inline } li:before { content: "x" } nav li, ul li a { color: lime }`;
(async () => {
  const b = await chromium.launch({ executablePath: process.env.CHROME }), shots = [];
  for (const css of ['', PAGE]) for (const hover of [0, 1]) {
    const p = await b.newPage({ viewport: { width: 500, height: 420 } }); await p.setContent(`<!doctype html><html><head><style>html { background: #fff } ${css}</style></head><body></body></html>`);
    for (const f of ['vendor/7css/7.scoped.css', 'ctxmenu.css']) await p.addStyleTag({ content: fs.readFileSync(W + f, 'utf8') }); await p.addScriptTag({ content: fs.readFileSync(W + 'ctxmenu.js', 'utf8') });
    await p.evaluate(() => { const q = [['Low'], ['High', 1]].map(([label, c]) => ({ id: label, label, check: true, checked: !!c })); FlashContextMenu.show(20, 20, [{ label: 'Zoom In' }, { label: 'Zoom Out', enabled: false }, { label: '100%', check: true, checked: true }, { label: 'Show All', divider: true },
      { label: 'Quality', children: q, divider: true }, { label: 'Play', check: true }, { label: 'Radio', group: 'g', checked: true, divider: true }, { label: 'Settings...' }]); });
    if (hover) await p.hover('#flash-ctxmenu [aria-haspopup]'); await p.waitForTimeout(300); shots.push(await p.screenshot()); await p.close();
  }
  const dlg = [];
  for (const css of ['', PAGE.slice(PAGE.indexOf('body'), PAGE.indexOf('\n'))]) {
    const p = await b.newPage({ viewport: { width: 500, height: 420 } }); await p.route('**/*', (r) => r.fulfill({ contentType: 'text/html', body: `<!doctype html><style>${css}</style><body></body>` })); await p.goto('http://x.test/');
    await p.addStyleTag({ content: fs.readFileSync(W + 'vendor/7css/7.scoped.css', 'utf8') }); await p.addScriptTag({ content: fs.readFileSync(W + '../airwasm/web/airsettings.js', 'utf8') });
    await p.evaluate(() => { FlashSettings.about(null); }); await p.waitForTimeout(300); dlg.push(await p.screenshot()); await p.close();
  }
  const same2 = dlg[0].equals(dlg[1]), same = shots[0].equals(shots[2]) && shots[1].equals(shots[3]); if (process.argv[2]) fs.writeFileSync(process.argv[2], shots[3]); if (process.argv[3]) fs.writeFileSync(process.argv[3], shots[1]);
  console.log(same ? 'ok   the page\'s styles do not reach the menu' : 'FAIL the page\'s styles change the menu'); console.log(same2 ? 'ok   nor the dialogs' : 'FAIL nor the dialogs'); await b.close(); process.exit(same && same2 ? 0 : 1);
})();
