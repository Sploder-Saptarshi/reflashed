// Sound that must not stop: NODE_PATH=$(npm root -g) CHROME=<chromium> node tools/tests/soundtest.js   (FIREFOX=<firefox> DISPLAY=<X server>: the hidden page in a real Firefox)
// tone.swf's sound has no gaps while the page gets no animation frames (a hidden tab), the movie goes on there at about 10 frames a second;
// sound the browser blocks goes on unheard and is heard after a click or key, also one outside the movie's frame; an audio clock that stands still holds nothing up.
'use strict';
const http = require('http'),
  fs = require('fs'),
  os = require('os'),
  path = require('path'),
  { spawn } = require('child_process'),
  { chromium } = require('playwright'),
  { map, types } = require('../../reflashed/web/sitesrv.js');
// in the page: every buffer that is scheduled, and a switch that stops animation frames as a hidden page does
const SPY = `{ const st = window.au = { ctx: [], n: 0, gap: 0, end: 0, stop: false, frozen: false }, A = window.AudioContext, raf = window.requestAnimationFrame.bind(window), held = [];
  window.AudioContext = class extends A { constructor(...a) { super(...a); st.ctx.push(this); } get currentTime() { return st.frozen ? (st.at = st.at || super.currentTime) : super.currentTime; } };
  const o = AudioBufferSourceNode.prototype.start; AudioBufferSourceNode.prototype.start = function (t) { if (st.n && t > st.end + .001) st.gap += t - st.end; st.end = t + this.buffer.duration; st.n++; return o.apply(this, arguments); };
  window.requestAnimationFrame = (f) => st.stop ? held.push(f) : raf((t) => { if (st.stop) held.push(f); else f(t); }); st.go = () => { st.stop = false; for (const f of held.splice(0)) raf(f); };
  st.read = () => { const p = document.querySelector('reflashed-player'), q = p && p.instance && p.instance.player, r = { state: st.ctx.map((c) => c.state).join(), n: st.n, gap: +st.gap.toFixed(3), frames: q ? q.frames : 0, given: q ? q.host.stats().audioFrames || 0 : 0 }; st.n = 0; st.gap = 0; return r; };
  if (location.hash === '#tell') setInterval(() => console.log('AU ' + JSON.stringify(st.read())), 1500); }`; // told, not asked: a script run by Playwright counts as a user's click
const PAGE =
  '<!doctype html><script>' +
  SPY +
  '</script><script src="/reflashed.js"></script><body><script>const e = Reflashed.createPlayer({ autoplay: "on" }); e.style.cssText = "width:320px;height:240px"; document.body.append(e); e.load("/tests/tone.swf");</script>';
// for a real Firefox, which has no driver here: the page tests itself and posts what it saw
const SELF =
  PAGE +
  '<script>(async () => { const w = (ms) => new Promise((ok) => setTimeout(ok, ms)); while (!au.n) await w(100); await w(1500); au.read(); au.stop = true; const a = au.read(); await w(3000); const b = au.read(); b.frames -= a.frames; await fetch("/result", { method: "POST", body: JSON.stringify(b) }); })()</script>';
