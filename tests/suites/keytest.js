// Keyboard and focus with real browser keys (docs/NOTES.md, Session 82): node reflashed/web/keytest.js
// The movie is an <embed>, so its keys need a click first, as in a browser with Flash Player. Uses tools/tests/keys.swf.
// Env: WASM=<player>. Values: Windows key codes and Flash's KeyLocation (1 left, 2 right, 3 keypad).
const http = require('http'),
  fs = require('fs'),
  path = require('path');
const { chromium } = require('playwright');
const { map, types } = require('./sitesrv.js');
const srv = http.createServer((q, r) => {
  const u = new URL(q.url, 'http://x');
  if (u.pathname === '/page') {
    r.writeHead(200, { 'Content-Type': 'text/html' });
    return r.end(
      '<!DOCTYPE html><script>window.Reflashed={config:{autoplay:"on",trace:true}};document.addEventListener("reflashed-trace",(e)=>console.log("TRACE "+e.detail),true)</script><script src="/reflashed.js"></script><input id=other><br><embed type="application/x-shockwave-flash" id=p width=200 height=100 src="/tests/' +
        (u.searchParams.get('swf') || 'keys') +
        '.swf">',
    );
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
(async () => {
  await new Promise((r) => srv.listen(0, r));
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
  await pg.goto(`http://localhost:${srv.address().port}/page?test=1`);
  for (let i = 0; i < 100 && !out.includes('end'); i++) await pg.waitForTimeout(200);
  console.log('start:', out.join(', '));
  if (!out.length) {
    console.log('FAIL the movie did not start');
    process.exit(1);
  }
  const step = async (what, f, want) => {
    out = [];
    await f();
    await pg.waitForTimeout(250);
    n++;
    const got = out.join(', ');
    if (got !== want) bad++;
    console.log(got === want ? 'ok  ' : 'FAIL', what, got === want ? '' : `\n  got  ${got}\n  want ${want}`);
  };
  const k = pg.keyboard,
    at = await pg.locator('#p, reflashed-player').first().boundingBox(),
    press = (key) => async () => {
      await k.down(key);
      await k.up(key);
    };
  const click = () => pg.mouse.click(at.x + 50, at.y + 50),
    key = (what, c, want) => step(what, press(c), `down ${want}, up ${want}`);
  await step('it starts with the focus', click, '');
  await key('a', 'KeyA', '65 97 0');
  await key('Enter', 'Enter', '13 13 0');
  await key('Numpad Enter', 'NumpadEnter', '13 13 3');
  await key('Numpad *', 'NumpadMultiply', '106 42 3');
  await key('Numpad /', 'NumpadDivide', '111 47 3');
  await key('Scroll Lock', 'ScrollLock', '145 0 0');
  await step('left Shift', press('ShiftLeft'), 'down 16 0 1 S, up 16 0 1');
  await step('right Shift', press('ShiftRight'), 'down 16 0 2 S, up 16 0 2');
  await step(
    'Shift let go before A',
    async () => {
      await k.down('ShiftLeft');
      await k.down('KeyA');
      await k.up('ShiftLeft');
      await k.up('KeyA');
    },
    'down 16 0 1 S, down 65 65 0 S, up 16 0 0, up 65 97 0',
  ); // a key-up has the last key-down's location (View::KeyUp)
  await step(
    'losing the focus releases keys',
    async () => {
      await k.down('KeyB');
      await pg.focus('#other');
    },
    'down 66 98 0, up 66 98 0, stage deactivate, root deactivate',
  );
  await k.up('KeyB');
  await step('no keys without it', press('KeyA'), '');
  await step('and back', click, 'stage activate, root activate');
  // the clipboard: what the movie put there comes back in its paste event (tools/tests/clip.swf)
  out = [];
  await pg.goto(`http://localhost:${srv.address().port}/page?test=1&swf=clip`);
  for (let i = 0; i < 100 && !out.includes('click'); i++) await pg.waitForTimeout(200);
  await click();
  for (let i = 0; i < 50 && !out.includes('end'); i++) await pg.waitForTimeout(100);
  const want = fs.readFileSync(path.join(__dirname, '../../tools/tests/clip.txt'), 'utf8').trim();
  n++;
  const got = out.filter((l) => l !== 'click').join('\n');
  if (got !== want) {
    bad++;
    console.log('FAIL clipboard formats\n' + got);
  } else console.log("ok   clipboard formats as in Adobe's projector");
  for (const [key, ev] of [
    ['Control+KeyC', 'copy'],
    ['Control+KeyX', 'cut'],
    ['Control+KeyA', 'selectAll'],
    ['Delete', ''],
    ['Control+Insert', ''],
    ['Shift+Delete', ''],
  ])
    await step(key, () => k.press(key), ev);
  await step(
    'paste',
    () => k.press('Control+KeyV'),
    'paste air:text=t, paste air:html=<b>h</b>, paste air:rtf=r, paste mine=1, paste late=l1, paste late=l1, paste none=null, paste air:url=null, clone=true|false|1, pasted',
  );
  // input methods: the browser's own composition events, by the DevTools protocol (tools/tests/ime.swf)
  out = [];
  await pg.goto(`http://localhost:${srv.address().port}/page?test=1&swf=ime`);
  for (let i = 0; i < 100 && !out.includes('end'); i++) await pg.waitForTimeout(200);
  const cdp = await pg.context().newCDPSession(pg);
  const ime = async () => {
    await cdp.send('Input.imeSetComposition', { text: '\u306b', selectionStart: 1, selectionEnd: 1 });
    await cdp.send('Input.imeSetComposition', { text: '\u306b\u307b', selectionStart: 2, selectionEnd: 2 });
    await cdp.send('Input.insertText', { text: '\u65e5\u672c' });
  };
  await step('no text without a field', ime, '');
  await step('a field takes the focus', click, 'focusIn');
  await step('a key', press('KeyA'), 'down 65 97, input a, is a');
  await step('input method', ime, 'input \u65e5, is a\u65e5, input \u672c, is a\u65e5\u672c');
  await step('text without a key', () => k.insertText('\u00e4'), 'input \u00e4, is a\u65e5\u672c\u00e4');
  await step('Backspace', press('Backspace'), 'down 8 8, is a\u65e5\u672c');
  await step('another click in it', click, '');
  await step('a key again', press('KeyB'), 'down 66 98, input b, is a\u65e5\u672cb');
  await step('elsewhere in the movie', () => pg.mouse.click(at.x + 150, at.y + 50), 'focusOut');
  await step('a key there', press('KeyC'), 'down 67 99');
  await step('no text there', ime, '');
  await step('back', click, 'focusIn');
  await step('out of the movie', () => pg.focus('#other'), 'deactivate, focusOut');
  // clicks count on the drawn shape only (tools/tests/hit.swf): in the circle, off its corner, in the square, 5 pixels off it
  out = [];
  await pg.goto(`http://localhost:${srv.address().port}/page?test=1&swf=hit`);
  for (let i = 0; i < 100 && !out.includes('end'); i++) await pg.waitForTimeout(200);
  for (const [x, y, w] of [
    [50, 50, 'circle'],
    [25, 25, 'stage'],
    [140, 40, 'square'],
    [165, 40, 'stage'],
    [140, 65, 'stage'],
  ])
    await step(`click at ${x},${y}`, () => pg.mouse.click(at.x + x, at.y + y), `hit ${w}`);
  console.log(bad ? `${bad} FAILED` : `all ${n} ok`);
  await br.close();
  srv.close();
  process.exit(bad ? 1 : 0);
})();
