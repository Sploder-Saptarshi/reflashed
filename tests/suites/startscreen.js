// The start, loading and error screens in every size, from a slow server: NODE_PATH=$(npm root -g) node tools/tests/startscreen.js [shots dir]
'use strict';
const http = require('http'),
  fs = require('fs'),
  path = require('path'),
  { chromium, firefox } = require('playwright'),
  R = path.join(__dirname, '../..'),
  W = process.env.AIRW || '/home/user/dl/air/w',
  SHOTS = process.argv[2];
const file = (u) =>
  u === '/reflashed.js'
    ? 'web/reflashed.js'
    : u.startsWith('/js/air/')
      ? 'reflashed/web/' + u.slice(8)
      : u.startsWith('/js/')
        ? 'web/' + u.slice(4)
        : u === '/assets/air_player.wasm'
          ? process.env.WASM || W + '/pl/air_player.wasm'
          : u === '/assets/gl_extra.json'
            ? 'reflashed/plat/gl_extra.json'
            : u.startsWith('/assets/fonts/')
              ? 'reflashed/web/' + u.slice(8)
              : u.startsWith('/assets/')
                ? 'web/' + u.slice(8)
                : u === '/A%20long%20movie%20name%20%26%20more.swf'
                  ? 'tools/tests/pageapi.swf'
                  : null;
const TYPE = {
    '.js': 'text/javascript',
    '.css': 'text/css',
    '.wasm': 'application/wasm',
    '.json': 'application/json',
  },
  SIZES = [
    [16, 16],
    [40, 20],
    [90, 24],
    [32, 200],
    [60, 60],
    [120, 90],
    [234, 60],
    [728, 90],
    [160, 600],
    [150, 140],
    [300, 250],
    [550, 400],
  ];