let result;
const srv = http.createServer((q, r) => {
  const u = q.url.split('?')[0],
    html = {
      '/': PAGE,
      '/self': SELF,
      '/frame': '<!doctype html><p id=p>page</p><iframe src="/#tell" width=400 height=300></iframe>',
    }[u];
  if (html) {
    r.writeHead(200, { 'content-type': 'text/html' });
    return r.end(html);
  }
  if (u === '/result') {
    let b = '';
    q.on('data', (d) => {
      b += d;
    }).on('end', () => {
      r.end();
      result(JSON.parse(b));
    });
    return;
  }
  const f = map(u);
  fs.readFile(f || '/none', (e, d) => {
    r.writeHead(e ? 404 : 200, { 'content-type': types[path.extname(u)] || 'application/octet-stream' });
    r.end(e ? '' : d);
  });
});
(async () => {
  let bad = 0;
  const ok = (n, v, x) => {
    if (!v) bad++;
    console.log((v ? 'ok   ' : 'FAIL ') + n + ' ' + JSON.stringify(x));
  };
  await new Promise((f) => srv.listen(0, f));
  const base = `http://localhost:${srv.address().port}`;
  const hidden = (n, r) => {
    ok(n + ': no gaps', r.n > 100 && r.gap < 0.01, r);
    ok(n + ': the movie goes on', r.frames >= 15 && r.frames <= 40, r.frames);
  };
  if (process.env.FIREFOX) {
    const d = fs.mkdtempSync(path.join(os.tmpdir(), 'ffsnd'));
    fs.writeFileSync(
      d + '/user.js',
      'user_pref("webgl.force-enabled", true); user_pref("browser.shell.checkDefaultBrowser", false); user_pref("datareporting.policy.dataSubmissionEnabled", false); user_pref("media.autoplay.default", 0); user_pref("media.autoplay.blocking_policy", 0);',
    );
    const c = spawn(process.env.FIREFOX, ['--no-remote', '--profile', d, base + '/self'], {
      stdio: 'ignore',
      env: { ...process.env, HOME: d },
    });
    const r = await new Promise((f) => {
      result = f;
      setTimeout(() => f(null), 50000);
    });
    c.kill();
    await new Promise((f) => c.on('exit', f));
    if (r) hidden('Firefox, hidden page', r);
    else ok('Firefox answered', false);
    fs.rmSync(d, { recursive: true, force: true });
  } else {
    const open = async (policy, url) => {
      const b = await chromium.launch({
        ...(process.env.CHROME ? { executablePath: process.env.CHROME } : {}),
        args: [
          '--use-gl=angle',
          '--use-angle=swiftshader',
          '--enable-unsafe-swiftshader',
          '--autoplay-policy=' + policy,
        ],
      });
      const p = await b.newPage();
      p.on('pageerror', (e) => ok('no error', false, e.message));
      await p.goto(base + url);
      return p;
    };
    const free = async () => {
      const p = await open('no-user-gesture-required', '/');
      await p.waitForFunction(() => au.n > 40, null, { timeout: 40000 });
      await p.evaluate(() => au.read());
      await p.waitForTimeout(2000);
      let r = await p.evaluate(() => au.read());
      ok('shown page: no gaps', r.n > 60 && r.gap < 0.01, r);
      const f = r.frames;
      await p.evaluate(() => {
        au.stop = true;
      });
      await p.waitForTimeout(3000);
      r = await p.evaluate(() => au.read());
      r.frames -= f;
      hidden('hidden page', r);
      await p.evaluate(() => au.go());
      await p.waitForTimeout(1500);
      r = await p.evaluate(() => au.read());
      ok('shown again: no gaps', r.n > 40 && r.gap < 0.01, r);
      await p.evaluate(() => {
        au.frozen = true;
      });
      await p.waitForTimeout(1500);
      const a = (await p.evaluate(() => au.read())).given;
      await p.waitForTimeout(1500);
      const b = (await p.evaluate(() => au.read())).given;
      ok('a clock that stands still: the sound goes on', b - a > 44100, b - a);
      await p.context().browser().close();
    };
    const blocked = async (name, url, act) => {
      const p = await open('document-user-activation-required', url),
        told = [];
      p.on('console', (m) => {
        if (m.text().startsWith('AU ')) told.push(JSON.parse(m.text().slice(3)));
      });
      const next = async (f) => {
        const t = Date.now();
        while (Date.now() - t < 40000) {
          if (told.length && f(told[told.length - 1])) return told[told.length - 1];
          await new Promise((k) => setTimeout(k, 50));
        }
        throw new Error(name + ': nothing told');
      };
      const after = async (n) => {
        const k = told.length + n;
        return next(() => told.length >= k);
      };
      const a = await next((t) => t.given > 0);
      let r = await after(1);
      ok(
        name + ', blocked: the sound goes on unheard',
        r.state === 'suspended' && r.n === 0 && r.given - a.given > 44100,
        r,
      );
      await act(p);
      r = await after(2);
      ok(name + ': heard after it, no gaps', r.state === 'running' && r.n > 40 && r.gap < 0.01, r);
      await p.context().browser().close();
    };
    await Promise.all([
      free(),
      blocked('click on the page', '/#tell', (p) => p.mouse.click(600, 500)),
      blocked('key', '/#tell', (p) => p.keyboard.press('a')),
      blocked("click outside the movie's frame", '/frame', (p) => p.click('#p')),
    ]);
  }
  srv.close();
  console.log(bad ? bad + ' failed' : 'all passed');
  process.exit(bad ? 1 : 0);
})().catch((e) => {
  console.log('FAIL ' + e.message);
  process.exit(1);
});
