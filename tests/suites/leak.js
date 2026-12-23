// leak.js [movie.swf ...]: after destroy() nothing may keep a player (its wasm memory is 128 MB or more): each movie is played and
// destroyed three times, and all of the players must be collected. WASM=<player>
const http = require('http'),
  fs = require('fs'),
  path = require('path'),
  { chromium } = require('playwright'),
  { map, types } = require('../../reflashed/web/sitesrv.js');
const T = __dirname,
  movies =
    process.argv.length > 2
      ? process.argv.slice(2)
      : ['as3.swf', 'click.swf', 'cursor.swf', 'capture.swf'].map((f) => path.join(T, f));
const srv = http.createServer((q, r) => {
  const u = new URL(q.url, 'http://x').pathname;
  if (u === '/') {
    r.writeHead(200, { 'Content-Type': 'text/html' });
    return r.end(
      '<script>window.Reflashed={config:{autoplay:"on"}}</script><script src=/reflashed.js></script><reflashed-player id=p style="display:block;width:400px;height:300px"></reflashed-player>',
    );
  }
  const f = u.startsWith('/m/') ? movies[+u.slice(3, -4)] : map(u);
  fs.readFile(f || '/x', (e, d) => {
    r.writeHead(e ? 404 : 200, {
      'Content-Type': types[path.extname(f || '')] || 'application/octet-stream',
    });
    r.end(e ? '' : d);
  });
});
srv.listen(0, async () => {
  const br = await chromium.launch({
    args: [
      '--enable-unsafe-swiftshader',
      '--ignore-gpu-blocklist',
      '--autoplay-policy=no-user-gesture-required',
      '--js-flags=--expose-gc',
    ],
  });
  let bad = 0;
  for (let i = 0; i < movies.length; i++) {
    const pg = await br.newPage();
    await pg.goto(`http://localhost:${srv.address().port}/`);
    const left = await pg.evaluate(async (i) => {
      const wait = (ms) => new Promise((k) => setTimeout(k, ms)),
        refs = [];
      await customElements.whenDefined('reflashed-player');
      const p = document.getElementById('p');
      for (let k = 0; k < 3; k++) {
        await p.load(`/m/${i}.swf`);
        while (p.state !== 'running') await wait(50);
        await wait(1200);
        p.instance.player.host && refs.push(new WeakRef(p.instance.player.host));
        p.destroy();
      }
      for (let k = 0; k < 20 && refs.some((r) => r.deref()); k++) {
        await wait(100);
        window.gc();
      }
      return refs.filter((r) => r.deref()).length;
    }, i);
    console.log(
      left ? 'FAIL' : 'ok  ',
      path.basename(movies[i]),
      left ? left + ' of 3 players still held' : '',
    );
    bad += !!left;
    await pg.close();
  }
  await br.close();
  srv.close();
  process.exit(bad ? 1 : 0);
});
