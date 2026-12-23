// The Settings panel against what Flash Player does (docs/NOTES.md, Session 82): node reflashed/web/settingstest.js
// Env: WASM=<player>, SETTINGS_SWF=<fp35settings.py's settings.swf>, SHOTS=<dir> (a screenshot per tab). Uses tools/tests/settings.swf.
const http = require('http'),
  fs = require('fs'),
  path = require('path');
const { chromium } = require('playwright');
const { map, types } = require('./sitesrv.js');
const page = (w, h) =>
  `<!DOCTYPE html><body style="margin:0"><script>window.Reflashed={config:{autoplay:"on"}}</script><script src="/reflashed.js"></script><reflashed-player id=p src="/t.swf" width=${w} height=${h} style="display:block;width:${w}px;height:${h}px" allowscriptaccess=always></reflashed-player><script>customElements.whenDefined('reflashed-player').then(()=>p.load&&p.load('/t.swf'))</script>`;
const srv = http.createServer((q, r) => {
  const u = new URL(q.url, 'http://x'),
    m = u.pathname === '/' && page(+u.searchParams.get('w') || 550, +u.searchParams.get('h') || 400);
  if (m) {
    r.writeHead(200, { 'Content-Type': 'text/html' });
    return r.end(m);
  }
  const f = map(u.pathname === '/t.swf' ? '/tests/settings.swf' : u.pathname);
  fs.readFile(f || '/nonexistent', (e, d) => {
    r.writeHead(e ? 404 : 200, {
      'Content-Type': types[path.extname(f || '')] || 'application/octet-stream',
    });
    r.end(e ? '' : d);
  });
});
let bad = 0,
  n = 0;
