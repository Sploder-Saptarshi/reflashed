// The Settings/About windows and the menu as windows: title-bar dragging, modality, focus, and what text can be selected.
//   NODE_PATH=$(npm root -g) node tools/tests/menuwin.js [about.png]
'use strict';
const fs = require('fs'),
  path = require('path'),
  { chromium } = require('playwright'),
  R = path.join(__dirname, '../..'),
  rd = (f) => fs.readFileSync(path.join(R, f), 'utf8');
(async () => {
  const b = await chromium.launch(process.env.CHROME ? { executablePath: process.env.CHROME } : {}),
    p = await b.newPage({ viewport: { width: 700, height: 500 } });
  let bad = 0;
  const ok = (n, v, x) => {
    if (!v) bad++;
    console.log((v ? 'ok   ' : 'FAIL ') + n + (v ? '' : ' ' + JSON.stringify(x)));
  };
  await p.route('**/*', (r) =>
    r.fulfill({
      contentType: 'text/html',
      body: '<!doctype html><body style="background:#8c5"><p>Text of the page</p><p style="margin-top:430px">More text</p></body>',
    }),
  );
  await p.goto('http://x.test/');
  await p.evaluate(
    (c) => {
      window.ReflashedWindowCSS = c;
      window.$w = (q) => {
        const h = document.getElementById('flash-settings-host');
        return h && h.shadowRoot.querySelector(q);
      };
      window.focused = () => {
        let a = document.activeElement;
        while (a && a.shadowRoot) a = a.shadowRoot.activeElement;
        return a;
      };
    },
    rd('web/vendor/7css/7.scoped.css') + rd('web/ctxmenu.css'),
  );
  for (const f of ['web/ctxmenu.js', 'reflashed/web/airsettings.js'])
    await p.addScriptTag({ content: rd(f) });
  const box = () =>
    p.evaluate(() => {
      const w = $w('.window');
      if (!w) return null;
      return [w.offsetLeft, w.offsetTop, w.offsetWidth, w.offsetHeight];
    });
  const sel = () => p.evaluate(() => String(getSelection())),
    eq = (x, y) => JSON.stringify(x) === JSON.stringify(y),
    m = p.mouse;
  const dragTo = async (x, y, dx, dy, up = true) => {
    await m.move(x, y);
    await m.down();
    await m.move(x + dx / 2, y + dy / 2);
    await m.move(x + dx, y + dy);
    if (up) await m.up();
  };
  await p.evaluate(() => FlashSettings.about(null));
  await p.waitForTimeout(350);
  const a = await box();
  if (process.argv[2]) await p.screenshot({ path: process.argv[2] });
  ok(
    'About client area 500 x 117',
    eq(
      await p.evaluate(() => {
        const c = $w('.window-body');
        return [c.clientWidth, c.clientHeight];
      }),
      [500, 117],
    ),
  );
  ok('OK has the focus', await p.evaluate(() => focused().textContent === 'OK'));
  // the button goes down under the pointer, comes up when it leaves, and only a release on it closes
  const okb = () =>
    p.evaluate(() => {
      const b = $w('.fs-ok'),
        c = getComputedStyle(b),
        t = document.createRange();
      t.selectNodeContents(b);
      const r = b.getBoundingClientRect(),
        q = t.getBoundingClientRect();
      return {
        r: [r.left, r.top, r.width, r.height],
        text: [q.left - r.left, q.top - r.top],
        sunk: c.boxShadow.split('inset').length === 2,
      };
    });
  const up = await okb(),
    bx = up.r[0] + 30,
    by = up.r[1] + 10;
  ok('OK is 71 x 23, raised', up.r[2] === 71 && up.r[3] === 23 && !up.sunk, up);
  await m.move(bx, by);
  await m.down();
  const dn = await okb();
  if (process.argv[4]) await p.screenshot({ path: process.argv[4] });
  ok(
    'pressed: flat, its text a pixel right and down',
    dn.sunk && dn.text[0] - up.text[0] === 1 && dn.text[1] - up.text[1] === 1,
    [up, dn],
  );
  await m.move(bx, by + 60);
  ok('up when the pointer leaves', !(await okb()).sunk);
  await m.move(bx, by);
  ok('down again', (await okb()).sunk);
  await m.move(bx, by + 60);
  await m.up();
  ok('let go outside: stays open', !!(await box()));
  await p.keyboard.down(' ');
  ok('the space bar presses it', (await okb()).sunk);
  await p.keyboard.up(' ');
  ok('and closes', !(await box()));
  await p.evaluate(() => FlashSettings.about(null));
  await p.waitForTimeout(350);
  await dragTo(a[0] + 100, a[1] + 12, 37, -61);
  let n = await box();
  ok('title bar drags', eq(n, [a[0] + 37, a[1] - 61, a[2], a[3]]), n);
  await m.move(300, 300);
  ok('released', eq(await box(), n));
  await dragTo(n[0] + 100, n[1] + 60, 50, 50);
  ok('the body does not drag', eq(await box(), n));
  ok('nor select', (await sel()) === '', await sel());
  await m.dblclick(n[0] + 100, n[1] + 45);
  await p.keyboard.press('Control+a');
  ok('double click and Ctrl+A select nothing', (await sel()) === '', await sel());
  await m.move(n[0] + 100, n[1] + 12);
  await m.down({ button: 'right' });
  await m.move(n[0] + 150, n[1] + 40);
  await m.up({ button: 'right' });
  ok('the right button does not drag', eq(await box(), n));
  await dragTo(n[0] + 100, n[1] + 12, 40, 40, false);
  await p.keyboard.press('Escape');
  ok('Escape puts it back', eq(await box(), n), await box());
  await m.move(200, 200);
  ok('and ends the drag', eq(await box(), n));
  await m.up();
  await dragTo(n[0] + 100, n[1] + 12, -900, -900);
  let e = await box();
  ok('cannot be lost', e[1] === 0 && e[0] === 120 - e[2], e);
  await dragTo(e[0] + e[2] - 90, 12, 1200, 1200);
  e = await box();
  ok('nor at the other corner', e[0] === 580 && e[1] === 476, e);
  await p.setViewportSize({ width: 500, height: 400 });
  await p.waitForTimeout(150);
  e = await box();
  ok('follows a smaller page', e[0] === 380 && e[1] === 376, e);
  await p.setViewportSize({ width: 700, height: 500 });
  await p.waitForTimeout(150);
  e = await box();
  ok('and gets its place back', e[0] === 580 && e[1] === 476, e);
  // with a player: a canvas at 40,60 in a page with a field and a button
  await p.evaluate(() => {
    document.body.innerHTML =
      '<input id=f style="position:absolute;left:5px;top:5px"><button id=b style="position:absolute;left:300px;top:5px">B</button><canvas id=c tabindex=0 style="position:absolute;left:40px;top:60px;width:640px;height:400px;background:#48c"></canvas><div style="height:2000px"></div>';
    window.hits = [];
    b.onclick = () => hits.push('b');
    for (const t of ['pointerdown', 'pointermove', 'mousedown', 'click'])
      c.addEventListener(t, () => hits.push(t));
    window.pl = { canvas: c };
    FlashSettings.about(pl);
  });
  await p.waitForTimeout(350);
  const active = () => p.evaluate(() => $w('.window').classList.contains('active')),
    mid = (l, w, x) => Math.abs(x[0] - (l + (w - x[2]) / 2)) <= 1;
  ok('in the middle of the player', mid(40, 640, await box()), await box());
  await p.evaluate(() => {
    c.style.left = '100px';
    c.style.width = '580px';
  });
  await p.waitForTimeout(100);
  ok('moves with it', mid(100, 580, await box()), await box());
  const seen = [];
  await p.exposeFunction('seen', (v) => {
    seen.push(v);
  });
  await p.evaluate(() => {
    const w = $w('.window');
    new MutationObserver(() => seen(w.classList.contains('active'))).observe(w, {
      attributes: true,
      attributeFilter: ['class'],
    });
  });
  await m.click(110, 440);
  await p.waitForTimeout(600);
  ok(
    'a click on the movie: the frame blinks',
    eq(seen, [false, true, false, true, false, true]) && (await active()),
    seen,
  );
  ok('the movie gets nothing', eq(await p.evaluate(() => hits), []), await p.evaluate(() => hits));
  await m.click(690, 490);
  ok('a click on the page: inactive', !(await active()) && !!(await box()));
  await m.click(305, 12);
  ok('the page works', eq(await p.evaluate(() => hits), ['b']));
  await m.click(20, 12);
  await p.keyboard.type('abc');
  ok(
    'its fields too',
    (await p.evaluate(() => f.value === 'abc' && document.activeElement === f)) && !(await active()),
  );
  let q = await box();
  await m.click(q[0] + 100, q[1] + 60);
  ok(
    'a click in the window: active, OK has the focus again',
    (await active()) && (await p.evaluate(() => focused().textContent === 'OK')),
  );
  await p.evaluate(() => {
    document.hasFocus = () => false;
    window.dispatchEvent(new Event('blur'));
  });
  await p.waitForTimeout(30);
  ok('the browser loses the focus: inactive', !(await active()));
  if (process.argv[3]) await p.screenshot({ path: process.argv[3] });
  await p.evaluate(() => {
    delete document.hasFocus;
    window.dispatchEvent(new Event('focus'));
  });
  ok('and back: active', await active());
  await p.evaluate(() => {
    f.focus();
  });
  ok('focus by script: inactive', !(await active()));
  await p.evaluate(() => {
    c.focus();
  });
  ok(
    'the player gives the focus to its window',
    (await active()) && (await p.evaluate(() => document.activeElement !== c)),
  );
  await p.evaluate(() => {
    f.focus();
    FlashSettings.close();
  });
  ok(
    'closed while inactive: the focus stays on the page',
    await p.evaluate(() => document.activeElement === f),
  );
  await p.evaluate(() => {
    FlashSettings.about(pl);
    FlashSettings.close();
  });
  ok('closed while active: to the player', await p.evaluate(() => document.activeElement === c));
  // Windows' beep: once for each click on the movie behind the window (starting again), none for anything else
  await p.evaluate(() => {
    const n = 22050,
      w = new DataView(new ArrayBuffer(44 + 2 * n)),
      t = (o, v) => [...v].forEach((c, i) => w.setUint8(o + i, c.charCodeAt(0)));
    t(0, 'RIFF');
    w.setUint32(4, 36 + 2 * n, true);
    t(8, 'WAVEfmt ');
    w.setUint32(16, 16, true);
    w.setUint16(20, 1, true);
    w.setUint16(22, 1, true);
    w.setUint32(24, 44100, true);
    w.setUint32(28, 88200, true);
    w.setUint16(32, 2, true);
    w.setUint16(34, 16, true);
    t(36, 'data');
    w.setUint32(40, 2 * n, true);
    for (let i = 0; i < n; i++) w.setInt16(44 + 2 * i, 3000 * Math.sin(i / 10), true);
    window.beeps = [];
    const o = AudioBufferSourceNode.prototype.start,
      e = AudioBufferSourceNode.prototype.stop;
    AudioBufferSourceNode.prototype.start = function () {
      beeps.push('start ' + this.buffer.duration);
      return o.apply(this, arguments);
    };
    AudioBufferSourceNode.prototype.stop = function () {
      beeps.push('stop');
      return e.apply(this, arguments);
    };
    pl.startOpts = {
      asset: async (name) => {
        beeps.push(name);
        return w.buffer;
      },
    };
    FlashSettings.about(pl);
  });
  await p.waitForTimeout(400);
  const beeps = () => p.evaluate(() => beeps.splice(0));
  q = await box();
  await m.click(q[0] + 100, q[1] + 60);
  await m.click(690, 490);
  await m.click(q[0] + 100, q[1] + 60);
  let bp = await beeps();
  ok('opening About, a click in it or on the page: silent', eq(bp, ['ding.wav']), bp);
  await m.click(110, 440);
  await p.waitForTimeout(100);
  await m.click(110, 440);
  await p.waitForTimeout(100);
  bp = await beeps();
  ok('each click on the movie: the beep, from its start', eq(bp, ['start 0.5', 'stop', 'start 0.5']), bp);
  await p.keyboard.press('Enter');
  await p.waitForTimeout(100);
  bp = await beeps();
  ok('OK is silent', !(await box()) && eq(bp, []), bp);
  await p.evaluate(() => FlashSettings.about(null));
  const tabs = [];
  for (let i = 0; i < 3; i++) {
    await p.keyboard.press('Tab');
    tabs.push(await p.evaluate(() => focused().textContent));
  }
  ok('Tab stays inside', eq(tabs, ['reflashed.pages.dev', 'OK', 'reflashed.pages.dev']), tabs);
  {
    await p
      .context()
      .route('https://reflashed.pages.dev/**', (r) => r.fulfill({ contentType: 'text/html', body: 'site' }));
    const at = p.url(),
      a = 'a.fs-link';
    const opens = async (f) => {
      const [t] = await Promise.all([p.context().waitForEvent('page', { timeout: 5000 }), f()]).catch(() => [
        null,
      ]);
      const u = t && t.url(),
        o = t && (await t.waitForLoadState().then(() => t.evaluate(() => [location.href, window.opener])));
      if (t) await t.close();
      return o || u;
    };
    let o = await opens(() => p.click(a));
    ok(
      'the link opens a new tab',
      eq(o, ['https://reflashed.pages.dev/', null]) && p.url() === at && !!(await box()),
      o,
    );
    await p.evaluate((a) => $w(a).focus(), a);
    o = await opens(() => p.keyboard.press('Enter'));
    ok('and with Enter', eq(o, ['https://reflashed.pages.dev/', null]), o);
    await p.bringToFront();
    await p.evaluate(() => $w('.fs-ok').focus());
  }
  await p.keyboard.press('Enter');
  ok('Enter is OK', !(await box()));
  await p.evaluate(() => FlashSettings.about(null));
  await p.click('#flash-settings .is-close');
  ok('the X closes', !(await box()));
  await p.evaluate(() => FlashSettings.about(null));
  await p.waitForTimeout(350);
  await p.click('#flash-settings .fs-ok');
  ok('OK closes', !(await box()));
  await p.evaluate(() => FlashSettings.openHtml(null));
  await p.keyboard.press('Escape');
  ok('Escape closes', !(await box()));
  await p.evaluate(() => {
    window.got = null;
    FlashContextMenu.show(50, 50, [
      { id: 1, label: 'One' },
      { id: 2, label: 'Two', check: true, checked: true },
      { id: 3, label: 'Three' },
    ]).then((i) => {
      got = i && i.id;
    });
  });
  await p.waitForTimeout(300);
  await dragTo(100, 62, 0, 40, false);
  ok('the menu has no selection', (await sel()) === '', await sel());
  await m.up();
  await p.keyboard.press('Escape');
  await p.addStyleTag({
    content:
      'body p, body span { text-align: justify; line-height: 30px; margin-bottom: 25px; letter-spacing: 2px; text-transform: uppercase }',
  });
  await p.evaluate(() => FlashSettings.about(null));
  await p.waitForTimeout(350);
  const tm = await p.evaluate(() => {
    const l = $w('.fs-tm'),
      s = l.firstChild.getBoundingClientRect(),
      k = $w('.fs-ok').getBoundingClientRect(),
      c = getComputedStyle(l);
    return [
      Math.round(s.width),
      s.right < k.right,
      l.firstChild.getClientRects().length,
      c.textAlign,
      c.lineHeight,
      c.textTransform,
    ];
  });
  ok(
    "About: the page's rules stay out, the text ends before the button's edge",
    tm[0] <= 430 && tm[1] && tm[2] === 1 && tm[3] === 'start' && tm[4] === '13px' && tm[5] === 'none',
    tm,
  );
  await p.evaluate(() => FlashSettings.close());
  await p.evaluate(() => {
    FlashSettings.about(null);
  });
  await p.waitForTimeout(350);
  await p.evaluate(() => {
    FlashSettings.close();
  });
  ok(
    'a closed window fades, out of the way',
    await p.evaluate(() => {
      const w = document.getElementById('flash-settings-closing-host');
      return (
        !!w &&
        w.shadowRoot.firstChild.style.pointerEvents === 'none' &&
        !document.getElementById('flash-settings-host')
      );
    }),
  );
  await p.waitForTimeout(400);
  ok('and is gone', await p.evaluate(() => !document.getElementById('flash-settings-closing-host')));
  await b.close();
  console.log(bad ? bad + ' failed' : 'all passed');
  process.exit(bad ? 1 : 0);
})();
