// Publishes Chromium's fake camera and microphone to an RTMP server and reads the stream back with ffmpeg (docs/HOWTO.md, Session 88):
//   node tools/tests/publish/run.js [nelly|speex|h264|main]     Env: WASM, OUT (folder for the .flv), NOENC=1 (a browser without VideoEncoder)
// Needs the server on localhost:19350 (npx node-media-server does) and: node tools/socketproxy.js --allow localhost:19350
const http = require('http'),
  fs = require('fs'),
  path = require('path'),
  cp = require('child_process'),
  { chromium } = require('playwright');
const { map, types } = require('../../../reflashed/web/sitesrv.js'),
  codec = process.argv[2] || 'nelly',
  OUT = process.env.OUT || '.';
const page = `<body style="margin:0"><script>${process.env.NOENC ? 'delete window.VideoEncoder;' : ''}window.Reflashed={config:{autoplay:'on',camera:'allow',socketProxy:'ws://127.0.0.1:8181/{host}/{port}?tls={tls}'}}</script><script src=/reflashed.js></script>
<reflashed-player id=p flashvars="codec=${codec}" style="display:block;width:550px;height:400px" allowscriptaccess=always></reflashed-player><script>customElements.whenDefined('reflashed-player').then(()=>p.load('/t.swf'))</script>`;
const srv = http.createServer((q, r) => {
  const u = new URL(q.url, 'http://x').pathname;
  if (u === '/') {
    r.writeHead(200, { 'Content-Type': 'text/html' });
    return r.end(page);
  }
  const f = u === '/t.swf' ? path.join(__dirname, 'publish.swf') : map(u);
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
      '--use-fake-device-for-media-stream',
      '--use-fake-ui-for-media-stream',
    ],
  });
  const pg = await br.newPage();
  pg.on('console', (m) => {
    const t = m.text();
    if (!/GL Driver/.test(t)) console.log(t.slice(0, 160));
  });
  pg.on('pageerror', (e) => console.log('ERR', e.message));
  await pg.goto(`http://localhost:${srv.address().port}/`);
  await pg.waitForTimeout(5000);
  const out = path.join(OUT, codec + '.flv');
  await new Promise((ok) =>
    cp.execFile(
      'timeout',
      [
        '20',
        'ffmpeg',
        '-y',
        '-loglevel',
        'error',
        '-t',
        '6',
        '-i',
        'rtmp://localhost:19350/live/test' + codec,
        '-c',
        'copy',
        out,
      ],
      (e, a, b) => {
        console.log('ffmpeg', b || 'ok');
        ok();
      },
    ),
  );
  console.log(
    cp.spawnSync('ffprobe', [
      '-v',
      'error',
      '-count_frames',
      '-show_entries',
      'stream=codec_name,profile,level,width,height,sample_rate,nb_read_frames',
      '-of',
      'compact',
      out,
    ]).stdout + '',
  );
  await br.close();
  srv.close();
});