const eq = (what, got, want) => {
  n++;
  const ok = want instanceof RegExp ? want.test(String(got)) : JSON.stringify(got) === JSON.stringify(want);
  if (!ok) bad++;
  console.log(ok ? 'ok  ' : 'FAIL', what, ok ? '' : `got ${JSON.stringify(got)}, want ${want}`);
};
(async () => {
  await new Promise((r) => srv.listen(0, r));
  const base = `http://localhost:${srv.address().port}/`;
  const br = await chromium.launch({ args: ['--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
  const start = async (qs = '', setup) => {
    const cx = await br.newContext({ viewport: { width: 700, height: 500 } }),
      pg = await cx.newPage();
    if (setup) await cx.addInitScript(setup);
    pg.on('pageerror', (e) => {
      console.log('pageerror', e.message);
      bad++;
    });
    await pg.goto(base + qs);
    await pg.waitForFunction(
      () => {
        const p = document.getElementById('p');
        return p && typeof p.show === 'function' && typeof p.mic === 'function';
      },
      null,
      { timeout: 25000 },
    );
    const call = (f, ...a) => pg.evaluate(([f, a]) => document.getElementById('p')[f](...a), [f, a]);
    const panel = () =>
      pg.evaluate(() => {
        const r = document.getElementById('p').shadowRoot,
          h =
            (r && r.getElementById('flash-settings-host')) || document.getElementById('flash-settings-host'),
          m = h && h.shadowRoot.firstChild;
        if (!m || m.style.opacity === '0') return null;
        const c = m.querySelector('canvas').getBoundingClientRect();
        return [c.x, c.y];
      });
    const wait = async (up) => {
      for (let i = 0; i < 100; i++) {
        const p = await panel();
        if (!!p === up) return p;
        await pg.waitForTimeout(50);
      }
      return panel();
    };
    const store = () => pg.evaluate(() => window.FlashSettings.get());
    const click = async (x, y) => {
      const p = await panel();
      await pg.mouse.click(p[0] + x, p[1] + y, { delay: 60 });
      await pg.waitForTimeout(350);
    };
    return { cx, pg, call, panel, wait, store, click };
  };
  const TABS = { display: 19, privacy: 46, storage: 73, mic: 100, cam: 127 },
    TY = 118,
    CLOSE = [175, 120],
    ALLOW = [14, 80],
    DENY = [120, 80],
    LDENY = [120, 91],
    REMEMBER = [15, 95],
    RALLOW = [83, 120],
    RDENY = [168, 120]; // the last two: the request's buttons
  const GUARD = 1300; // Allow and Deny only work once the movie has seen itself visible for a second (its visibleChecker)
  const parts = [
    async () => {
      // showSettings, tabs, input, privacy
      const { pg, call, panel, wait, store, click } = await start();
      eq('no microphone: null', await call('mic'), 'null');
      eq('showSettings(bad)', await call('show', 'nonsense'), /Error #2008|ok/);
      eq('showSettings(privacy)', await call('show', 'privacy'), 'ok');
      eq('centred at whole pixels', await wait(true), [167, 131]);
      eq('panel kept', (await store()).player.panel, 0);
      await call('take');
      await pg.mouse.click(20, 20);
      await pg.keyboard.press('Escape');
      await pg.keyboard.press('a');
      await pg.waitForTimeout(200);
      eq('modal: the movie gets no input', await call('take'), '');
      eq('outside click and Escape keep it open', !!(await panel()), true);
      eq('privacy starts as ask', await pg.evaluate(() => window.FlashSettings.privacy()), 'ask');
      await pg.waitForTimeout(GUARD);
      await click(...ALLOW);
      eq('Allow: for this session', await pg.evaluate(() => window.FlashSettings.privacy()), 'allow');
      await click(...REMEMBER);
      let d = (await store()).domains.localhost;
      eq('Remember', [d.always, d.allow], [true, true]);
      await click(...DENY);
      eq('Deny', await pg.evaluate(() => window.FlashSettings.privacy()), 'deny');
      let i = 0;
      for (const [t, x] of Object.entries(TABS)) {
        await click(x, TY);
        if (process.env.SHOTS) await pg.screenshot({ path: path.join(process.env.SHOTS, t + '.png') });
        eq('tab ' + t, (await store()).player.panel, [4, 0, 1, 2, 3][i++]);
      }
      await click(...CLOSE);
      eq('Close', await wait(false), null);
      await pg.mouse.click(20, 20);
      await pg.waitForTimeout(200);
      eq('the movie has input again', await call('take'), /down/);
      await call('show', 'default');
      await wait(true);
      eq('default: the tab last shown', (await store()).player.panel, 3);
      await pg
        .evaluate(() => {
          const p = document.getElementById('p');
          (p.stop || p.destroy || p.unload).call(p);
        })
        .catch(() => {});
    },
    async () => {
      // local storage: request, deny, purge
      const { pg, call, wait, store, click } = await start();
      eq('100 KB by default: small flush', await call('write', 'a', 5000), 'flushed');
      eq('over it: pending', await call('write', 'b', 200000), 'pending');
      await wait(true);
      await pg.waitForTimeout(GUARD);
      if (process.env.SHOTS) await pg.screenshot({ path: path.join(process.env.SHOTS, 'request.png') });
      await click(...RDENY);
      await wait(false);
      eq('request denied', await call('take'), /SharedObject.Flush.Failed/);
      eq('limit unchanged', ((await store()).domains.localhost || {}).klimit, 100);
      eq('asks again', await call('write', 'c', 200000), 'pending');
      await wait(true);
      await pg.waitForTimeout(GUARD);
      await click(...RALLOW);
      await wait(false);
      eq('request allowed', await call('take'), /SharedObject.Flush.Success/);
      eq('no limit from then on', (await store()).domains.localhost.klimit, -2);
      eq('flushes without asking', await call('write', 'd', 300000), 'flushed');
      await call('show', 'localStorage');
      await wait(true);
      await click(...LDENY);
      eq(
        'click-jacking guard: Deny does nothing in the first second',
        (await store()).domains.localhost.klimit,
        -2,
      );
      await pg.waitForTimeout(GUARD);
      await click(...LDENY);
      eq('Deny in the panel', (await store()).domains.localhost.klimit, -1);
      await click(...CLOSE);
      await wait(false);
      eq('stored data deleted', await pg.evaluate(() => window.FlashSettings.used('localhost')[1]), 0);
      eq('denied: flush fails, no request', await call('write', 'e', 100), /Error #2130/);
    },
    async () => {
      // too small for the panel; old settings
      const { pg, call, panel, store } = await start('?w=200&h=130', () => {
        if (!localStorage.getItem('x')) {
          localStorage.setItem('x', 1);
        }
      });
      await call('show', 'privacy');
      await pg.waitForTimeout(800);
      eq('smaller than the panel: nothing opens', await panel(), null);
      eq('and a request is refused', await call('write', 'b', 200000), /pending|Error #2130/);
      await pg.waitForTimeout(500);
      eq('refused', await call('take'), /Failed|^$/);
      eq('no limit change', ((await store()).domains.localhost || {}).klimit, undefined);
    },
  ];
  await Promise.all(
    parts.map((f) =>
      f().catch((e) => {
        bad++;
        console.log('FAIL', e.message.split('\n')[0]);
      }),
    ),
  );
  console.log(`${n - bad}/${n}`);
  await br.close();
  srv.close();
  process.exit(bad ? 1 : 0);
})();
