// node tools/tests/monkey.js <first seed> <count> <swf...>: random mouse, wheel, keyboard, text, resize, focus and volume input on each movie in turn,
// through <reflashed-player>; prints the movies that stop, trap or hang, with the last inputs. A seed gives the same inputs, not the same timing.
// Env: WASM, CHROME, N (inputs a movie, 120), SHOW=1 (every movie).
const http = require('http'),
  fs = require('fs'),
  path = require('path'),
  { chromium } = require('playwright'),
  { map, types } = require('../../reflashed/web/sitesrv.js');
const [s0, cnt, ...files] = process.argv.slice(2),
  N = +process.env.N || 120;
const rng = (s) => () => {
  s = (s + 0x6d2b79f5) | 0;
  let t = Math.imul(s ^ (s >>> 15), 1 | s);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const html = `<body style="margin:0"><script>addEventListener('click',e=>{if(e.target.closest&&e.target.closest('a'))e.preventDefault()},true);window.open=()=>null;window.Reflashed={config:{autoplay:'on',scriptStuck:()=>true}}</script><script src=/reflashed.js></script><reflashed-player id=p style="display:block;width:550px;height:400px"></reflashed-player><textarea id=t></textarea>`;
const srv = http.createServer((q, r) => {
  const u = new URL(q.url, 'http://x').pathname;
  if (u === '/') {
    r.writeHead(200, { 'Content-Type': 'text/html' });
    return r.end(html);
  }
  const m = /^\/m(\d+)\/(.*)/.exec(u),
    d0 = m && path.dirname(files[m[1]]),
    f = m
      ? m[2] === 'movie.swf'
        ? files[m[1]]
        : path.join(d0, path.normalize('/' + decodeURIComponent(m[2])))
      : map(u);
  fs.readFile(f || '/x', (e, d) => {
    r.writeHead(e ? 404 : 200, {
      'Content-Type': types[path.extname(f || '')] || 'application/octet-stream',
    });
    r.end(e ? '' : d);
  });
});
const KEYS = [
  'Enter',
  'Space',
  'Tab',
  'Escape',
  'Backspace',
  'Delete',
  'ArrowLeft',
  'ArrowRight',
  'ArrowUp',
  'ArrowDown',
  'Home',
  'End',
  'PageUp',
  'PageDown',
  'Shift+ArrowLeft',
  'Shift+End',
  'Control+a',
  'Control+c',
  'Control+x',
  'Control+v',
  'Control+z',
  'a',
  'Z',
  '5',
  'F1',
  'Shift+Tab',
];
srv.listen(0, async () => {
  const url = `http://localhost:${srv.address().port}/`;
  let b;
  const open = async () => {
    if (b) await b.close().catch(() => {});
    b = await chromium.launch({
      executablePath: process.env.CHROME,
      args: ['--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--mute-audio'],
    });
  };
  await open();
  for (let i = +s0; i < +s0 + +cnt; i++) {
    const k = i % files.length,
      r = rng(i),
      bad = [],
      last = [];
    let p, timer;
    const x = () => Math.floor(r() * 570) - 10,
      y = () => Math.floor(r() * 420) - 10,
      sleep = (ms) => new Promise((f) => setTimeout(f, ms));
    try {
      await Promise.race([
        (async () => {
          p = await b.newPage();
          p.on('crash', () => bad.push('page crashed'));
          p.on('pageerror', (e) => bad.push(e.stack || e.message));
          p.on('dialog', (d) => d.dismiss().catch(() => {}));
          p.on('popup', (w) => w.close().catch(() => {}));
          p.on('console', (m) => {
            if (
              /RuntimeError|unreachable|out of bounds|signature mismatch|table index|stopped:/.test(m.text())
            )
              bad.push(m.text());
          });
          await p.goto(url);
          await p.evaluate(async (k) => {
            await customElements.whenDefined('reflashed-player');
            const e = document.getElementById('p');
            window.ended = [];
            e.addEventListener('reflashed-state', (x) => {
              if (x.detail.state === 'error') ended.push(x.detail.message || 'error');
            });
            await Promise.race([e.load(`/m${k}/movie.swf`), new Promise((f) => setTimeout(f, 5000))]);
          }, k);
          await sleep(300);
          for (let n = 0; n < N && !bad.length; n++) {
            const a = r();
            let what;
            if (a < 0.25) {
              what = ['move', x(), y()];
              await p.mouse.move(what[1], what[2], { steps: 1 + Math.floor(r() * 4) });
            } else if (a < 0.45) {
              what = ['click', x(), y(), r() < 0.12 ? 'right' : 'left', 1 + Math.floor(r() * 3)];
              await p.mouse.click(what[1], what[2], { button: what[3], clickCount: what[4] });
            } else if (a < 0.55) {
              what = ['drag', x(), y(), x(), y()];
              await p.mouse.move(what[1], what[2]);
              await p.mouse.down();
              await p.mouse.move(what[3], what[4], { steps: 5 });
              await p.mouse.up();
            } else if (a < 0.65) {
              what = ['wheel', Math.floor(r() * 600) - 300];
              await p.mouse.wheel(0, what[1]);
            } else if (a < 0.88) {
              what = ['key', KEYS[Math.floor(r() * KEYS.length)]];
              await p.keyboard.press(what[1]);
            } else if (a < 0.91) {
              what = ['type'];
              await p.keyboard.type('Hello wörld 123');
            } else if (a < 0.95) {
              what = ['size', Math.floor(r() * 900), Math.floor(r() * 700)];
              await p.evaluate(([, w, h]) => {
                const s = document.getElementById('p').style;
                s.width = w + 'px';
                s.height = h + 'px';
              }, what);
            } else if (a < 0.97) {
              what = ['focus'];
              await p.focus(r() < 0.5 ? '#t' : '#p').catch(() => {});
            } else if (a < 0.985) {
              what = ['pause/play'];
              await p.evaluate(() => {
                const e = document.getElementById('p');
                e.pause();
                setTimeout(() => e.resume(), 30);
              });
            } else {
              what = ['volume'];
              await p.evaluate((v) => {
                document.getElementById('p').volume = v;
              }, r());
            }
            last.push(what.join(' '));
            if (n % 10 === 0) await sleep(40);
          }
          bad.push(...(await p.evaluate(() => ended)));
          if (r() < 0.3) {
            await p.evaluate(() => document.getElementById('p').remove());
            await sleep(100);
          }
        })(),
        new Promise((_, n) => {
          timer = setTimeout(() => n(new Error('HANG')), 60000);
        }),
      ]);
    } catch (e) {
      bad.push(e.message);
    }
    clearTimeout(timer);
    if (process.env.SHOW || bad.length)
      console.log(
        bad.length ? 'BAD' : 'ok',
        i,
        files[k],
        bad.join(' | ').slice(0, 1500),
        bad.length ? 'after ' + last.slice(-6).join('; ') : '',
      );
    if (bad.length || i % 20 === 19) await open();
    else await p.close();
    if (i % 50 === 49) console.log('at', i);
  }
  await b.close();
  srv.close();
  console.log('done');
});
