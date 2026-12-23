// The browser extension in Firefox (WebDriver BiDi). Headless Firefox may have no WebGL: use Xvfb and DISPLAY. FIREFOX=<firefox binary> [RUFFLE_JS=<dir with ruffle.js>] node tools/tests/extension/firefox.js <unpacked firefox dir>
const { spawn } = require('child_process'),
  fs = require('fs'),
  os = require('os'),
  path = require('path');
const EXT = path.resolve(process.argv[2] || 'build/extension/firefox'),
  RUF = process.env.RUFFLE_JS;
let bad = 0;
const check = (n, ok, more) => {
    if (!ok) bad++;
    console.log((ok ? 'ok   ' : 'FAIL ') + n + (more === undefined ? '' : ' ' + JSON.stringify(more)));
  },
  sleep = (n) => new Promise((ok) => setTimeout(ok, n));
// Firefox 115 (MARIONETTE=1) installs by its older protocol only, and leaves the sites to be allowed by the visitor
const marionette = async (dir) => {
  const s = require('net').connect(28282, '127.0.0.1');
  let b = Buffer.alloc(0),
    id = 0,
    hello;
  const wait = new Map(),
    ready = new Promise((ok, no) => {
      hello = ok;
      s.on('error', no);
    });
  s.on('data', (d) => {
    b = Buffer.concat([b, d]);
    for (;;) {
      const c = b.indexOf(58),
        n = +b.subarray(0, c);
      if (c < 0 || b.length < c + 1 + n) return;
      const m = JSON.parse(b.subarray(c + 1, c + 1 + n));
      b = b.subarray(c + 1 + n);
      if (!Array.isArray(m)) hello();
      else {
        const [ok, no] = wait.get(m[1]);
        if (m[2]) no(new Error(m[2].message));
        else ok(m[3]);
      }
    }
  });
  const cmd = (name, p) =>
    new Promise((ok, no) => {
      const t = JSON.stringify([0, ++id, name, p]);
      wait.set(id, [ok, no]);
      s.write(Buffer.byteLength(t) + ':' + t);
    });
  await ready;
  await cmd('WebDriver:NewSession', {});
  await cmd('Addon:Install', { path: dir, temporary: true });
  await cmd('Marionette:SetContext', { value: 'chrome' });
  const r = await cmd('WebDriver:ExecuteAsyncScript', {
    args: [],
    script: `const done = arguments[arguments.length - 1], id = 'reflashed@reflashed'; (async () => { let P; try { P = ChromeUtils.importESModule('resource://gre/modules/ExtensionPermissions.sys.mjs'); } catch (e) { P = ChromeUtils.import('resource://gre/modules/ExtensionPermissions.jsm'); }
    await P.ExtensionPermissions.add(id, { permissions: [], origins: ['<all_urls>'] }, WebExtensionPolicy.getByID(id).extension); return 'ok'; })().then(done, (e) => done(String(e)));`,
  });
  if (r.value !== 'ok') throw new Error(r.value);
  await cmd('WebDriver:DeleteSession', {});
  s.destroy();
};
(async () => {
  const site = await require('./pages.js').start(RUF),
    dir = fs.mkdtempSync(path.join(os.tmpdir(), 'fwx-'));
  fs.writeFileSync(
    path.join(dir, 'user.js'),
    Object.entries({
      'webgl.force-enabled': true,
      'media.autoplay.default': 0,
      'media.autoplay.blocking_policy': 0,
      'browser.shell.checkDefaultBrowser': false,
      'datareporting.policy.dataSubmissionEnabled': false,
      'app.update.enabled': false,
      'marionette.port': 28282,
    })
      .map(([k, v]) => `user_pref(${JSON.stringify(k)}, ${JSON.stringify(v)});\n`)
      .join(''),
  );
  const ff = spawn(
    process.env.FIREFOX || 'firefox',
    [
      ...(process.env.DISPLAY ? [] : ['--headless']),
      '--no-remote',
      '--profile',
      dir,
      '--remote-debugging-port',
      '0',
      ...(process.env.MARIONETTE ? ['--marionette'] : []),
      'about:blank',
    ],
    {
      stdio: ['ignore', 'ignore', 'pipe'],
      env: { ...process.env, HOME: dir, MOZ_REMOTE_ALLOW_SYSTEM_ACCESS: '1' },
    },
  );
  const ws = await new Promise((ok, no) => {
    let t = '';
    ff.stderr.on('data', (d) => {
      t += d;
      if (process.env.V) process.stderr.write(d);
      const m = /WebDriver BiDi listening on (\S+)/.exec(t);
      if (m) ok(new WebSocket(m[1] + '/session'));
    });
    ff.on('exit', () => no(new Error('Firefox ended: ' + t.slice(-500))));
  });
  await new Promise((ok) => {
    ws.onopen = ok;
  });
  let ids = 0;
  const wait = new Map();
  ws.onmessage = (e) => {
    const m = JSON.parse(e.data);
    if (m.method === 'log.entryAdded' && process.env.V)
      console.log('   [' + m.params.level + ']', (m.params.text || '').slice(0, 300));
    const w = wait.get(m.id);
    if (w) {
      wait.delete(m.id);
      if (m.type === 'error') w[1](new Error(m.error + ': ' + m.message));
      else w[0](m.result);
    }
  };
  const cmd = (method, params = {}) =>
    new Promise((ok, no) => {
      const id = ++ids;
      wait.set(id, [ok, no]);
      ws.send(JSON.stringify({ id, method, params }));
    });
  try {
    if (process.env.MARIONETTE) await marionette(EXT);
    await cmd('session.new', { capabilities: {} });
    await cmd('session.subscribe', { events: ['log.entryAdded'] });
    if (!process.env.MARIONETTE)
      await cmd('webExtension.install', { extensionData: { type: 'path', path: EXT } });
    await sleep(3000);
    const open = async (u) => {
      const { context } = await cmd('browsingContext.create', { type: 'tab' });
      await cmd('browsingContext.navigate', { context, url: u, wait: 'complete' }).catch((e) =>
        console.log('   ' + e.message),
      );
      return context;
    };
    const js = async (context, f) => {
      const r = await cmd('script.evaluate', {
        expression: `JSON.stringify((${f})())`,
        target: { context },
        awaitPromise: true,
      });
      if (r.type === 'exception') throw new Error(r.exceptionDetails.text);
      return r.result.value === undefined ? undefined : JSON.parse(r.result.value);
    };
    const runs = async (c) => {
      let s;
      for (let i = 0; i < 60; i++) {
        s = await js(
          c,
          `() => { const m = document.getElementById('m'); return m ? (m.state || '') + (m.ov && !m.ov.hidden && !m.ov.classList.contains("out") ? ' ' + m.ov.textContent : '') : 'no element'; }`,
        );
        if (/^(running|error)/.test(s)) break;
        await sleep(500);
      }
      return s;
    };
    for (const [p, name] of [
      ['plain', 'an <embed> plays'],
      ['csp', 'strict Content-Security-Policy'],
      ['cross', 'a movie from another site, no CORS headers'],
      ['late', 'added by a script later'],
      ...(RUF
        ? [
            ['ruffle', "the site's own Ruffle stands back"],
            ['ruffleapi', "Ruffle's JavaScript API"],
          ]
        : []),
    ]) {
      if (process.env.ONLY && !process.env.ONLY.split(',').includes(p)) continue;
      const c = await open(site.base + '/' + p),
        s = await runs(c);
      check(
        name,
        s === 'running' &&
          (await js(
            c,
            `() => ((l) => l.length === 1 && !!l[0].ov)([...document.querySelectorAll('reflashed-player,ruffle-embed,ruffle-object,ruffle-player')])`,
          )),
        s,
      );
      if (p === 'csp') {
        const t = await cmd('browsingContext.getTree', { root: c }),
          k = t.contexts[0].children[0];
        check('in a frame of the extension', !!k && /^moz-extension:/.test(k.url));
        if (k) {
          await sleep(6000);
          const r = await cmd('script.evaluate', {
            expression: 'Reflashed.players[0].state + Reflashed.players[0].instance.player.error',
            target: { context: k.context },
            awaitPromise: true,
          }).catch((e) => ({ result: { value: e.message } }));
          check('which plays it', r.result.value === 'runningnull', r.result.value);
        }
      }
      if (process.env.SHOTS)
        fs.writeFileSync(
          `${process.env.SHOTS}/ff-${p}.png`,
          Buffer.from((await cmd('browsingContext.captureScreenshot', { context: c })).data, 'base64'),
        );
      await cmd('browsingContext.close', { context: c });
    }
    if (!process.env.ONLY || /global/.test(process.env.ONLY)) {
      const g = await open(site.base + '/plain');
      await runs(g);
      if (process.env.MARIONETTE) require('child_process').execFileSync('xdotool', ['key', 'alt+9']);
      else await cmd('browsingContext.activate', { context: g });
      await sleep(500);
      const at = await js(
        g,
        `() => { const r = document.getElementById('m').getBoundingClientRect(); return [Math.round(r.left + 60), Math.round(r.top + 60)]; }`,
      );
      // Firefox 115's automation sends no pointer events: a real mouse there (xdotool, on the display)
      const real = async (x, y, button) => {
        const o = await js(g, '() => [mozInnerScreenX, mozInnerScreenY, devicePixelRatio]'),
          X = (...a) => require('child_process').execFileSync('xdotool', a.map(String));
        X('mousemove', Math.round((o[0] + x) * o[2]), Math.round((o[1] + y) * o[2]));
        await sleep(100);
        X('mousedown', button + 1);
        await sleep(80);
        X('mouseup', button + 1);
      };
      const click = process.env.MARIONETTE
        ? real
        : (x, y, button) =>
            cmd('input.performActions', {
              context: g,
              actions: [
                {
                  type: 'pointer',
                  id: 'mouse',
                  parameters: { pointerType: 'mouse' },
                  actions: [
                    { type: 'pointerMove', x, y },
                    { type: 'pointerDown', button },
                    { type: 'pause', duration: 80 },
                    { type: 'pointerUp', button },
                  ],
                },
              ],
            });
      await click(at[0], at[1], 2);
      await sleep(800);
      const it = await js(
        g,
        `() => { const e = [...((document.getElementById('flash-ctxmenu-host') || {}).shadowRoot || document).querySelectorAll('[role=menuitem]')].find((i) => /^Global Settings/.test(i.textContent)); if (!e) return null; const r = e.getBoundingClientRect(); return [Math.round(r.left + 40), Math.round(r.top + 10)]; }`,
      );
      if (it) await click(it[0], it[1], 0);
      await sleep(1500);
      const urls = (await cmd('browsingContext.getTree', {})).contexts.map((x) => x.url);
      check(
        "Global Settings opens the extension's page",
        urls.some((u) => /^(moz-extension:.*options\.html|about:addons)/.test(u)),
        it ? urls : 'no menu',
      );
      await cmd('browsingContext.close', { context: g });
    }
    for (const u of ['nosplash', 'splashcsp'])
      if (!process.env.ONLY || process.env.ONLY.split(',').includes(u)) {
        const c = await open(site.base + '/' + u),
          s = (await runs(c)) + ' ' + (await js(c, '() => seen.join()'));
        check('no loading screen: ' + u, s === 'running page', s);
        if (u === 'splashcsp') {
          const k = (await cmd('browsingContext.getTree', { root: c })).contexts[0].children[0];
          await sleep(3000);
          check(
            'in the frame too',
            !!k &&
              (await js(
                k.context,
                "() => document.getElementById('drop').hidden && Reflashed.players[0].option('showLoading') === false && Reflashed.players[0].state === 'running'",
              )),
          );
        }
        await cmd('browsingContext.close', { context: c });
      }
    if (!process.env.ONLY || /latesize/.test(process.env.ONLY)) {
      const c = await open(site.base + '/latesize');
      await sleep(14000);
      const s = await js(
        c,
        `() => [...'abcdef'].map((i) => { const m = document.getElementById(i); return m.offsetWidth + 'x' + m.offsetHeight; }).join(' ')`,
      );
      check("the page's size, set after load()", s === '300x200 260x130 100x50 240x120 180x90 220x160', s);
      await cmd('browsingContext.close', { context: c });
    }
    const c = await open(site.base + '/pageapi.swf');
    await sleep(1500);
    const t = await cmd('browsingContext.getTree', { root: c });
    check(
      'a .swf address opens in the player',
      /^moz-extension:.*player\.html#/.test(t.contexts[0].url),
      t.contexts[0].url,
    );
  } catch (e) {
    bad++;
    console.log('FAIL ' + e.message);
  }
  ff.removeAllListeners('exit');
  ff.kill();
  site.close();
  ws.close();
  await sleep(1000);
  fs.rmSync(dir, { recursive: true, force: true });
  console.log(bad ? bad + ' failed' : 'all passed');
  process.exit(bad ? 1 : 0);
})();
