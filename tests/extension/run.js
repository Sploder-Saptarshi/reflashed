// The browser extension in Chromium: node tools/tests/extension/run.js <unpacked chrome dir> [RUFFLE=<dir with ruffle.js>] [SHOTS=<dir>]
const fs = require('fs'),
  path = require('path'),
  os = require('os');
const { chromium } = require('playwright');
const EXT = path.resolve(process.argv[2] || 'build/extension/chrome'),
  RUF = process.env.RUFFLE_JS,
  SHOTS = process.env.SHOTS;
let bad = 0;
const check = (n, ok, more) => {
  if (!ok) bad++;
  console.log((ok ? 'ok   ' : 'FAIL ') + n + (more === undefined ? '' : ' ' + JSON.stringify(more)));
};
(async () => {
  const site = await require('./pages.js').start(RUF),
    base = site.base;
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'fwx-'));
  const c = await chromium.launchPersistentContext(dir, {
    channel: 'chromium',
    headless: true,
    viewport: { width: 900, height: 640 },
    args: [
      '--no-sandbox',
      '--use-gl=angle',
      '--use-angle=swiftshader',
      '--enable-unsafe-swiftshader',
      '--autoplay-policy=no-user-gesture-required',
      `--disable-extensions-except=${EXT}`,
      `--load-extension=${EXT}`,
    ],
  });
  const sw = c.serviceWorkers()[0] || (await c.waitForEvent('serviceworker')),
    id = new URL(sw.url()).host;
  await new Promise((ok) => setTimeout(ok, 1500));
  const open = async (u) => {
    const p = await c.newPage();
    p.on('console', (m) => {
      if (process.env.V) console.log('   [page]', m.text().slice(0, 300));
    });
    p.on('pageerror', (e) => console.log('   [error]', e.message.slice(0, 300)));
    await p.goto(u);
    return p;
  };
  const runs = (p) =>
    p
      .waitForFunction(
        () => {
          const m = document.getElementById('m');
          return m && (m.state === 'running' || m.state === 'error');
        },
        null,
        { timeout: 60000 },
      )
      .then(
        () =>
          p.evaluate(
            () =>
              document.getElementById('m').state +
              (document.getElementById('m').ov.matches('[hidden],.out')
                ? ''
                : ' ' + document.getElementById('m').ov.textContent),
          ),
        () => 'timeout',
      );
  const only = process.env.ONLY ? process.env.ONLY.split(',') : null,
    want = (n) => !only || only.includes(n);
  let p, s;
  if (want('plain')) {
    p = await open(base + '/plain');
    s = await runs(p);
    check('an <embed> plays', s === 'running', s);
    check('scripts see Flash', /32/.test(await p.evaluate(() => window.saw || '')));
    await p.waitForTimeout(500);
    check('TotalFrames', (await p.evaluate(() => document.getElementById('m').TotalFrames())) > 0);
    if (SHOTS) await p.screenshot({ path: SHOTS + '/plain.png' });
    await p.close();
  }
  if (want('csp')) {
    p = await open(base + '/csp');
    s = await runs(p);
    check('strict Content-Security-Policy', s === 'running', s);
    await p.waitForTimeout(3000);
    check(
      'its JIT works',
      (await p.evaluate(() => {
        const h = document.getElementById('m').instance;
        return h ? h.player.error : 'none';
      })) === null,
    );
    if (SHOTS) await p.screenshot({ path: SHOTS + '/csp.png' });
    await p.close();
  }
  if (want('cross')) {
    p = await open(base + '/cross');
    s = await runs(p);
    check('a movie from another site, no CORS headers', s === 'running', s);
    await p.close();
  }
  if (want('late')) {
    p = await open(base + '/late');
    s = await runs(p);
    check('added by a script later', s === 'running', s);
    await p.close();
  }
  // in a browser that wants a click before sound: a hidden movie for scripts starts, the visible one waits
  if (want('helper')) {
    p = await c.newPage();
    await p.addInitScript(() => {
      Object.defineProperty(navigator, 'userActivation', { value: null });
      Object.defineProperty(navigator, 'getAutoplayPolicy', { value: () => 'disallowed' });
    });
    await p.goto(base + '/helper');
    s = await runs(p);
    await p.waitForTimeout(1500);
    check('a hidden helper movie needs no click', s === 'running', s);
    s = await p.evaluate(() => document.getElementById('n').state);
    check('a visible one does', s === 'ready', s);
    await p.close();
  }
  if (RUF && want('ruffle')) {
    p = await open(base + '/ruffle');
    s = await runs(p);
    check(
      "the site's own Ruffle stands back",
      s === 'running' &&
        (await p.evaluate(() =>
          ((l) => l.length === 1 && !!l[0].ov)([
            ...document.querySelectorAll('reflashed-player,ruffle-embed,ruffle-object,ruffle-player'),
          ]),
        )),
      s,
    );
    await p.close();
  }
  if (RUF && want('ruffleapi')) {
    p = await open(base + '/ruffleapi');
    s = await runs(p);
    check(
      "Ruffle's JavaScript API",
      s === 'running' &&
        (await p.evaluate(
          () =>
            !!document.getElementById('m').ov && document.getElementById('m').localName === 'ruffle-player',
        )),
      s,
    );
    await p.close();
  }
  if (want('ruffleopt')) {
    p = await c.newPage();
    p.on('pageerror', (e) => console.log('   [error]', e.message.slice(0, 300)));
    await p.addInitScript(() => {
      window.pad = false;
      navigator.getGamepads = () => [
        null,
        { buttons: Array.from({ length: 16 }, (_, i) => ({ pressed: i === 0 && window.pad })) },
      ];
    });
    await p.goto(base + '/ruffleopt');
    for (const id of ['m', 'n', 'o'])
      await p
        .waitForFunction(
          (i) => {
            const m = document.getElementById(i);
            return m && m.state === 'running' && typeof m.look === 'function';
          },
          id,
          { timeout: 60000 },
        )
        .catch(() => check(id + ' runs', false));
    await p.waitForTimeout(1500);
    const look = (id) =>
        p.evaluate((i) => document.getElementById(i).ruffle().callExternalInterface('look'), id),
      bars = (id) =>
        p.evaluate(
          (i) =>
            [...document.getElementById(i).shadowRoot.querySelectorAll('.bar')]
              .map((b) => [b.offsetWidth, b.offsetHeight].join('x'))
              .join(' '),
          id,
        );
    const px = async (id, x) => {
      const b = await p.locator('#' + id).screenshot();
      return p.evaluate(
        async ([u, x]) => {
          const i = new Image();
          i.src = u;
          await i.decode();
          const v = document.createElement('canvas');
          v.width = i.width;
          v.height = i.height;
          const g = v.getContext('2d');
          g.drawImage(i, 0, 0);
          return [...g.getImageData(x, 50, 1, 1).data]
            .slice(0, 3)
            .map((n) => Math.round(n / 85))
            .join('');
        },
        ['data:image/png;base64,' + b.toString('base64'), x],
      );
    };
    s = [await look('m'), await px('m', 80), await px('m', 30), await bars('m')];
    check(
      'forceScale keeps the scale the page gives; letterbox',
      s.slice(1).join() === '030,000,50x100 50x100' && s[0][8] === '1 & 2',
      s,
    );
    s = [await look('n'), await px('n', 80), await px('n', 95), await bars('n')];
    check(
      "without them the movie's own noScale stays, and shows what is outside",
      s.slice(1).join() === '300,003,' && s[0][0] === 'noScale',
      s,
    );
    const o = await look('o');
    check('fontSources and defaultFonts', o[9] === '72' && /^2[67]$/.test((await look('n'))[9]), o[9]);
    check('urlRewriteRules, playerVersion, text parameters', /9,0,0,0$/.test(o[2]) && o[0] === 'showAll', o);
    await p.waitForTimeout(2000);
    const o2 = await look('o'),
      fps = ((o2[4] - o[4]) / (o2[5] - o[5])) * 1000,
      n2 = await look('n');
    check('frameRate', fps > 26 && (n2[4] / n2[5]) * 1000 < 24, fps);
    check('letterbox from the config', (await bars('o')) === '50x100 50x100');
    await p.bringToFront();
    await p.evaluate(() => {
      window.pad = true;
    });
    await p.waitForTimeout(500);
    await p.evaluate(() => {
      window.pad = false;
    });
    await p.waitForTimeout(500);
    s = (await look('o'))[3];
    check('gamepadButtonMapping', s === '+32-32', s);
    await p.locator('#n').click();
    await p.evaluate(() => {
      const k = (t, x, o) => t.dispatchEvent(new KeyboardEvent(x, { bubbles: true, ...o }));
      k(window, 'keydown', { key: 'ArrowLeft', code: 'ArrowLeft', keyCode: 37 });
      k(document, 'keyup', { key: 'ArrowLeft', code: 'ArrowLeft' });
      k(document.getElementById('m'), 'keydown', { code: 'KeyA', key: 'a' });
      k(document.getElementById('m'), 'keyup', { code: 'KeyA', key: 'a' });
    });
    await p.waitForTimeout(500);
    s = [(await look('n'))[3], (await look('m'))[3]];
    check("keys from the page's own controls", s.join() === '+37-37,+65-65', s);
    s = await p.evaluate(() => {
      const r = document.getElementById('m').ruffle(),
        l = r.loadedConfig,
        M = r.metadata;
      return [
        l.forceScale,
        l.maxExecutionDuration,
        l.wmode,
        M.width,
        M.height,
        M.isActionScript3,
        M.swfVersion,
        r.readyState,
        r.suspended,
      ];
    });
    check('loadedConfig and metadata', s.join() === 'true,15,window,100,50,true,13,2,false', s);
    if (SHOTS) await p.screenshot({ path: SHOTS + '/ruffleopt.png' });
    await p.close();
  }
  // a page that keeps its files in an archive and answers fetch() itself, and asks for the movie's size
  if (want('archive')) {
    p = await open(base + '/archive');
    s = await runs(p);
    check("a movie from the page's own fetch()", s === 'running', s);
    s = await p.evaluate(() => [
      window.done,
      window.meta && meta.width > 0 && meta.height > 0 && meta.numFrames > 0,
      !!RufflePlayer.sources.extension,
    ]);
    check('load() settles, metadata, sources', s.join() === 'true,true,true', s);
    // another movie in the same element, then the element taken out of the page
    s = await p.evaluate(async () => {
      const m = document.getElementById('m'),
        a = m.instance,
        w = (f) =>
          new Promise((ok) => {
            let n = 0;
            const t = setInterval(() => {
              if (f() || ++n > 200) {
                clearInterval(t);
                ok(n <= 200);
              }
            }, 100);
          });
      m.ruffle().load({ url: '/st3dtri60.swf' });
      const x = await w(() => m.instance && m.instance !== a && m.state === 'running');
      m.remove();
      const y = await w(() => !m.instance);
      document.body.append(m);
      return [x, y, await w(() => m.instance && m.state === 'running')];
    });
    check('another movie, removed, put back', s.join() === 'true,true,true', s);
    await p.close();
  }
  if (want('forms')) {
    p = await open(base + '/forms');
    s = await runs(p);
    check('a <ruffle-embed> in the page beside an <embed>', s === 'running', s);
    s = await p.evaluate(() => [
      document.getElementById('v').localName,
      document.getElementById('y').localName,
    ]);
    check('Flash inside <video> and YouTube embeds are left alone', s.join() === 'embed,embed', s);
    await p.close();
  }
  // the page's size wins over the movie's, whenever the page sets it
  if (want('latesize')) {
    p = await c.newPage();
    await p.goto(base + '/latesize');
    await p
      .waitForFunction(
        () =>
          [...'abcdef'].every((i) => {
            const m = document.getElementById(i);
            return m && m.state === 'running';
          }),
        null,
        { timeout: 60000 },
      )
      .catch(() => {});
    await p.waitForTimeout(5000);
    s = await p.evaluate(() =>
      [...'abcdef']
        .map((i) => {
          const m = document.getElementById(i);
          return m.offsetWidth + 'x' + m.offsetHeight;
        })
        .join(' '),
    );
    check("the page's size, set after load()", s === '300x200 260x130 100x50 240x120 180x90 220x160', s);
    await p.close();
  }
  // a movie from the computer: its address is a file's and it is trusted, as in Flash's own player
  if (want('file')) {
    p = await c.newPage();
    await p.goto(`chrome-extension://${id}/player.html`);
    await p.waitForTimeout(500);
    const [fc] = await Promise.all([p.waitForEvent('filechooser'), p.click('#pick')]);
    await fc.setFiles(path.join(__dirname, '../ruffleopt.swf'));
    await p
      .waitForFunction(
        () => {
          const m = document.querySelector('reflashed-player');
          return m && m.state === 'running' && m.instance.player.frames > 5;
        },
        null,
        { timeout: 60000 },
      )
      .catch(() => {});
    const b = await p.locator('reflashed-player').screenshot();
    s = await p.evaluate(
      async (u) => {
        const i = new Image();
        i.src = u;
        await i.decode();
        const v = document.createElement('canvas');
        v.width = i.width;
        v.height = i.height;
        const g = v.getContext('2d');
        g.drawImage(i, 0, 0);
        return [...g.getImageData(i.width >> 1, i.height >> 1, 1, 1).data].join();
      },
      'data:image/png;base64,' + b.toString('base64'),
    );
    check('a file from the computer is trusted', s === '0,255,255,255', s);
    await p.close();
  }
  if (want('address')) {
    p = await c.newPage();
    await p.goto(base + '/pageapi.swf').catch(() => {});
    await p.waitForTimeout(1000);
    check(
      'a .swf address opens in the player',
      p.url().startsWith(`chrome-extension://${id}/player.html#`),
      p.url(),
    );
    const st = await p
      .waitForFunction(
        () =>
          window.Reflashed &&
          Reflashed.players[0] &&
          /running|error/.test(Reflashed.players[0].state) &&
          Reflashed.players[0].state,
        null,
        { timeout: 60000 },
      )
      .then(
        (h) => h.jsonValue(),
        () => 'timeout',
      );
    check('and runs', st === 'running', st);
    await p.waitForTimeout(500);
    if (SHOTS) await p.screenshot({ path: SHOTS + '/player.png' });
    await p.close();
  }
  if (want('off')) {
    await sw.evaluate(() => Settings.setSite('localhost', false));
    await new Promise((ok) => setTimeout(ok, 500));
    p = await open(base + '/plain');
    await p.waitForTimeout(500);
    check(
      'off on a site',
      await p.evaluate(() => !window.Reflashed && document.getElementById('m').localName === 'embed'),
    );
    await p.close();
    await sw.evaluate(() => Settings.setSite('localhost', true));
    await new Promise((ok) => setTimeout(ok, 500));
    p = await open(base + '/plain');
    check('and on again', await p.evaluate(() => !!window.Reflashed));
    await p.close();
  }
  if (want('user')) {
    await sw.evaluate(() => Settings.setOpt('volume', 0.25));
    p = await open(base + '/plain');
    await runs(p);
    check(
      "the visitor's settings reach the player",
      (await p.evaluate(() => document.getElementById('m').volume)) === 0.25,
    );
    await p.close();
    await sw.evaluate(() => Settings.setOpt('volume'));
  }
  if (want('splash')) {
    const seen = async (u) => {
        p = await open(base + u);
        s = await runs(p);
        await p.waitForTimeout(500);
        s = s + ' ' + (await p.evaluate(() => seen.join()));
        await p.close();
        return s;
      },
      set = async (v) => {
        const o = await open(`chrome-extension://${id}/options.html`);
        await o.selectOption('[data-opt=showLoading]', v);
        await o.waitForTimeout(300);
        await o.close();
      };
    s = await seen('/nosplash');
    check("Ruffle's splashScreen: false, nothing until the movie", s === 'running page', s);
    s = await seen('/splash');
    check('the loading screen', /^running (page,)?screen$/.test(s), s);
    await set('false');
    s = await seen('/splash');
    check('hidden by the visitor', s === 'running page', s);
    await set('true');
    s = await seen('/nosplash');
    check('shown by the visitor', /^running (page,)?screen$/.test(s), s);
    await set('');
  }
  if (want('global')) {
    p = await open(base + '/plain');
    await runs(p);
    await p.waitForTimeout(5200);
    const opts = () => c.pages().filter((x) => x.url().endsWith('/options.html')).length;
    await p.evaluate(() => FlashSettings.show(document.getElementById('m').instance.player, 4));
    await p.waitForTimeout(700);
    check('Global Settings: not without a click', opts() === 0);
    await p.locator('#m').click({ button: 'right', position: { x: 60, y: 60 } });
    await p.locator('.win7 [role=menuitem] >> text="Global Settings..."').first().click();
    await p.waitForTimeout(1200);
    check(
      "the menu's opens the extension's page",
      opts() === 1,
      c.pages().map((x) => x.url()),
    );
    await p.close();
  }
  for (const n of ['popup', 'options']) {
    p = await open(`chrome-extension://${id}/${n}.html`);
    await p.setViewportSize(n === 'popup' ? { width: 300, height: 330 } : { width: 900, height: 900 });
    await p.waitForTimeout(300);
    if (SHOTS) await p.screenshot({ path: `${SHOTS}/${n}.png` });
    await p.close();
  }
  await c.close();
  site.close();
  fs.rmSync(dir, { recursive: true, force: true });
  console.log(bad ? bad + ' failed' : 'all passed');
  process.exit(bad ? 1 : 0);
})();
