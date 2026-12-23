// Links and the page's say over a movie (docs/NOTES.md, Session 82): node reflashed/web/pagetest.js
// getURL / navigateToURL, allowScriptAccess, allowNetworking and pageDomain with a real <embed> on a page of the SWF's
// own site and of another one. Env: WASM=<player>. Uses tools/tests/page.swf. The expected values are Flash Player's
// documented rules: #2152 full screen without the page's leave or a click, #2060 ExternalInterface, #2051 javascript:, #2137 _self/_top/_parent, #2146 allowNetworking, #2149 fscommand.
const http = require('http'),
  fs = require('fs'),
  path = require('path');
const { chromium } = require('playwright');
const { map, types } = require('./sitesrv.js');
const waiting = new Map(); // case id -> what arrives for it: its report, or the page a link opened
const srv = http.createServer((q, r) => {
  const u = new URL(q.url, 'http://x'),
    done = (id, v) => {
      const w = waiting.get(id);
      if (w) {
        waiting.delete(id);
        w(v);
      }
    };
  const html = (t) => {
    r.writeHead(200, { 'Content-Type': 'text/html' });
    r.end(t);
  };
  let m;
  if (u.pathname === '/page')
    return html(
      `<!DOCTYPE html><title>page</title><script>window.Reflashed={config:{autoplay:"on"}}</script><script src="/reflashed.js"></script><script>window.said=[];function p_DoFSCommand(a,b){if(a==='fs')said.push(b)}</script><embed type="application/x-shockwave-flash" base="." id=p width=300 height=200 src="${u.searchParams.get('src')}" flashvars="${(u.searchParams.get('fv') || '').replace(/&/g, '&amp;')}" ${u.searchParams.get('p') || ''}>`,
    );
  if ((m = /^\/(\w+)\/report$/.exec(u.pathname))) {
    done(
      m[1],
      Object.fromEntries(
        u.searchParams
          .get('m')
          .split(';')
          .filter(Boolean)
          .map((x) => {
            const i = x.indexOf('=');
            return [x.slice(0, i), x.slice(i + 1)];
          }),
      ),
    );
    r.writeHead(200);
    return r.end('ok');
  }
  if ((m = /^\/(\w+)\/opened/.exec(u.pathname))) {
    let b = '';
    q.on('data', (d) => {
      b += d;
    });
    q.on('end', () => {
      done(m[1] + 'o', [q.method, q.url.slice(m[0].length), b]);
      html('<title>opened</title>');
    });
    return;
  }
  const f = map(
    u.pathname.replace(/^\/\w+\/(t|full)\.swf$/, (_, k) =>
      k === 't' ? '/tests/page.swf' : '/tests/full.swf',
    ),
  );
  fs.readFile(f || '/nonexistent', (e, d) => {
    r.writeHead(e ? 404 : 200, {
      'Content-Type': types[path.extname(f || '')] || 'application/octet-stream',
      'Access-Control-Allow-Origin': '*',
    });
    r.end(e ? '' : d);
  });
});
let bad = 0,
  n = 0,
  ids = 0;
const eq = (what, got, want) => {
  n++;
  const a = JSON.stringify(got),
    b = JSON.stringify(want);
  if (a !== b) bad++;
  console.log(a === b ? 'ok  ' : 'FAIL', what, a === b ? '' : `\n  got  ${a}\n  want ${b}`);
};
const wait = (id, ms = 25000) =>
  new Promise((ok) => {
    waiting.set(id, ok);
    setTimeout(() => {
      if (waiting.delete(id)) ok(null);
    }, ms);
  });
