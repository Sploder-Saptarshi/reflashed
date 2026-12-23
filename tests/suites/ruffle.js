// Ruffle's SWF tests on the AIR player: each has the trace output Adobe's players print (output.txt).
//   RUFFLE=<ruffle clone> node reflashed/web/ruffle.js [filter regex on the test path] ; get the clone (tests/tests/swfs) from
//   github.com/ruffle-rs/ruffle. Env: PAR (4), OUT=<results json>, V=1 (print differences), WASM, JIT=0, EVERY=n (each nth),
//   LIST=<file with test names>
// Verdicts: PASS; LOOSE (same but for what release players leave out, and the movie's address); MORE (the same, then
// lines from after the test's last tick: Ruffle stops there, the player here goes on); FAIL; STOP (player error).
const http = require('http'),
  fs = require('fs'),
  path = require('path');
const { chromium } = require('playwright');
const R = path.join(__dirname, '../..'),
  T = path.join(process.env.RUFFLE || '/home/user/ruffle-rs/ruffle', 'tests/tests/swfs');
const WASM = process.env.WASM || '/home/user/dl/air/w/pl/air_player.wasm',
  PAR = +process.env.PAR || 4;
const map = (u) => {
  if (u === '/air_player.wasm') return WASM;
  if (u === '/ruffle.html' && process.env.PAGE) return process.env.PAGE;
  if (u.startsWith('/t/')) return path.join(T, path.normalize('/' + u.slice(3)));
  if (/^\/(gles2\.js|gles2_sigs\.json|swfsize\.js|ctxmenu\.(js|css)|vendor\/7css\/[\w.]+)$/.test(u))
    return path.join(R, 'web', u.slice(1));
  if (u === '/gl_extra.json') return path.join(R, 'reflashed/plat/gl_extra.json');
  return path.join(__dirname, path.normalize(u));
};
const types = {
  '.html': 'text/html',
  '.js': 'text/javascript',
  '.wasm': 'application/wasm',
  '.json': 'application/json',
  '.css': 'text/css',
  '.ttf': 'font/ttf',
  '.swf': 'application/x-shockwave-flash',
  '.txt': 'text/plain',
  '.xml': 'text/xml',
  '.png': 'image/png',
  '.jpg': 'image/jpeg',
};
const srv = http.createServer((q, r) =>
  fs.readFile(map(decodeURIComponent(q.url.split('?')[0])), (e, d) => {
    if (e) {
      r.writeHead(404);
      r.end();
      return;
    }
    r.writeHead(200, {
      'Content-Type': types[path.extname(q.url.split('?')[0])] || 'application/octet-stream',
      'Content-Length': d.length,
    });
    r.end(d);
  }),
);
// the few TOML forms the tests use
const toml = (s) => {
  const o = {};
  let cur = o;
  const at = (root, keys) => {
    for (const k of keys) {
      if (Array.isArray(root[k])) root = root[k][root[k].length - 1];
      else root = root[k] = root[k] || {};
    }
    return root;
  };
  const split = (k) => (k.match(/"[^"]*"|[^.\s]+/g) || []).map((x) => x.replace(/"/g, ''));
  for (const raw of s.replace(/=\s*\[\s*\n([\s\S]*?)\]/g, (m) => m.replace(/\n/g, ' ')).split(/\r?\n/)) {
    const l = raw.trim();
    let m;
    if (!l || l[0] === '#') continue;
    if ((m = l.match(/^\[\[(.*)\]\]/))) {
      const k = split(m[1]),
        last = k.pop(),
        p = at(o, k);
      (p[last] = p[last] || []).push((cur = {}));
      continue;
    }
    if ((m = l.match(/^\[(.*)\]/))) {
      cur = at(o, split(m[1]));
      continue;
    }
    if ((m = l.match(/^([\w."-]+)\s*=\s*(.*)$/))) {
      const k = split(m[1]),
        last = k.pop();
      let v = m[2];
      if (!/^["'[{]/.test(v)) v = v.replace(/#.*/, '').trim();
      else if (/^"/.test(v)) v = v.replace(/^("(?:[^"\\]|\\.)*").*/, '$1');
      try {
        v = JSON.parse(v);
      } catch (e) {
        const w = v.match(/width\s*=\s*(\d+).*height\s*=\s*(\d+)(?:.*scale_factor\s*=\s*([\d.]+))?/);
        v = w ? [+w[1], +w[2], +w[3] || 1] : v;
      }
      at(cur, k)[last] = v;
    }
  }
  return o;
};
const zlib = require('zlib');
const fpsOf = (b) => {
  try {
    let d = b.subarray(8);
    if (b[0] === 67) d = zlib.inflateSync(d, { finishFlush: zlib.constants.Z_SYNC_FLUSH });
    else if (b[0] === 90) return 0;
    const o = Math.ceil((5 + 4 * (d[0] >> 3)) / 8);
    return d[o + 1] + d[o] / 256;
  } catch (e) {
    return 0;
  }
};
const norm = (s) =>
  s
    .replace(/^\uFEFF/, '')
    .replace(/\r\n?/g, '\n')
    .trimEnd();
// what release players print differently from the debugger the outputs come from: no text after "Error #NNNN" and no stack, no
// warnings; Ruffle prints a lone surrogate as three characters
const strip = (s) =>
  s
    .replace(/\ufffd+/g, '\ufffd')
    .replace(/http:\/\/localhost:\d+\/t\/(?:[\w.%-]+\/)*/g, 'file:///')
    .replace(/\bstatus([=: ]+)200\b/g, 'status$10')
    .replace(/^Warning: [^\n]*\n?/gm, '')
    .replace(/^(?:Parameters of primitive types are no longer coerced|In strict mode)[^\n]*\n?/gm, '')
    .replace(/\uFFFD{3}/g, '\uFFFD')
    .replace(/(Error #\d+)(: |\b)[^\n]*/g, '$1')
    .replace(/^\s+at [^\n]*\n?/gm, '');
function list() {
  const out = [];
  (function walk(d) {
    const e = fs.readdirSync(d);
    if (e.includes('test.toml')) {
      const c = toml(fs.readFileSync(path.join(d, 'test.toml'), 'utf8')),
        rel = path.relative(T, d);
      const subs = c.subtests ? Object.entries(c.subtests) : [['', {}]];
      let pick = subs;
      if (subs.length > 1 && subs.every(([n]) => /^fp\d+$/.test(n)))
        pick = [subs.sort((a, b) => +b[0].slice(2) - +a[0].slice(2))[0]]; // the newest player's output
      for (const [n, s] of pick) {
        const m = { ...c, ...s, player_options: { ...c.player_options, ...s.player_options } };
        const f = path.join(d, m.output_path || 'output.txt'),
          swf = path.join(d, m.swf_path || 'test.swf');
        if (!fs.existsSync(f) || !fs.existsSync(swf)) continue;
        const ij = path.join(d, m.input_path || 'input.json');
        out.push({
          name: rel + (n ? '#' + n : ''),
          dir: d,
          url: 't/' + path.relative(T, swf).split(path.sep).map(encodeURIComponent).join('/'),
          swf,
          ticks: +m.num_ticks || 1,
          tickRate: +m.tick_rate || 0,
          expect: norm(fs.readFileSync(f, 'utf8')),
          input: fs.existsSync(ij) ? ij : null,
          approx: m.approximations,
          size: m.player_options.viewport_dimensions,
          air: m.player_options.runtime === 'AIR',
          known: !!m.known_failure,
          sols: Object.entries(m.shared_objects || {})
            .map(([k, x]) => [k, path.join(d, x.load + '.sol')])
            .filter(([, p]) => fs.existsSync(p)), // shared objects there from the start
          load: Object.values(s.shared_objects || {}).some((x) => x.load), // starts with the shared objects of a first run
          fetchLog: !!m.log_fetch,
          sockets: fs.existsSync(path.join(d, 'socket.json'))
            ? JSON.parse(fs.readFileSync(path.join(d, 'socket.json'), 'utf8'))
            : null,
          pv: m.player_options.version,
        });
      }
    } else
      for (const x of e.sort()) {
        const p = path.join(d, x);
        if (fs.statSync(p).isDirectory()) walk(p);
      }
  })(T);
  return out;
}
// a form's boundary and the player's User-Agent are of no interest
const canon = (s) => s.replace(/-{10,}[A-Za-z0-9]{20,40}(?=--|\\r|\r|\n|$)/gm, '----------BOUNDARY');
const near = (a, b, x) => {
  // approximations: numbers within epsilon / max_relative
  if (!x) return false;
  const A = a.split('\n'),
    B = b.split('\n');
  if (A.length !== B.length) return false;
  const num = /[-+]?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?/gi,
    eps = Math.max(+x.epsilon || 0, 1e-15),
    rel = Math.max(+x.max_relative || 0, 1e-15);
  return A.every((l, i) => {
    if (l === B[i]) return true;
    if (l.replace(num, '#') !== B[i].replace(num, '#')) return false;
    const p = l.match(num) || [],
      q = B[i].match(num) || [];
    return p.every(
      (v, j) =>
        Math.abs(v - q[j]) <= eps || Math.abs(v - q[j]) <= rel * Math.max(Math.abs(v), Math.abs(q[j])),
    );
  });
};
// getStackTrace() of a movie below SWF 18 is null in release players
const same = (a, b) => {
  const A = strip(a).split('\n'),
    B = strip(b).split('\n');
  return (
    A.length === B.length &&
    A.every(
      (l, i) =>
        l === B[i] ||
        (l.endsWith('null') &&
          B[i].startsWith(l.slice(0, -4)) &&
          /^\w*Error\b/.test(B[i].slice(l.length - 4))),
    )
  );
};
// the expected lines, and every line after them came once the test's ticks were over
const more = (r, t) => {
  const n = t.expect.split('\n').length,
    o = r.out.split('\n');
  return (
    !t.input &&
    !r.err &&
    o.length > n &&
    same(o.slice(0, n).join('\n'), t.expect) &&
    r.late !== null &&
    r.late <= n
  );
};
(async () => {
  await new Promise((r) => srv.listen(0, r));
  const base = `http://localhost:${srv.address().port}`;
  let tests = list();
  const re = process.argv[2] && new RegExp(process.argv[2]);
  if (re) tests = tests.filter((t) => re.test(t.name));
  if (process.env.LIST) {
    const s = new Set(fs.readFileSync(process.env.LIST, 'utf8').split('\n'));
    tests = tests.filter((t) => s.has(t.name));
  }
  if (process.env.EVERY) tests = tests.filter((t, i) => i % +process.env.EVERY === 0);
  const br = await chromium.launch({
    ...(process.env.CHROME ? { executablePath: process.env.CHROME } : {}),
    args: [
      '--use-gl=angle',
      '--use-angle=swiftshader',
      '--enable-unsafe-swiftshader',
      '--ignore-gpu-blocklist',
      '--autoplay-policy=no-user-gesture-required',
      '--mute-audio',
    ],
  });
  const res = [];
  let i = 0;
  const t00 = Date.now();
  const save = () =>
    fs.writeFileSync(
      process.env.OUT || '/tmp/ruffle.json',
      JSON.stringify(
        res.slice().sort((a, b) => (a.name < b.name ? -1 : 1)),
        null,
        1,
      ),
    );
  await Promise.all(
    Array.from({ length: PAR }, async () => {
      let pg = null,
        used = 0;
      while (i < tests.length) {
        const t = tests[i++];
        if (!pg || used >= 40) {
          if (pg)
            await pg
              .context()
              .close()
              .catch(() => {});
          pg = await (
            await br.newContext({ timezoneId: 'Asia/Kathmandu', screen: { width: 1536, height: 864 } })
          ).newPage();
          used = 0;
          await pg.goto(base + '/ruffle.html');
        }
        used++;
        const job = {
          url: t.url,
          fetchLog: t.fetchLog,
          sockets: t.sockets,
          ticks: t.ticks,
          expect: t.expect,
          size: t.size,
          load: t.load && !t.sols.length,
          sols: t.sols.map(([k, p]) => [k, fs.readFileSync(p, 'base64')]),
          file: /localWithFile/.test(t.expect),
          input: t.input ? JSON.parse(fs.readFileSync(t.input, 'utf8')) : null,
          fps: t.tickRate ? 1000 / t.tickRate : fpsOf(fs.readFileSync(t.swf)),
          jit: process.env.JIT !== '0',
        };
        let r;
        try {
          r = await Promise.race([
            pg.evaluate((j) => run(j), job),
            new Promise((_, no) => setTimeout(() => no(new Error('hang')), +process.env.HANG || 90000)),
          ]);
        } catch (e) {
          r = { out: '', other: [], err: e.message.slice(0, 200), ms: 0 };
          pg.context()
            .close()
            .catch(() => {});
          pg = null;
        }
        if (t.fetchLog) {
          r.out = canon(r.out);
          t.expect = canon(t.expect);
        }
        const v =
          r.out === t.expect || near(r.out, t.expect, t.approx)
            ? 'PASS'
            : r.err
              ? 'STOP'
              : same(r.out, t.expect) || near(strip(r.out), strip(t.expect), t.approx)
                ? 'LOOSE'
                : more(r, t)
                  ? 'MORE'
                  : 'FAIL';
        if (v === 'STOP' || r.err) used = 99;
        res.push({
          name: t.name,
          v,
          err: r.err,
          ms: r.ms,
          known: t.known,
          air: t.air,
          input: !!t.input,
          fetchLog: t.fetchLog,
          pv: t.pv,
          ...(v === 'PASS'
            ? {}
            : { out: r.out.slice(0, 4e6), dir: t.dir, expect: t.expect.slice(0, 4e6), other: r.other }),
        });
        if (process.env.V || process.env.PROGRESS) console.log(v, t.name, r.ms, r.err || '');
        if (process.env.V && v !== 'PASS') {
          fs.writeFileSync('/tmp/_a', t.expect + '\n');
          fs.writeFileSync('/tmp/_b', r.out + '\n');
          const d = require('child_process').spawnSync('diff', ['/tmp/_a', '/tmp/_b'], {
            encoding: 'utf8',
          }).stdout;
          console.log(
            d
              .split('\n')
              .slice(0, +process.env.V > 1 ? +process.env.V : 20)
              .join('\n'),
          );
        }
        if (res.length % 100 === 0) {
          save();
          console.log(
            `${res.length}/${tests.length} ${Math.round((Date.now() - t00) / 1000)}s ` +
              JSON.stringify(res.reduce((a, r) => ((a[r.v] = (a[r.v] || 0) + 1), a), {})),
          );
        }
      }
      if (pg)
        await pg
          .context()
          .close()
          .catch(() => {});
    }),
  );
  await br.close();
  srv.close();
  save();
  console.log(
    `${res.length} tests ` + JSON.stringify(res.reduce((a, r) => ((a[r.v] = (a[r.v] || 0) + 1), a), {})),
  );
  process.exit(0); // the hang timers would keep Node waiting
})();
