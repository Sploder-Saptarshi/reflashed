// The extension's package for Chrome 95 to 111 in such a Chrome: CHROME=<chrome> DISPLAY=:77 node tools/tests/extension/oldchrome.js <out>/chrome95 [RUFFLE_JS=<dir with ruffle.js>]
const path = require('path'),
  { launch, sl } = require('./cdp.js'),
  EXT = path.resolve(process.argv[2] || 'build/extension/chrome95'),
  RUF = process.env.RUFFLE_JS;
let bad = 0;
const check = (n, ok, more) => {
  if (!ok) bad++;
  console.log((ok ? 'ok   ' : 'FAIL ') + n + (more === undefined ? '' : ' ' + JSON.stringify(more)));
};
const until = async (f, ms = 30000) => {
  const t = Date.now();
  let v;
  for (;;) {
    try {
      v = await f();
    } catch (e) {
      v = undefined;
    }
    if (v || Date.now() - t > ms) return v;
    await sl(150);
  }
};
(async () => {
  const site = await require('./pages.js').start(RUF),
    base = site.base;
  const c = await launch(process.env.CHROME, [
    '--use-gl=swiftshader',
    '--autoplay-policy=no-user-gesture-required',
    `--disable-extensions-except=${EXT}`,
    `--load-extension=${EXT}`,
  ]);
  const t = await until(
    async () =>
      (await c.targets()).find((x) => x.type === 'background_page' && x.title.startsWith('Reflashed')),
    8000,
  );
  if (!t) {
    console.log(c.err());
    check('the extension loads', false);
    process.exit(1);
  }
  const bg = await c.attach(t),
    id = new URL(t.url).host;
  console.log(await await bg.ev(() => navigator.userAgent.match(/Chrome\/\S+/)[0]));
  await sl(500);
  const state = (p) =>
    until(() =>
      p.ev(() => {
        const m = document.getElementById('m');
        return m && /^(running|error)$/.test(m.state) && m.state;
      }),
    ).then((s) => s || 'timeout');
  const run = async (u) => {
      const p = await c.open(base + u);
      p.state = await state(p);
      return p;
    },
    end = async (p) => {
      if (process.env.V) console.log(p.logs.join('\n'));
      await p.close();
    };
  let p = await run('/plain');
  check('an <embed> plays', p.state === 'running', p.state);
  check('scripts see Flash at once', /32/.test(await p.ev(() => window.saw || '')));
  check('TotalFrames', await until(() => p.ev(() => document.getElementById('m').TotalFrames() > 0), 8000));
  const popup = async () => {
    const q = await c.open(`chrome-extension://${id}/popup.html`);
    for (let i = 0; i < 25; i++) {
      await sl(200);
      if (!/^(Looking|$)/.test(await q.ev(() => document.getElementById('status').textContent))) break;
    }
    await sl(200);
    return q;
  };
  const n = await bg.ev(async (u) => {
    const [tab] = (await chrome.tabs.query({})).filter((x) => x.url === u);
    return chrome.scripting.executeScript({
      target: { tabId: tab.id },
      func: () => window.Reflashed.players.length,
    });
  }, base + '/plain');
  check('the popup can count movies', n[0].result === 1, n);
  await end(p);
  for (const [u, what] of [
    ['/csp', 'strict Content-Security-Policy'],
    ['/cross', 'a movie from another site, no CORS headers'],
    ['/late', 'added by a script later'],
    ...(RUF
      ? [
          ['/ruffle', "the site's own Ruffle stands back"],
          ['/ruffleapi', "Ruffle's JavaScript API"],
        ]
      : []),
  ]) {
    p = await run(u);
    let ok = p.state === 'running';
    if (u === '/csp') {
      // in a frame of the extension's page, as in Firefox: the page's policy holds for the bridge too
      await sl(1500);
      let f;
      const e = await until(async () => {
        const x = (await c.targets()).find((y) => y.url.startsWith(`chrome-extension://${id}/player.html`));
        f = await c.attach(x);
        return f.ev(() => {
          const q = Reflashed.players[0];
          return q && q.state === 'running' && String(q.instance.player.error);
        });
      }, 20000);
      await sl(1500);
      check(
        'it runs there, with its JIT',
        e === 'null' && (await f.ev(() => String(Reflashed.players[0].instance.player.error))) === 'null',
        e,
      );
    }
    if (u.startsWith('/ruffle'))
      ok =
        ok &&
        (await p.ev(() =>
          ((l) => l.length === 1 && !!l[0].ov)([
            ...document.querySelectorAll('reflashed-player,ruffle-embed,ruffle-object,ruffle-player'),
          ]),
        ));
    check(what, ok, p.state);
    await end(p);
  }
  p = await c.open(base + '/pageapi.swf');
  await until(async () => /player\.html/.test(await p.where()), 4000);
  check(
    'a .swf address opens in the player',
    (await p.where()).startsWith(`chrome-extension://${id}/player.html#`),
    await p.where(),
  );
  let s = await until(() =>
    p.ev(() => {
      const q = window.Reflashed && Reflashed.players[0];
      return q && /^(running|error)$/.test(q.state) && q.state;
    }),
  );
  check('and runs', s === 'running', s);
  await end(p);
  await bg.ev(() => Settings.setSite('localhost', false));
  await sl(400);
  p = await c.open(base + '/plain');
  await sl(900);
  check(
    'off on a site',
    await p.ev(() => !window.Reflashed && document.getElementById('m').localName === 'embed'),
  );
  await end(p);
  await bg.ev(() => Settings.setSite('localhost', true));
  await sl(400);
  p = await run('/plain');
  check('and on again', p.state === 'running', p.state);
  await end(p);
  await bg.ev(() => Settings.set({ enabled: false }));
  await sl(400);
  p = await c.open(base + '/plain');
  await sl(900);
  check('off everywhere', await p.ev(() => !window.Reflashed));
  await end(p);
  await bg.ev(() => Settings.set({ enabled: true }));
  await sl(400);
  await bg.ev(() => Settings.setOpt('volume', 0.25));
  p = await run('/plain');
  check(
    "the visitor's settings reach the player",
    (await p.ev(() => document.getElementById('m').volume)) === 0.25,
  );
  await end(p);
  await bg.ev(() => Settings.setOpt('volume'));
  const q = await popup();
  s = await q.ev(() => [
    document.getElementById('status').textContent,
    document.getElementById('on').checked,
    document.getElementById('grant').hidden,
  ]);
  check('the popup', s[0] && !/Looking/.test(s[0]) && s[1] && s[2], s);
  await end(q);
  p = await c.open(`chrome-extension://${id}/options.html`);
  check(
    'the settings page',
    !!(await until(
      () => p.ev(() => document.getElementById('enabled').checked && document.getElementById('grant').hidden),
      5000,
    )),
  );
  await end(p);
  await c.close();
  site.close();
  console.log(bad ? bad + ' failed' : 'all passed');
  process.exit(bad ? 1 : 0);
})();
