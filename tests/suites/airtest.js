// Headless Chromium test for the AIR player: node reflashed/web/airtest.js <swf> [out.png]
// Prints the stage pixel at PX (default 160,120 from the top left) once frames run (st3d.swf: [26,153,51,255]).
// Env: WASM=<air_player.wasm> (default /home/user/dl/air/w/pl/air_player.wasm), TESTDIR=<dir with SWFs>,
//      WAIT=ms (default 20000), QS=extra query (e.g. &trace=1, &flashvars=role%3Drecv), LOG=1 (print the page log),
//      PAGE2=<swf>&<query> (a second player in another tab), DPR=n (devicePixelRatio of the page).
const http = require('http'),
  fs = require('fs'),
  path = require('path');
const { chromium } = require('playwright');
const R = path.join(__dirname, '../..'),
  swf = process.argv[2] || 'st3d.swf',
  out = process.argv[3];
const PXY = (process.env.PX || '160,120').split(',').map(Number); // stage point to sample, from the top left (the Flash 32 test's point)
const WASM = process.env.WASM || '/home/user/dl/air/w/pl/air_player.wasm';
const map = (u) => {
  if (u === '/air_player.wasm') return WASM;
  if (u.startsWith('/tests/'))
    return path.join(process.env.TESTDIR || path.join(R, 'tools/tests'), u.slice(7));
  if (/^\/(gles2\.js|gles2_sigs\.json|swfsize\.js|ctxmenu\.(js|css)|vendor\/7css\/[\w.]+)$/.test(u))
    return path.join(R, 'web', u.slice(1));
  if (u === '/gl_extra.json') return path.join(R, 'reflashed/plat/gl_extra.json');
  return path.join(__dirname, u === '/' ? 'air.html' : u.slice(1));
};
const types = {
  '.html': 'text/html',
  '.js': 'text/javascript',
  '.wasm': 'application/wasm',
  '.json': 'application/json',
  '.swf': 'application/x-shockwave-flash',
  '.css': 'text/css',
  '.ttf': 'font/ttf',
};
const srv = http.createServer((q, r) => {
  // report?m=<text> (relative to the SWF): test SWFs that report results by loading a URL (tools/tests/hx/align.hx)
  if (/\/report\?/.test(q.url)) {
    console.log('REPORT: ' + new URLSearchParams(q.url.split('?')[1]).get('m'));
    r.writeHead(200);
    r.end('ok');
    return;
  }
  const f = map(decodeURIComponent(q.url.split('?')[0]));
  fs.readFile(f, (e, d) => {
    if (e) {
      r.writeHead(404);
      r.end();
      return;
    }
    r.writeHead(200, { 'Content-Type': types[path.extname(f)] || 'application/octet-stream' });
    r.end(d);
  });
});
(async () => {
  await new Promise((r) => srv.listen(0, r));
  const base = `http://localhost:${srv.address().port}`;
  const br = await chromium.launch({
    ...(process.env.CHROME ? { executablePath: process.env.CHROME } : {}),
    args: [
      '--use-gl=angle',
      '--use-angle=swiftshader',
      '--enable-unsafe-swiftshader',
      '--ignore-gpu-blocklist',
      '--autoplay-policy=no-user-gesture-required',
      '--js-flags=--stack-size=' + (process.env.STACKSIZE || 60000),
    ],
  });
  const pg = await (
    await br.newContext(process.env.DPR ? { deviceScaleFactor: +process.env.DPR } : {})
  ).newPage();
  pg.on('console', (m) => {
    if (process.env.LOG || /^EIREPORT|^LCREPORT/.test(m.text())) console.log('[page] ' + m.text());
  });
  if (process.env.INIT) await pg.addInitScript({ path: process.env.INIT }); // INIT=file.js: page script run first (tools/tests/eitest_init.js)
  pg.on('pageerror', (e) => console.log('[pageerror] ' + e.message));
  const t0 = Date.now();
  await pg.goto(`${base}/air.html?swf=/tests/${swf}&test=1&log=0${process.env.QS || ''}`);
  // PAGE2=<swf and query>: a second player in another tab of the same browser (LocalConnection between players)
  if (process.env.PAGE2) {
    const p2 = await pg.context().newPage();
    p2.on('console', (m) => {
      if (process.env.LOG || /^EIREPORT|^LCREPORT/.test(m.text())) console.log('[page2] ' + m.text());
    });
    if (process.env.INIT) await p2.addInitScript({ path: process.env.INIT });
    await p2.goto(`${base}/air.html?swf=/tests/${process.env.PAGE2}&test=1&log=0`);
  }
  // CLICK=x,y[,right|middle] / DRAG=x1,y1,x2,y2 / MOVE=x,y: mouse input on the canvas (CSS pixels from its top left),
  // once the player has drawn a few frames; the pixel check then starts over (MOUSEWAIT ms later, default 1500)
  // RESIZE=w,h: once running, the player's element takes that CSS size (air.js player.resize)
  // RELOAD=1: once running, reload the page (what the movie saved, SharedObjects, must come back)
  if (process.env.RELOAD) {
    await pg.waitForFunction(() => window.player && window.player.frames > 10, null, { timeout: 30000 });
    await pg.waitForTimeout(1500);
    console.log('reload');
    await pg.reload();
  }
  if (process.env.RESIZE) {
    await pg.waitForFunction(() => window.player && window.player.frames > 10, null, { timeout: 30000 });
    const [rw, rh] = process.env.RESIZE.split(',').map(Number);
    await pg.evaluate(([w, h]) => window.player.resize(w, h), [rw, rh]);
    await pg.waitForTimeout(1000);
  }
  if (process.env.CLICK || process.env.DRAG || process.env.MOVE || process.env.WHEEL) {
    await pg.waitForFunction(() => window.player && window.player.frames > 10, null, { timeout: 30000 });
    await pg.waitForTimeout(+process.env.MOUSEAT || 500);
    const bb = await pg.locator('#stage').boundingBox();
    if (process.env.MOVE) {
      const [mx, my] = process.env.MOVE.split(',').map(Number);
      await pg.mouse.move(bb.x + mx, bb.y + my, { steps: 4 });
    }
    if (process.env.WHEEL) {
      const [wx, wy, wd] = process.env.WHEEL.split(',').map(Number);
      await pg.mouse.move(bb.x + wx, bb.y + wy);
      await pg.mouse.wheel(0, wd);
    } // WHEEL=x,y,deltaY (100 = a notch down)
    // CLICK may list several clicks, 'x,y[,button][,waitms];...' (each wait before the next click, default 3000)
    if (process.env.CLICK)
      for (const c of process.env.CLICK.split(';')) {
        const [cx, cy, b, w] = c.split(',');
        await pg.mouse.click(bb.x + +cx, bb.y + +cy, { button: b || 'left' });
        await pg.waitForTimeout(+w || 0);
      }
    if (process.env.TYPE) {
      await pg.keyboard.type(process.env.TYPE, { delay: 120 });
      await pg.waitForTimeout(500);
    } // TYPE=text: typed after the clicks
    if (process.env.DRAG) {
      const [x1, y1, x2, y2] = process.env.DRAG.split(',').map(Number);
      await pg.mouse.move(bb.x + x1, bb.y + y1);
      await pg.mouse.down();
      await pg.mouse.move(bb.x + x2, bb.y + y2, { steps: 8 });
      await pg.mouse.up();
    }
    await pg.waitForTimeout(+process.env.MOUSEWAIT || 1500);
    // after a right CLICK: print the context menu's items; MENUPICK=<label> clicks the item with that text
    if (process.env.CLICK && /right/.test(process.env.CLICK)) {
      console.log(
        'menu:',
        JSON.stringify(
          await pg.evaluate(() => {
            const h = document.getElementById('flash-ctxmenu-host'),
              m = h && h.shadowRoot.firstChild;
            return m
              ? [...m.querySelectorAll('li')].map((l) =>
                  l.getAttribute('role') === 'separator'
                    ? '|'
                    : (l.getAttribute('aria-disabled') ? '-' : '') +
                      (l.querySelector(':scope > button, :scope > label') || l.firstChild).textContent +
                      (l.querySelector(':scope > input:checked') ? '*' : ''),
                )
              : null;
          }),
        ),
      );
      if (process.env.MENUPICK) {
        await pg.evaluate((t) => {
          for (const l of (
            (document.getElementById('flash-ctxmenu-host') || {}).shadowRoot || document
          ).querySelectorAll('li'))
            if (l.textContent === t) {
              (l.querySelector('button,label') || l).click();
              return;
            }
        }, process.env.MENUPICK);
        await pg.waitForTimeout(+process.env.MOUSEWAIT || 1500);
        console.log('menu pick:', await pg.evaluate(() => document.getElementById('stage').dataset.menu));
      }
    }
    if (process.env.MOVE)
      console.log('cursor:', await pg.evaluate(() => document.getElementById('stage').style.cursor));
  }
  let px = null,
    st = null,
    greenAt = null;
  // MEMLOG=ms,n: n samples ms apart of the wasm memory and the JS heap (leaks: the wasm memory keeps growing)
  if (process.env.MEMLOG) {
    const [ms, n] = process.env.MEMLOG.split(',').map(Number);
    await pg.waitForFunction(() => window.player && window.player.frames > 2, null, { timeout: 60000 });
    const cdp = await pg.context().newCDPSession(pg);
    await cdp.send('Performance.enable');
    for (let i = 0; i < n; i++) {
      await pg.waitForTimeout(ms);
      const m = await pg.evaluate(() => [
        window.player.frames,
        window.player.host.memBytes(),
        performance.memory ? performance.memory.usedJSHeapSize : 0,
        window.player.error,
      ]);
      const pm = Object.fromEntries(
        (await cdp.send('Performance.getMetrics')).metrics.map((x) => [x.name, x.value]),
      );
      console.log(
        `mem: t=${(((i + 1) * ms) / 1000).toFixed(0)}s frames=${m[0]} wasm=${(m[1] / 1048576).toFixed(0)}MB jsheap=${(m[2] / 1048576).toFixed(1)}MB jsheapTotal=${(pm.JSHeapTotalSize / 1048576).toFixed(1)}MB${m[3] ? ' error=' + m[3] : ''}`,
      );
    }
  }
  // HOLD=key+key:sec: hold keys down for that long, repeating the last one as a keyboard does (after 500 ms, 30 a second)
  if (process.env.HOLD) {
    const [ks, sec] = process.env.HOLD.split(':'),
      keys = ks.split('+');
    for (const k of keys) await pg.keyboard.down(k);
    const t1 = Date.now();
    await pg.waitForTimeout(500);
    while (Date.now() - t1 < sec * 1000) {
      await pg.keyboard.down(keys[keys.length - 1]);
      await pg.waitForTimeout(33);
    }
    await pg.screenshot({ path: out.replace(/\.png$/, '_hold.png') });
    for (const k of keys) await pg.keyboard.up(k);
  }
  // KEYAT=sec:key,sec:key: press keys (KeyboardEvent key names) that many seconds after the player starts
  if (process.env.KEYAT) {
    await pg.waitForFunction(() => window.player && window.player.frames > 2, null, { timeout: 60000 });
    const t1 = Date.now();
    for (const it of process.env.KEYAT.split(',')) {
      const [sec, k] = it.split(':');
      const w = +sec * 1000 - (Date.now() - t1);
      if (w > 0) await pg.waitForTimeout(w);
      await pg.keyboard.press(k, { delay: 80 });
      console.log('key', k, 'at', ((Date.now() - t1) / 1000).toFixed(1) + 's');
    }
  }
  // PERF=ms: frames per second over that window, once running (after WARM ms, default 2000)
  if (process.env.PERF) {
    await pg.waitForFunction(() => window.player && window.player.frames > 2, null, { timeout: 60000 });
    await pg.waitForTimeout(+process.env.WARM || 2000);
    let cdp = null;
    if (process.env.PROF) {
      cdp = await pg.context().newCDPSession(pg);
      await cdp.send('Profiler.enable');
      await cdp.send('Profiler.setSamplingInterval', { interval: 500 });
      await cdp.send('Profiler.start');
    }
    const f0 = await pg.evaluate(() => [window.player.frames, performance.now(), window.player.busyMs]);
    await pg.waitForTimeout(+process.env.PERF);
    const f1 = await pg.evaluate(() => [
      window.player.frames,
      performance.now(),
      performance.memory ? performance.memory.usedJSHeapSize : 0,
      window.player.host && window.player.host.memBytes ? window.player.host.memBytes() : 0,
      window.player.busyMs,
    ]);
    if (cdp) {
      const { profile } = await cdp.send('Profiler.stop');
      fs.writeFileSync(process.env.PROF, JSON.stringify(profile));
      console.log('profile:', process.env.PROF);
    }
    console.log(
      'perf: fps',
      (((f1[0] - f0[0]) * 1000) / (f1[1] - f0[1])).toFixed(1),
      'busy',
      ((f1[4] - f0[2]) / (f1[0] - f0[0])).toFixed(2),
      'ms/frame',
      ((100 * (f1[4] - f0[2])) / (f1[1] - f0[1])).toFixed(0) + '%',
      'wasm memory',
      (f1[3] / 1048576).toFixed(0),
      'MB',
    );
  }
  while (Date.now() - t0 < (+process.env.WAIT || 20000)) {
    await pg.waitForTimeout(500);
    st = await pg.evaluate((PX) => {
      const p = window.player;
      if (!p) return null;
      let c = null;
      if (p.gl && p.frames > 2) {
        const g = p.gl,
          a = new Uint8Array(4),
          rf = g.getParameter(g.READ_FRAMEBUFFER_BINDING);
        g.bindFramebuffer(g.READ_FRAMEBUFFER, null);
        g.readPixels(PX[0], p.canvas.height - 1 - PX[1], 1, 1, g.RGBA, g.UNSIGNED_BYTE, a);
        g.bindFramebuffer(g.READ_FRAMEBUFFER, rf);
        c = Array.from(a);
      }
      return {
        frames: p.frames,
        error: p.error,
        px: c,
        size: [p.canvas.width, p.canvas.height],
        gl:
          p.host && p.host.stats
            ? (() => {
                try {
                  return p.host.stats();
                } catch (e) {
                  return null;
                }
              })()
            : null,
      };
    }, PXY);
    if (st && st.error) break;
    if (st && st.px && greenAt === null && st.px[1] > 150 && st.px[0] < 100 && st.px[2] < 100) {
      greenAt = Date.now() - t0;
      console.log('green at', greenAt, 'ms');
    }
    if (st && st.px && st.px.some((v, i) => i < 3 && v)) {
      px = st.px;
      if (Date.now() - t0 > (+process.env.SETTLE || 3000)) break;
    }
  }
  if (process.env.FBREAD)
    console.log(
      'fb:',
      JSON.stringify(
        await pg.evaluate((PX) => {
          const p = window.player,
            g = p.gl,
            f = p.host.stats().fb && p.host.stats().fb();
          if (!f) return 'no fb';
          const a = new Uint8Array(4),
            rf = g.getParameter(g.READ_FRAMEBUFFER_BINDING);
          g.bindFramebuffer(g.READ_FRAMEBUFFER, f);
          g.readPixels(PX[0], p.canvas.height - 1 - PX[1], 1, 1, g.RGBA, g.UNSIGNED_BYTE, a);
          const st = g.checkFramebufferStatus(g.READ_FRAMEBUFFER);
          g.bindFramebuffer(g.READ_FRAMEBUFFER, rf);
          return [Array.from(a), st, g.getError()];
        }, PXY),
      ),
    );
  console.log('state:', JSON.stringify(st), 'time', Date.now() - t0, 'ms');
  console.log('px:', JSON.stringify(px || (st && st.px)));
  if (process.env.EVALEND)
    console.log(
      'evalend:',
      await pg.evaluate((e) => {
        try {
          return String((0, eval)(e));
        } catch (x) {
          return 'error: ' + x.message;
        }
      }, process.env.EVALEND),
    );
  if (out) await pg.locator('#stage').screenshot({ path: out });
  if (process.env.PAGESHOT) await pg.screenshot({ path: process.env.PAGESHOT });
  if (process.env.LOG) {
    const l = await pg.evaluate(() => window.player && window.player.log.join('\n'));
    console.log(l);
  }
  if (process.env.GLLOG)
    console.log(await pg.evaluate(() => (window.player.host.stats().log || []).join('\n')));
  await br.close();
  srv.close();
})();