const srv = http.createServer(async (q, r) => {
  const u = q.url.split('?')[0];
  if (u === '/') {
    r.writeHead(200, { 'content-type': 'text/html' });
    return r.end(
      '<!doctype html><body style="background:#456;margin:8px"><script src="/reflashed.js"></script>',
    );
  }
  const f = file(u),
    p = f && path.resolve(R, f);
  if (!p || !fs.existsSync(p)) {
    r.writeHead(404);
    return r.end();
  }
  let b = fs.readFileSync(p);
  if (u.endsWith('.swf')) b = Buffer.concat([b, Buffer.alloc(300000)]);
  r.writeHead(200, {
    'content-type': TYPE[path.extname(p)] || 'application/octet-stream',
    'content-length': b.length,
  });
  if (!/\.(swf|wasm)$/.test(u)) return r.end(b);
  const n = 15;
  for (let i = 0; i < n; i++) {
    r.write(b.subarray(Math.floor((b.length * i) / n), Math.floor((b.length * (i + 1)) / n)));
    await new Promise((ok) => setTimeout(ok, 120));
  }
  r.end();
});
(async () => {
  await new Promise((ok) => srv.listen(0, ok));
  const ff = process.env.BROWSER === 'firefox',
    b = await (ff
      ? firefox.launch()
      : chromium.launch({
          ...(process.env.CHROME ? { executablePath: process.env.CHROME } : {}),
          args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'],
        }));
  const p = await b.newPage({ viewport: { width: 1000, height: 1100 }, deviceScaleFactor: 2 });
  let bad = 0;
  const ok = (n, v, x) => {
    if (!v) bad++;
    console.log((v ? 'ok   ' : 'FAIL ') + n + (v ? '' : ' ' + JSON.stringify(x)));
  };
  p.on('pageerror', (e) => ok('no error', /HTTP 404/.test(e.message), e.message));
  const shot = (n) => SHOTS && p.screenshot({ path: `${SHOTS}/${n}.png` }),
    base = `http://localhost:${srv.address().port}/`;
  const make = (url, autoplay) =>
    p.evaluate(
      ([S, url, autoplay]) => {
        window.E = [];
        for (const [w, h] of S) {
          const e = Reflashed.createPlayer({ autoplay });
          e.style.cssText = `width:${w}px;height:${h}px;margin:5px`;
          e.setAttribute('scale', 'showall');
          document.body.append(e);
          e.load(url).catch(() => {});
          E.push(e);
        }
      },
      [SIZES, url, autoplay],
    );
  // the button whole, round and inside; the text inside; per size: does it show
  const look = () =>
    p.evaluate(() =>
      E.map((e) => {
        const o = e.getBoundingClientRect(),
          b = e.ov.querySelector('.btn').getBoundingClientRect(),
          t = e.ov.querySelector('.txt').getBoundingClientRect(),
          inside = (r) =>
            r.left >= o.left - 0.6 &&
            r.top >= o.top - 0.6 &&
            r.right <= o.right + 0.6 &&
            r.bottom <= o.bottom + 0.6;
        return {
          size: o.width + 'x' + o.height,
          round: Math.abs(b.width - b.height) < 0.6 && b.width >= Math.min(12, o.width * 0.7),
          inside: inside(b),
          middle:
            ((o.width >= 200 && o.height < 140) || Math.abs(b.left + b.right - o.left - o.right) < 1.5) &&
            Math.abs(b.top + b.bottom - o.top - o.bottom) < 1.5,
          text: !t.width || (inside(t) && (t.left >= b.right || t.top >= b.bottom)),
          shown: t.width > 0,
        };
      }),
    );
  const all = async (n) => {
    const l = await look(),
      w = l.filter((x) => !(x.round && x.middle && x.inside && x.text));
    ok(n + ': round, whole and in the middle in every size', !w.length, w);
    return l;
  };
  await p.goto(base);
  await make('A%20long%20movie%20name%20%26%20more.swf', 'off');
  await p.waitForFunction(() => E.every((e) => e.state === 'ready'), null, { timeout: 60000 });
  await p.waitForTimeout(400);
  const l = await all('play');
  ok(
    'text where it fits',
    l.map((x) => +x.shown).join('') === '000000111111',
    l.map((x) => +x.shown).join(''),
  );
  await shot('play');
  ok(
    'name, size and dimensions',
    /^A long movie name & more\.swfClick to play · 30\d KB · 200 × 100$/.test(
      await p.evaluate(() => E[11].ov.querySelector('.txt').textContent),
    ),
    await p.evaluate(() => E[11].ov.querySelector('.txt').textContent),
  );
  await p.goto(base);
  await make('nothing.swf', 'on');
  await p.waitForFunction(() => E.every((e) => e.state === 'error'), null, { timeout: 60000 });
  await p.waitForTimeout(400);
  await all('error');
  await shot('error');
  await p.goto(base);
  await make('A%20long%20movie%20name%20%26%20more.swf', 'on');
  await p.evaluate(() => {
    window.P = [];
    E[11].addEventListener('reflashed-progress', (e) => P.push(e.detail));
  });
  await p.waitForTimeout(900);
  await all('loading');
  await shot('load1');
  await p.waitForTimeout(ff ? 0 : 900);
  await shot('load2');
  ok(
    'others wait their turn',
    await p
      .waitForFunction(() => E.some((e) => /Waiting for another movie/.test(e.ov.textContent)), null, {
        timeout: 60000,
      })
      .then(
        () => true,
        () => false,
      ),
  );
  await all('waiting');
  await shot('load3');
  await p.goto(base);
  await p.evaluate(() => {
    const e = (window.e = Reflashed.createPlayer({ autoplay: 'on' }));
    e.style.cssText = 'width:300px;height:250px';
    window.P = [];
    e.addEventListener('reflashed-progress', (x) => P.push(x.detail));
    document.body.append(e);
    e.load('A%20long%20movie%20name%20%26%20more.swf');
  });
  await p.waitForFunction(() => e.state === 'running', null, { timeout: 60000 });
  await p.waitForTimeout(400);
  const P = await p.evaluate(() => P),
    m = P.filter((x) => /^Downloading A long/.test(x.message)),
    w = P.filter((x) => x.message === 'Downloading the player');
  console.log('     ' + P.map((x) => Math.round(x.fraction * 100)).join(' '));
  ok(
    'never goes back',
    P.every((x, i) => !i || x.fraction >= P[i - 1].fraction),
  );
  ok('counts the movie', m.length > 5 && m.every((x) => !x.loaded || x.total > 3e5), m.slice(0, 3));
  ok(
    'and the player',
    w.every((x) => x.total > 1e7),
    w.slice(0, 2),
  );
  ok('ends with the start', /^Starting A long/.test(P[P.length - 1].message), P[P.length - 1]);
  ok('the screen is gone', await p.evaluate(() => e.ov.hidden));
  // without it: only the page (#456) from the start to the first frame, then the movie; a page's colour stays; the button and errors still come
  const px = async () => {
    const s = await p.screenshot({ clip: { x: 100, y: 100, width: 1, height: 1 }, scale: 'css' });
    return p.evaluate(
      async (u) => {
        const i = new Image();
        i.src = u;
        await i.decode();
        const c = document.createElement('canvas'),
          x = c.getContext('2d');
        x.drawImage(i, 0, 0);
        return [...x.getImageData(0, 0, 1, 1).data].slice(0, 3).join();
      },
      'data:image/png;base64,' + s.toString('base64'),
    );
  };
  const bare = async (url, o, bg) => {
    await p.goto(base);
    await p.evaluate(
      ([url, o, bg]) => {
        const e = (window.e = Reflashed.createPlayer({ showLoading: false, ...o }));
        e.style.cssText = 'width:300px;height:250px;' + (bg ? 'background:' + bg : '');
        document.body.append(e);
        e.load(url).catch(() => {});
      },
      [url, o, bg],
    );
  };
  for (const [bg, want] of [
    ['', '68,85,102'],
    ['#c04020', '192,64,32'],
  ]) {
    await bare('A%20long%20movie%20name%20%26%20more.swf', { autoplay: 'on' }, bg);
    const seen = new Set();
    let n = 0;
    for (;;) {
      const c = await px(),
        s = await p.evaluate(() => [
          e.state,
          !!(e.instance && e.instance.player && e.instance.player.frames),
          !e.ov.hidden,
        ]);
      if (s[1] || s[0] === 'error' || n > 400) break;
      seen.add(c + (s[2] ? ' screen' : ''));
      n++;
    }
    ok(
      'no loading screen: ' + (bg ? "the page's colour" : 'the page') + ' until the first frame',
      n > 5 && [...seen].join(' ') === want,
      [n, ...seen],
    );
    await p.waitForTimeout(400);
    ok(
      'then the movie',
      await p.evaluate(
        () => e.state === 'running' && !e._isBare && getComputedStyle(e.canvas.parentNode).opacity === '1',
      ),
      await px(),
    );
  }
  await bare('A%20long%20movie%20name%20%26%20more.swf', { autoplay: 'off' });
  await p.waitForFunction(() => e.state === 'ready', null, { timeout: 60000 });
  await p.waitForTimeout(200);
  ok('the play button still shows', await p.evaluate(() => !e.ov.hidden && !e._isBare));
  await bare('nothing.swf', { autoplay: 'on' });
  await p.waitForFunction(() => e.state === 'error', null, { timeout: 60000 });
  ok('and errors', await p.evaluate(() => /failed to load/.test(e.ov.textContent) && !e.ov.hidden));
  await b.close();
  srv.close();
  console.log(bad ? bad + ' failed' : 'all passed');
  process.exit(bad ? 1 : 0);
})();
