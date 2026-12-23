// The Settings panel's device tabs in Firefox (WebDriver BiDi, Firefox's fake devices; its question is answered by a preference):
// DISPLAY=:77 FIREFOX=<firefox> [SHOTS=<dir>] [WASM=<player>] node reflashed/web/captureff.js
const http = require('http'),
  fs = require('fs'),
  os = require('os'),
  path = require('path'),
  { spawn } = require('child_process'),
  { map, types } = require('./sitesrv.js');
const PAGE =
  '<!DOCTYPE html><body style="margin:0"><script>window.TRACKS=[];window.GUM=0;const g=navigator.mediaDevices.getUserMedia.bind(navigator.mediaDevices);navigator.mediaDevices.getUserMedia=(c)=>{GUM++;return g(c).then((s)=>{TRACKS.push(...s.getTracks());return s;});};window.Reflashed={config:{autoplay:"on",camera:"allow"}}</script><script src="/reflashed.js"></script><reflashed-player id=p src="/t.swf" style="display:block;width:550px;height:400px" allowscriptaccess=always></reflashed-player><script>customElements.whenDefined("reflashed-player").then(()=>p.load("/t.swf"))</script>';
const srv = http.createServer((q, r) => {
  const u = q.url.split('?')[0];
  if (u === '/') {
    r.writeHead(200, { 'Content-Type': 'text/html' });
    return r.end(PAGE);
  }
  const f = map(u === '/t.swf' ? '/tests/capture.swf' : u);
  fs.readFile(f || '/nonexistent', (e, d) => {
    r.writeHead(e ? 404 : 200, {
      'Content-Type': types[path.extname(f || '')] || 'application/octet-stream',
    });
    r.end(e ? '' : d);
  });
});
const sleep = (n) => new Promise((ok) => setTimeout(ok, n));
let bad = 0;
const check = (n, ok, more) => {
  if (!ok) bad++;
  console.log((ok ? 'ok   ' : 'FAIL ') + n, JSON.stringify(more));
};
(async () => {
  await new Promise((ok) => srv.listen(0, ok));
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ffc-'));
  fs.writeFileSync(
    path.join(dir, 'user.js'),
    Object.entries({
      'webgl.force-enabled': true,
      'media.autoplay.default': 0,
      'media.autoplay.blocking_policy': 0,
      'media.navigator.streams.fake': true,
      'media.navigator.permission.disabled': true,
      'browser.shell.checkDefaultBrowser': false,
      'app.update.enabled': false,
      'datareporting.policy.dataSubmissionEnabled': false,
    })
      .map(([k, v]) => `user_pref(${JSON.stringify(k)}, ${JSON.stringify(v)});`)
      .join('\n'),
  );
  const ff = spawn(
    process.env.FIREFOX || 'firefox',
    ['--no-remote', '--profile', dir, '--remote-debugging-port', '0', 'about:blank'],
    { stdio: ['ignore', 'ignore', 'pipe'], env: { ...process.env, HOME: dir } },
  );
  const ws = await new Promise((ok, no) => {
    let t = '';
    ff.stderr.on('data', (d) => {
      t += d;
      const m = /WebDriver BiDi listening on (\S+)/.exec(t);
      if (m) ok(new WebSocket(m[1] + '/session'));
    });
    ff.on('exit', () => no(new Error(t.slice(-400))));
  });
  await new Promise((ok) => {
    ws.onopen = ok;
  });
  let ids = 0;
  const wait = new Map();
  ws.onmessage = (e) => {
    const m = JSON.parse(e.data),
      w = wait.get(m.id);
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
    await cmd('session.new', { capabilities: {} });
    const { context } = await cmd('browsingContext.create', { type: 'tab' });
    await cmd('browsingContext.navigate', {
      context,
      url: `http://localhost:${srv.address().port}/`,
      wait: 'complete',
    });
    const js = async (f) => {
      const r = await cmd('script.evaluate', {
        expression: `(async()=>JSON.stringify(await (${f})()))()`,
        target: { context },
        awaitPromise: true,
      });
      if (r.type === 'exception') throw new Error(r.exceptionDetails.text);
      return r.result.value === undefined ? undefined : JSON.parse(r.result.value);
    };
    const until = async (f, ms = 40000) => {
      for (const t = Date.now(); Date.now() - t < ms; await sleep(200)) {
        const v = await js(f).catch(() => null);
        if (v) return v;
      }
      return null;
    };
    const ROOT =
      '(document.getElementById("p").shadowRoot.getElementById("flash-settings-host")||document.getElementById("flash-settings-host")).shadowRoot.firstChild';
    const click = async (x, y) => {
      const [l, t] = await js(
        `()=>{const b=${ROOT}.querySelector('canvas').getBoundingClientRect();return [b.left,b.top]}`,
      );
      const at = { type: 'pointerMove', x: Math.round(l + x), y: Math.round(t + y) };
      await cmd('input.performActions', {
        context,
        actions: [
          {
            type: 'pointer',
            id: 'm',
            parameters: { pointerType: 'mouse' },
            actions: [
              at,
              { type: 'pause', duration: 60 },
              { type: 'pointerDown', button: 0 },
              { type: 'pause', duration: 60 },
              { type: 'pointerUp', button: 0 },
            ],
          },
        ],
      });
      await sleep(400);
    };
    const shot = async (n) => {
      if (process.env.SHOTS)
        fs.writeFileSync(
          `${process.env.SHOTS}/${n}.png`,
          Buffer.from((await cmd('browsingContext.captureScreenshot', { context })).data, 'base64'),
        );
    };
    const open = async (t) => {
        await js(`()=>{FlashSettings.show(document.getElementById('p').instance.player,${t})}`);
        const s = await until(`()=>{const r=${ROOT};return r&&r.style.opacity==='1'}`);
        await sleep(1500);
        return s;
      },
      note = () => js(`()=>${ROOT}.lastChild.textContent`),
      live = () => js("()=>TRACKS.filter((t)=>t.readyState==='live').map((t)=>t.kind).join()");
    check(
      'the movie runs',
      await until("()=>typeof document.getElementById('p').camera==='function'"),
      await js(
        "()=>{const p=document.getElementById('p');return [p.state,p.shadowRoot&&p.shadowRoot.textContent.slice(-200)]}",
      ),
    );
    check('the microphone tab opens', await open(2));
    check('and asks nothing', (await js('()=>GUM')) === 0 && /Click here/.test(await note()), await note());
    await shot('ff-mic-ask');
    await click(170, 65);
    await sleep(2500);
    await shot('ff-mic-on');
    check('a click starts the microphone', (await live()) === 'audio' && (await note()) === '', [
      await live(),
      await note(),
    ]);
    await click(125, 118);
    await sleep(1200);
    check('off on another tab', (await live()) === '', await live());
    await click(34, 79);
    await sleep(2500);
    await shot('ff-cam-on');
    check('the camera preview runs', /video/.test(await live()) && (await note()) === '', [
      await live(),
      await note(),
    ]);
    await click(175, 120);
    await sleep(600);
    check('everything off with the panel', (await live()) === '', await live());
    await js("()=>{const p=document.getElementById('p');p.camera();p.attach();}");
    check(
      'the movie has pictures',
      await until("()=>+document.getElementById('p').cam().split(',')[1]>5"),
      await js("()=>document.getElementById('p').cam()"),
    );
    const n = await js('()=>GUM');
    await open(3);
    await click(34, 79);
    await sleep(2000);
    await shot('ff-cam-shared');
    check(
      'the preview shares its camera',
      (await js('()=>GUM')) === n &&
        (await js('()=>Reflashed.players[0].instance.player.host.capture.active.cameras')) === 1 &&
        (await note()) === '',
      (await js('()=>GUM')) - n,
    );
  } catch (e) {
    bad++;
    console.log('FAIL ' + e.message);
  }
  ff.removeAllListeners('exit');
  ff.kill();
  srv.close();
  srv.closeAllConnections();
  ws.close();
  await sleep(1000);
  fs.rmSync(dir, { recursive: true, force: true });
  console.log(bad ? bad + ' failed' : 'all passed');
  process.exit(bad ? 1 : 0);
})();