(async () => {
  await new Promise((r) => srv.listen(0, r));
  const port = srv.address().port;
  const br = await chromium.launch({
    args: ['--enable-unsafe-swiftshader', '--ignore-gpu-blocklist', '--disable-popup-blocking'],
  });
  // the SWF is on localhost; the page there too, or on 127.0.0.1 (another domain)
  const open = async (id, other, params, fv, swf = 't') => {
    const pg = await (await br.newContext()).newPage();
    pg.on('pageerror', (e) => {
      console.log('pageerror', e.message);
      bad++;
    });
    if (process.env.LOG) pg.on('console', (m) => console.log('[' + id + ']', m.text()));
    await pg.goto(
      `http://${other ? '127.0.0.1' : 'localhost'}:${port}/page?` +
        new URLSearchParams({ src: `http://localhost:${port}/${id}/${swf}.swf`, p: params, fv: fv || '' }),
    );
    return pg;
  };
  const rules = (what, other, params, want) => async () => {
    const id = 'c' + ids++,
      w = wait(id),
      pg = await open(id, other, params),
      got = await w;
    eq(
      what,
      got,
      want &&
        Object.assign(
          {
            available: 'true',
            call: '3',
            callback: 'ok',
            pageDomain: `http://${other ? '127.0.0.1' : 'localhost'}:${port}/`,
            sandbox: 'remote',
            _blank: 'ok',
            _self: 'ok',
            _top: 'ok',
            other: 'ok',
            javascript: 'ok',
            fscommand: 'ok',
          },
          want,
        ),
    );
    await pg.context().close();
  };
  const link = (what, go, want) => async () => {
    const id = 'c' + ids++,
      w = wait(id + 'o'),
      pg = await open(id, false, '', 'go=' + encodeURIComponent(go.replace('@', `/${id}/opened`))),
      got = await w;
    await pg.waitForTimeout(400);
    const pages = pg.context().pages();
    eq(what, [got, pages.length, await pg.title()], want);
    await pg.context().close();
  };
  const js = (what, other, params, want) => async () => {
    const id = 'c' + ids++,
      w = wait(id),
      pg = await open(
        id,
        other,
        params,
        'go=' + encodeURIComponent('_self|javascript:void(window.fromMovie=42)'),
      );
    await w;
    await pg.waitForTimeout(400);
    eq(what, await pg.evaluate(() => window.fromMovie || 0), want);
    await pg.context().close();
  };
  // tools/tests/full.swf: a click for full screen, a key, a second click to leave, another, and the page (as Esc does) leaves
  const full = (what, params, fv, want) => async () => {
    const pg = await open('c' + ids++, false, params, fv, 'full'),
      got = [];
    await pg.waitForFunction(() => window.said.length > 2, null, { timeout: 25000 }).catch(() => {});
    const step = async (f) => {
      await f();
      await pg.waitForTimeout(1500);
      got.push(
        (await pg.evaluate(() => said.splice(0).concat(document.fullscreenElement ? 'FULL' : 'page'))).join(
          '; ',
        ),
      );
    };
    await step(async () => {});
    await step(() => pg.mouse.click(100, 100));
    if (want.length > 2) {
      await step(() => pg.keyboard.press('a'));
      await step(() => pg.mouse.click(100, 100));
      await step(() => pg.mouse.click(100, 100));
      await step(() => pg.evaluate(() => document.exitFullscreen()));
    }
    eq(what, got, want);
    await pg.context().close();
  };
  const W = '1280x720',
    start = (a) => `start normal 300x200 ${a} false; no click #2152; resize 300x200; page`;
  const onOff = (on) => [
    start('true'),
    on,
    'key 65; FULL',
    'event false false normal; asked normal; resize 300x200; page',
    on,
    'event false false normal; resize 300x200; page',
  ];
  const no = {
    call: '2060',
    callback: '2060',
    fscommand: '2149',
    _self: '2137',
    _top: '2137',
    javascript: '2051',
  };
  const cases = [
    rules('same site', false, '', {}),
    rules('same site, never', false, 'allowscriptaccess=never', no),
    rules('other site', true, '', no),
    rules('other site, sameDomain', true, 'allowscriptaccess=sameDomain', no),
    rules('other site, always', true, 'allowscriptaccess=always', {}),
    rules('allowNetworking internal', false, 'allownetworking=internal allowscriptaccess=always', {
      available: 'false',
      call: '2067',
      callback: '2067',
      _blank: '2146',
      _self: '2146',
      _top: '2146',
      other: '2146',
      javascript: '2146',
      fscommand: '2149',
    }),
    link('_blank', '_blank|@/a%20b?q=%2D2&x=1', [['GET', '/a%20b?q=%2D2&x=1', ''], 2, 'page']),
    link('_self', '_self|@?y=1', [['GET', '?y=1', ''], 1, 'opened']),
    link('no window: a new one', '|@', [['GET', '', ''], 2, 'page']),
    link('POST', '_blank|@|a=1%262&b=x+y', [['POST', '', 'b=x+y&a=1%262'], 2, 'page']),
    js('javascript: runs on the page', false, '', 42),
    js('javascript: from another site', true, '', 0),
    full('full screen without allowFullScreen', '', '', [start('false'), 'error #2152; page']),
    full(
      'full screen',
      'allowfullscreen=true',
      '',
      onOff(`event true false fullScreen; asked fullScreen; resize ${W}; FULL`),
    ),
    full(
      'full screen with the keyboard',
      'allowfullscreeninteractive=true',
      'mode=interactive',
      onOff(
        `event true false fullScreenInteractive; asked fullScreenInteractive; accepted; resize ${W}; FULL`,
      ),
    ),
    full('fullScreenSourceRect', 'allowfullscreen=true', 'rect=1', [
      start('true'),
      'resize 200x100; event true false fullScreen; asked fullScreen; FULL',
      'key 65; FULL',
      `resize ${W}; event false false normal; asked normal; resize 300x200; page`,
      'resize 200x100; event true false fullScreen; asked fullScreen; FULL',
      `resize ${W}; event false false normal; resize 300x200; page`,
    ]),
  ];
  const next = async () => {
    for (let c; (c = cases.shift());)
      await c().catch((e) => {
        bad++;
        console.log('FAIL', e.message.split('\n')[0]);
      });
  };
  await Promise.all([next(), next(), next()]);
  console.log(`${n - bad}/${n}`);
  await br.close();
  srv.close();
  process.exit(bad ? 1 : 0);
})();
