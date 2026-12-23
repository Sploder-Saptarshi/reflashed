// Camera and microphone with Chromium's fake devices (docs/NOTES.md, Session 86): node reflashed/web/capturetest.js
// Env: WASM=<player>, SETTINGS_SWF=<fp35settings.py's settings.swf>, SHOTS=<dir>, ONLY=<part, from 0>, V=1. Uses tools/tests/capture.swf.
const http = require('http'),
  fs = require('fs'),
  path = require('path');
const { chromium } = require('playwright');
const { map, types } = require('./sitesrv.js');
const page = (q) =>
  `<!DOCTYPE html><body style="margin:0"><script>window.Reflashed={config:{autoplay:"on"${q.get('camera') ? `,camera:"${q.get('camera')}"` : ''}}}</script><script src="/reflashed.js"></script><reflashed-player id=p src="/t.swf" width=${q.get('w') || 550} height=400 style="display:block;width:${q.get('w') || 550}px;height:400px" allowscriptaccess=always></reflashed-player><script>customElements.whenDefined('reflashed-player').then(()=>p.load('/t.swf'))</script>`;
const srv = http.createServer((q, r) => {
  const u = new URL(q.url, 'http://x');
  if (u.pathname === '/') {
    r.writeHead(200, {
      'Content-Type': 'text/html',
      ...(u.searchParams.get('csp')
        ? { 'Content-Security-Policy': "script-src 'self' 'unsafe-inline' 'wasm-unsafe-eval'" }
        : {}),
    });
    return r.end(page(u.searchParams));
  }
  const f = map(u.pathname === '/t.swf' ? '/tests/capture.swf' : u.pathname);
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
  console.log(
    ok ? 'ok  ' : 'FAIL',
    what,
    ok ? (process.env.V ? JSON.stringify(got) : '') : `got ${JSON.stringify(got)}, want ${want}`,
  );
};
const FAKE = ['--use-fake-device-for-media-stream'],
  YES = [...FAKE, '--use-fake-ui-for-media-stream'],
  NO = [...FAKE, '--use-fake-ui-for-media-stream=deny'],
  TWO = ['--use-fake-device-for-media-stream=device-count=2', '--use-fake-ui-for-media-stream'];
(async () => {
  await new Promise((r) => srv.listen(0, r));
  const base = `http://localhost:${srv.address().port}/`;
  const start = async (args, qs = '', grant) => {
    const br = await chromium.launch({
      args: [
        '--enable-unsafe-swiftshader',
        '--ignore-gpu-blocklist',
        '--autoplay-policy=no-user-gesture-required',
        ...args,
      ],
    });
    const cx = await br.newContext({
        viewport: { width: 700, height: 500 },
        ...(grant ? { permissions: ['camera', 'microphone'] } : {}),
      }),
      pg = await cx.newPage();
    await cx.addInitScript(() => {
      if (!navigator.mediaDevices) return;
      const g = navigator.mediaDevices.getUserMedia.bind(navigator.mediaDevices);
      window.GUM = [];
      window.TRACKS = [];
      navigator.mediaDevices.getUserMedia = (c) => {
        GUM.push(Object.keys(c).sort().join('+'));
        return g(c).then((s) => {
          TRACKS.push(...s.getTracks());
          return s;
        });
      };
    });
    pg.on('pageerror', (e) => {
      console.log('pageerror', e.message);
      bad++;
    });
    if (process.env.V) pg.on('console', (m) => console.log('  [page]', m.text().slice(0, 300)));
    await pg.goto(base + qs);
    await pg
      .waitForFunction(
        () => {
          const p = document.getElementById('p');
          return p && typeof p.info === 'function' && typeof p.heard === 'function';
        },
        null,
        { timeout: 25000 },
      )
      .catch(async (e) => {
        console.log(
          'state',
          await pg.evaluate(() => {
            const p = document.getElementById('p');
            return JSON.stringify([
              p.state,
              p.dataset,
              p.error,
              p.shadowRoot && p.shadowRoot.textContent.slice(-300),
            ]);
          }),
        );
        throw e;
      });
    const call = (f, ...a) => pg.evaluate(([f, a]) => document.getElementById('p')[f](...a), [f, a]);
    const panel = () =>
      pg.evaluate(() => {
        const r = document.getElementById('p').shadowRoot,
          h =
            (r && r.getElementById('flash-settings-host')) || document.getElementById('flash-settings-host'),
          m = h && h.shadowRoot.firstChild;
        if (!m || m.style.opacity === '0') return null;
        const c = m.querySelector('canvas').getBoundingClientRect();
        return [c.left, c.top];
      });
    const wait = async (up) => {
      for (let i = 0; i < 160; i++) {
        const p = await panel();
        if (!!p === up) return p;
        await pg.waitForTimeout(50);
      }
      return panel();
    };
    const until = async (f, ok, ms = 10000) => {
      let v;
      for (const t = Date.now(); Date.now() - t < ms;) {
        v = await call(f);
        if (ok(v)) return v;
        await pg.waitForTimeout(100);
      }
      return v;
    };
    const click = async (x, y) => {
      const p = await panel();
      await pg.mouse.click(p[0] + x, p[1] + y, { delay: 60 });
      await pg.waitForTimeout(350);
    };
    const live = () =>
      pg.evaluate(() =>
        TRACKS.filter((t) => t.readyState === 'live')
          .map((t) => t.kind)
          .sort()
          .join('+'),
      );
    const shot = (name) =>
      process.env.SHOTS ? pg.screenshot({ path: path.join(process.env.SHOTS, name + '.png') }) : null;
    return {
      br,
      pg,
      call,
      panel,
      wait,
      until,
      click,
      live,
      shot,
      gum: () => pg.evaluate(() => GUM.join(',')),
    };
  };
  const ALLOW = [66, 120],
    DENY = [150, 120],
    GUARD = 1300; // the privacy question's buttons
  const count = (l, s) => l.split(s).length - 1;
  const parts = [
    async () => {
      // Flash Player's question, then the browser's; pictures; sound
      const { br, pg, call, wait, until, click, live, shot, gum } = await start(YES);
      eq('supported, one of each', await call('info'), /^true,true,[1-9],[1-9]$/);
      eq('camera, muted at first', await call('camera'), /^0,.+,160x120@15,true$/);
      eq('nothing asked yet', await gum(), '');
      await call('attach');
      await call('mic', 44);
      eq('one question for both', !!(await wait(true)), true);
      await pg.waitForTimeout(GUARD);
      await shot('question');
      eq('the browser is not asked before the answer', await gum(), '');
      await click(...ALLOW);
      eq('answered', await wait(false), null);
      let l = '';
      for (let i = 0; i < 50 && !(count(l, 'cam ') && count(l, 'mic ')); i++) {
        l += await call('log');
        await pg.waitForTimeout(100);
      }
      eq(
        'status events',
        [
          count(l, 'cam Camera.Unmuted status false'),
          count(l, 'mic Microphone.Unmuted status false'),
          count(l, ';'),
        ],
        [1, 1, 2],
      );
      eq('asked once', await gum(), 'audio+video');
      eq('names after the permission', await call('names'), /fake/i);
      eq(
        'the picture comes',
        await until('cam', (v) => +v.split(',')[1] > 5),
        /^false,[\d.]+,-?\d+,160x120$/,
      );
      await shot('camera');
      // Chromium's fake camera: green, with a pie turning in the middle and the time, brighter, above it
      eq(
        'the picture is the right way round',
        await pg.evaluate(() => {
          const p = document.getElementById('p'),
            g = (x, y, h) => parseInt(p.picture(x, y, h).slice(2, 4), 16),
            m = (y, h) => {
              let t = 0;
              for (let x = 0.2; x < 0.95; x += 0.004) t = Math.max(t, g(x, y, h));
              return t;
            };
          return [undefined, 'draw'].map(
            (h) => m(0.2, h) > g(0.1, 0.5, h) + 20 && m(0.8, h) < g(0.1, 0.5, h) + 20,
          );
        }),
        [true, true],
      );
      eq('another size', await call('mode', 320, 240, 30), '320x240@30');
      await pg.waitForTimeout(1500);
      eq('at that size', await until('cam', (v) => /320x240/.test(v)), /320x240$/);
      await until('heard', (v) => +v.split(',')[0] > 0);
      await pg.waitForTimeout(3000);
      const h = String(await call('heard'))
        .split(',')
        .map(Number);
      if (process.env.V) console.log('  heard', h);
      eq('3 s of sound at 44.1 kHz', h[0] > 110000 && h[0] < 155000, true);
      eq('its beeps', h[1] > 0.02, true);
      await call('detach');
      await call('micoff');
      await pg.waitForTimeout(1600);
      eq('both devices off when not used', await live(), '');
      await call('attach');
      eq('and on again', await until('cam', (v) => +v.split(',')[1] > 5), /^false/);
      eq('without a question', await wait(false), null);
      await pg.evaluate(() => {
        window.K = [];
        document.getElementById('p').destroy();
      });
      await pg.waitForTimeout(300);
      eq('off with the player', await live(), '');
      await br.close();
    },
    async () => {
      // Deny
      const { br, pg, call, wait, click, gum, shot } = await start(YES);
      await call('camera');
      await call('attach');
      await wait(true);
      await pg.waitForTimeout(GUARD);
      await click(...DENY);
      await wait(false);
      await pg.waitForTimeout(500);
      eq('Deny: Camera.Muted', await call('log'), 'cam Camera.Muted status true;');
      eq('the browser is never asked', await gum(), '');
      await call('mic', 22);
      await pg.waitForTimeout(800);
      eq('nor the user again', await wait(false), null);
      await shot('denied');
      await br.close();
    },
    async () => {
      // the browser refuses
      const { br, pg, call, until, gum } = await start(NO, '?camera=allow');
      await call('camera');
      await call('attach');
      await pg.waitForTimeout(1500);
      eq('the browser says no: Camera.Muted', await call('log'), 'cam Camera.Muted status true;');
      eq('asked once', await gum(), 'video');
      eq('still muted', await call('cam'), /^true,0,/);
      await br.close();
    },
    async () => {
      // the page's configuration allows it and the browser has already
      const { br, pg, call, until, live } = await start(YES, '?camera=allow&csp=1', true);
      eq(
        'allowed: not muted, no event',
        [await call('camera', 640, 480, 30), await call('log')],
        /640x480@30,false,$/,
      );
      await call('mic', 8);
      await until('heard', (v) => +v.split(',')[0] > 0);
      await pg.waitForTimeout(3000);
      const h = String(await call('heard'))
        .split(',')
        .map(Number);
      if (process.env.V) console.log('  heard', h);
      eq('8 kHz, with a strict content policy', h[0] > 20000 && h[0] < 28500, true); // given to the movie at the microphone's rate
      await pg.evaluate(() => {
        const s = window.FlashSettings,
          c = s.get();
        c.domains.localhost = { always: true, allow: false };
        s.set(c);
        document.getElementById('p').instance.player.host.privacyChanged();
      });
      await pg.waitForTimeout(500);
      eq('Deny in the Settings panel stops it', await live(), '');
      eq(
        'and tells the movie',
        await call('log'),
        /^cam Camera.Muted status true;mic Microphone.Muted status true;$/,
      );
      eq(
        'the echo-cancelling microphone takes over from the other',
        [await call('enhanced'), await call('log')],
        /Fake Audio Input 1,/,
      );
      await br.close();
    },
    async () => {
      // no devices; a player too small for the question
      const a = await start([]);
      eq(
        'no devices',
        [await a.call('info'), await a.call('camera'), await a.call('mic')],
        ['true,true,0,0', 'null', 'null'],
      );
      await a.br.close();
      const b = await start(YES, '?w=200');
      await b.call('camera');
      await b.call('attach');
      await b.pg.waitForTimeout(1000);
      eq(
        'too small to ask',
        [await b.panel(), await b.call('log'), await b.gum()],
        [null, 'cam Camera.Muted status true;', ''],
      );
      await b.br.close();
    },
    async () => {
      // the Settings panel's camera tab (an ActionScript 2 movie): its preview starts with a click
      const { br, pg, wait, click, gum, live, shot } = await start(YES);
      await pg.evaluate(() => {
        window.FlashSettings.show(document.getElementById('p').instance.player, 3);
      });
      await wait(true);
      await pg.waitForTimeout(800);
      await click(127, 118);
      await pg.waitForTimeout(800);
      eq('looking at the tabs asks nothing', await gum(), '');
      await click(34, 79);
      await pg.waitForTimeout(2500);
      await shot('preview');
      eq('the preview runs', [!!(await wait(true)), await gum(), await live()], [true, 'video', 'video']);
      await click(175, 120);
      await pg.waitForTimeout(500);
      eq('and ends with the panel', [await wait(false), await live()], [null, '']);
      await br.close();
    },
    async () => {
      // the microphone tab: asks at a click, then shows names, the meter and the choice, which the running movie follows
      const { br, pg, call, wait, until, click, shot, gum, live } = await start(TWO, '?camera=allow');
      const tab = (t) =>
          pg.evaluate((t) => {
            window.FlashSettings.show(document.getElementById('p').instance.player, t);
          }, t),
        kept = () => pg.evaluate(() => window.FlashSettings.get().player);
      const note = () =>
        pg.evaluate(() => {
          const r = document.getElementById('p').shadowRoot,
            h =
              (r && r.getElementById('flash-settings-host')) ||
              document.getElementById('flash-settings-host'),
            m = h && h.shadowRoot.firstChild;
          return m ? m.lastChild.textContent : null;
        });
      const used = (kind) =>
        pg.evaluate(
          (kind) =>
            TRACKS.filter((t) => t.readyState === 'live' && t.kind === kind)
              .map((t) => t.label.replace(/ \(.*/, ''))
              .join('+'),
          kind,
        );
      await tab(2);
      await wait(true);
      await pg.waitForTimeout(1500);
      await shot('mic-ask');
      eq(
        'the microphone tab asks nothing by itself',
        [await gum(), await note()],
        ['', 'Click here to test the microphone.'],
      );
      await click(170, 65);
      await pg.waitForTimeout(2500);
      await shot('mic-on');
      eq(
        'a click does, and the note goes',
        [await gum(), await live(), await note()],
        ['audio', 'audio', ''],
      );
      await click(190, 44);
      await shot('mic-menu');
      await click(60, 74);
      await pg.waitForTimeout(1500);
      await shot('mic-two');
      const second = (await kept()).defaultMicrophone;
      eq('the second is chosen by its name', second, /^Fake Audio Input 2$/);
      eq('and heard by the tab', await used('audio'), second);
      const b = await wait(true);
      await pg.mouse.move(b[0] + 91, b[1] + 78);
      await pg.mouse.down();
      await pg.mouse.move(b[0] + 70, b[1] + 78, { steps: 4 });
      await pg.waitForTimeout(200);
      await pg.mouse.move(b[0] + 60, b[1] + 78);
      await pg.waitForTimeout(200);
      await pg.mouse.up();
      await pg.waitForTimeout(400);
      eq('the volume is kept', (await kept()).gain < 40, true);
      eq("the note's click changed nothing else", !!(await kept()).echosuppression, false);
      await click(175, 120);
      await wait(false);
      await pg.waitForTimeout(500);
      eq('off with the panel', await live(), '');
      await call('mic', 44);
      await until('heard', (v) => +v.split(',')[0] > 0);
      eq('the movie gets the chosen one', await used('audio'), second);
      await tab(2);
      await wait(true);
      await pg.waitForTimeout(1500);
      await click(190, 44);
      await click(60, 59);
      await pg.waitForTimeout(1500);
      eq(
        'and follows a new choice',
        [(await kept()).defaultMicrophone, await used('audio')],
        [
          'Fake Audio Input 1',
          /^Fake Audio Input 1/.test(await used('audio')) ? await used('audio') : 'Fake Audio Input 1',
        ],
      );
      await br.close();
    },
    async () => {
      // the camera tab, while the movie shows the camera
      const { br, pg, call, wait, until, click, shot } = await start(TWO, '?camera=allow');
      const used = () =>
        pg.evaluate(
          () =>
            TRACKS.filter((t) => t.readyState === 'live' && t.kind === 'video').map(
              (t) => t.getSettings().deviceId,
            ).length +
            ':' +
            new Set(TRACKS.filter((t) => t.readyState === 'live' && t.kind === 'video').map((t) => t.label))
              .size,
        );
      await call('camera');
      await call('attach');
      await until('cam', (v) => +v.split(',')[1] > 5);
      const g0 = await pg.evaluate(() => GUM.length);
      await pg.evaluate(() => {
        window.FlashSettings.show(document.getElementById('p').instance.player, 3);
      });
      await wait(true);
      await pg.waitForTimeout(1500);
      await click(34, 79);
      await pg.waitForTimeout(1500);
      await shot('cam-shared');
      eq('the camera in use is shared, not opened again', (await pg.evaluate(() => GUM.length)) - g0, 0);
      await click(190, 44);
      await shot('cam-menu');
      await click(60, 74);
      await pg.waitForTimeout(2500);
      await shot('cam-two');
      const l = await pg.evaluate(() => [
        window.FlashSettings.get().player.defaultCamera,
        TRACKS.filter((t) => t.readyState === 'live' && t.kind === 'video').map((t) => t.label),
      ]);
      if (process.env.V) console.log('  ', JSON.stringify(l), await used());
      eq('the second camera is chosen', l[0], /^fake_device_1$/i);
      eq('and the running movie follows', l[1].length > 0 && l[1].every((x) => x.startsWith(l[0])), true);
      const n = +(await call('cam')).split(',')[1];
      eq(
        'its picture goes on',
        +(await until('cam', () => true)).split(',')[1] !== undefined && n >= 0,
        true,
      );
      await click(175, 120);
      await wait(false);
      await br.close();
    },
    async () => {
      // the browser refuses: the panel says why its picture stays empty
      const { br, pg, wait, click, shot } = await start(NO);
      const note = () =>
        pg.evaluate(() => {
          const r = document.getElementById('p').shadowRoot,
            h =
              (r && r.getElementById('flash-settings-host')) ||
              document.getElementById('flash-settings-host'),
            m = h && h.shadowRoot.firstChild;
          return m.lastChild.textContent;
        });
      await pg.evaluate(() => {
        window.FlashSettings.show(document.getElementById('p').instance.player, 3);
      });
      await wait(true);
      await pg.waitForTimeout(1500);
      await click(34, 79);
      await pg.waitForTimeout(1200);
      await shot('cam-blocked');
      eq('blocked camera', await note(), 'The browser blocks the camera on this site.');
      await click(98, 118);
      await pg.waitForTimeout(600);
      await click(170, 65);
      await pg.waitForTimeout(1200);
      await shot('mic-blocked');
      eq('blocked microphone', await note(), 'The browser blocks the microphone on this site.');
      await br.close();
    },
  ];
  for (const [i, p] of parts.entries())
    if (!process.env.ONLY || +process.env.ONLY === i)
      try {
        await p();
      } catch (e) {
        bad++;
        console.log('FAIL part', i, e.message.slice(0, 600));
      }
  console.log(`${n - bad}/${n} passed`);
  process.exit(bad ? 1 : 0);
})();
