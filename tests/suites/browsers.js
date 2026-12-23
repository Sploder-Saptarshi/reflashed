// The released site in real browsers, old ones too: SITE=<unzipped site> DISPLAY=:77 node tools/tests/browsers.js <name>=<command with {url} {prof}> ...
// Each browser opens a page that tests the player by itself and posts what it saw: what the browser has, the element API's checks (pages/api.html),
// four movies (pixel at the centre, frames, sound), About and the menu. OUT=<dir>: a picture of the screen for each. LIMIT=ms, N=<at a time>, NT=1: the build
// without tail calls everywhere. The version printed is the browser's own answer: Firefox updates itself in place unless a policy forbids it.
'use strict';
const http = require('http'),
  fs = require('fs'),
  path = require('path'),
  { spawn, execFileSync } = require('child_process');
const os = require('os'),
  OUT = process.env.OUT,
  SITE = process.env.SITE,
  T = __dirname,
  types = {
    '.html': 'text/html',
    '.js': 'text/javascript',
    '.css': 'text/css',
    '.json': 'application/json',
    '.wasm': 'application/wasm',
  };
const REP = `<script>
var LOG = []; function say(o) { var x = new XMLHttpRequest(); x.open('POST', '/result', true); x.send(JSON.stringify(o)); }
window.onerror = function (m, f, l) { LOG.push(String(m) + ' ' + String(f).split('/').pop() + ':' + l); }; window.addEventListener('unhandledrejection', function (e) { LOG.push('rejected ' + (e.reason && e.reason.message || e.reason)); });
var V = function (a) { try { return WebAssembly.validate(new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0].concat(a))); } catch (e) { return false; } }, gl = 0; try { gl = !!document.createElement('canvas').getContext('webgl2'); } catch (e) {}
var FEAT = { ua: navigator.userAgent, exc: V([1, 4, 1, 96, 0, 0, 3, 2, 1, 0, 10, 8, 1, 6, 0, 6, 64, 25, 11, 11]), simd: V([1, 5, 1, 96, 0, 1, 123, 3, 2, 1, 0, 10, 10, 1, 8, 0, 65, 0, 253, 15, 253, 98, 11]), tail: V([1, 4, 1, 96, 0, 0, 3, 2, 1, 0, 10, 6, 1, 4, 0, 18, 0, 11]), gl2: gl };
</script>`;
const API =
  fs
    .readFileSync(T + '/pages/api.html', 'utf8')
    .replace('<script>', REP + '<script>')
    .replace('</html>', '') +
  `<script>
var t0 = Date.now(), iv = setInterval(function () { if (!window.TESTDONE && Date.now() - t0 < 45000) return; clearInterval(iv);
  var R = window.RESULTS || {}, n = 0, ok = 0, bad = []; for (var k in R) { n++; if (R[k] === 'ok') ok++; else bad.push(k + ': ' + R[k]); }
  say({ kind: 'api', feat: FEAT, done: !!window.TESTDONE, ok: ok, n: n, bad: bad.slice(0, 5), log: LOG.slice(0, 5), text: document.body.innerText.slice(0, 200) }); setTimeout(function () { location.href = '/pages/movies?test=1'; }, 300); }, 200);
</script>`;
// Stage3D's triangle, H.264 and Sorenson video, sound: what is on the canvas, and the frames played
const MOV = `<!doctype html><meta charset=utf-8>${REP}<script>window.Reflashed = { config: { autoplay: 'on' } };</script><script src="/reflashed.js"></script><body style="background:#246"><script>
(async function () { var out = {}, sl = function (ms) { return new Promise(function (r) { setTimeout(r, ms); }); };
  var ms = [['st3dtri60', 2500], ['tone', 2500], ['video', 3500], ['video264', 3500]];
  for (var i = 0; i < ms.length; i++) { var p = document.createElement('reflashed-player'); p.style.cssText = 'width:320px;height:240px;display:inline-block'; document.body.append(p);
    var T0 = Date.now(); try { await Promise.race([p.load('/tests/' + ms[i][0] + '.swf'), sl(15000).then(function () { throw new Error('load took over 15 s'); })]); var LT = Date.now() - T0; await sl(ms[i][1]); var q = p.instance && p.instance.player, c = await p.probe(160, 120); out[ms[i][0]] = { load: LT, px: c, frames: q && q.frames, audio: q && q.host.stats().audioFrames || 0 }; } catch (e) { out[ms[i][0]] = String(e && e.message || e); } }
  try { var P = p.instance.player, sr = function (id) { var h = document.getElementById(id); return h && (h.shadowRoot || h); };
    FlashSettings.about(P); await sl(700); var w = sr('flash-settings-host').querySelector('.window'), b = w.getBoundingClientRect(), cs = getComputedStyle(w); out.about = [Math.round(b.width), Math.round(b.height), cs.borderRadius, cs.boxShadow !== 'none'];
    window.dispatchEvent(new Event('x')); FlashContextMenu.show(500, 500, [{ id: 1, label: 'Zoom In' }, { id: 2, label: 'Play', check: true, checked: true, divider: true }, { id: 3, label: 'Settings...' }]); await sl(500);
    var mh = [].slice.call(document.querySelectorAll('reflashed-window')).map(function (h) { return h.shadowRoot.querySelector('[role=menu]'); }).filter(Boolean)[0], mb = mh.getBoundingClientRect(); out.menu = [Math.round(mb.width), Math.round(mb.height), Math.round(mb.left), Math.round(mb.top), getComputedStyle(mh).backgroundColor]; } catch (e) { out.windows = String(e && e.message || e); }
  say({ kind: 'movies', out: out, log: LOG.slice(0, 5) }); })();
</script>`;
const runs = process.argv.slice(2).map((a) => {
  const i = a.indexOf('=');
  return { name: a.slice(0, i), cmd: a.slice(i + 1) };
});
const one = (r) =>
  new Promise((done) => {
    let end;
    const got = {},
      srv = http.createServer((q, res) => {
        let u = decodeURIComponent(q.url.split('?')[0]);
        if (u === '/pages/' || u === '/pages/movies') {
          res.writeHead(200, { 'content-type': 'text/html' });
          return res.end(u === '/pages/' ? API : MOV);
        }
        if (u === '/pages/vars.txt') {
          return res.end(fs.readFileSync(T + '/pages/vars.txt'));
        }
        if (u === '/result') {
          let b = '';
          q.on('data', (d) => {
            b += d;
          }).on('end', () => {
            res.end();
            const o = JSON.parse(b);
            got[o.kind] = o;
            if (o.kind === 'movies') {
              if (OUT)
                try {
                  execFileSync('ffmpeg', [
                    '-v',
                    'error',
                    '-y',
                    '-f',
                    'x11grab',
                    '-video_size',
                    '1280x1000',
                    '-i',
                    process.env.DISPLAY,
                    '-frames:v',
                    '1',
                    OUT + '/' + r.name + '.png',
                  ]);
                } catch (e) {}
              setTimeout(end, 300);
            }
          });
          return;
        }
        if (process.env.NT && u.endsWith('/air_player.wasm'))
          u = u.replace('air_player.wasm', 'air_player_nt.wasm');
        let f = u.startsWith('/tests/') ? T + u.slice(6) : SITE + u,
          h = { 'content-type': types[path.extname(u)] || 'application/octet-stream' };
        if (f.includes('..')) f = '/none';
        if (!fs.existsSync(f) && fs.existsSync(f + '.br')) {
          f += '.br';
          h['content-encoding'] = 'br';
        }
        fs.readFile(f, (e, d) => {
          res.writeHead(e ? 404 : 200, h);
          res.end(e ? '' : d);
        });
      });
    srv.listen(0, () => {
      const prof = fs.mkdtempSync(os.tmpdir() + '/prof-');
      let err = '';
      fs.writeFileSync(
        prof + '/user.js',
        'user_pref("webgl.force-enabled",true);user_pref("media.autoplay.default",0);user_pref("browser.shell.checkDefaultBrowser",false);user_pref("app.update.enabled",false);user_pref("datareporting.policy.dataSubmissionEnabled",false);user_pref("browser.aboutwelcome.enabled",false);user_pref("app.normandy.enabled",false);',
      );
      const url = `http://localhost:${srv.address().port}/pages/?test=1`,
        p = spawn('bash', ['-c', 'exec ' + r.cmd.replaceAll('{url}', url).replaceAll('{prof}', prof)], {
          detached: true,
          stdio: ['ignore', 'ignore', 'pipe'],
          env: { ...process.env, HOME: prof },
        });
      p.stderr.on('data', (d) => {
        err = (err + d).slice(-600);
      });
      let over = false;
      end = () => {
        if (over) return;
        over = true;
        clearTimeout(t);
        try {
          process.kill(-p.pid, 'SIGKILL');
        } catch (e) {}
        srv.close();
        srv.closeAllConnections();
        setTimeout(() => {
          fs.rmSync(prof, { recursive: true, force: true });
          if (OUT) fs.writeFileSync(`${OUT}/${r.name}.json`, JSON.stringify(got, null, 1));
          const a = got.api,
            m = got.movies,
            f = a && a.feat;
          console.log(
            `${r.name}: ` +
              (a
                ? `${(/(Firefox|Chrome|Version)\/[\d.]+/.exec(f.ua) || [f.ua])[0]} exc=${+f.exc} simd=${+f.simd} tail=${+f.tail} gl2=${+f.gl2} | api ${a.ok}/${a.n}${a.done ? '' : ' UNFINISHED'} ${a.bad.join('; ').slice(0, 300)} ${a.log.join('; ').slice(0, 300)}`
                : 'NO ANSWER ' + err.slice(-300)) +
              (!m && a ? ' | MOVIES NO ANSWER ' + err.slice(-500) : '') +
              (m ? ` | ${JSON.stringify(m.out)} ${m.log.join(';').slice(0, 200)}` : ''),
          );
          done();
        }, 400);
      };
      const t = setTimeout(() => {
        if (OUT)
          try {
            execFileSync('ffmpeg', [
              '-v',
              'error',
              '-y',
              '-f',
              'x11grab',
              '-video_size',
              '1280x1000',
              '-i',
              process.env.DISPLAY,
              '-frames:v',
              '1',
              OUT + '/' + r.name + '-late.png',
            ]);
          } catch (e) {}
        end();
      }, +process.env.LIMIT || 85000);
      p.on('error', end);
    });
  });
(async () => {
  const n = +process.env.N || 3;
  let i = 0;
  await Promise.all(
    Array.from({ length: n }, async () => {
      while (i < runs.length) await one(runs[i++]);
    }),
  );
  process.exit(0);
})();
