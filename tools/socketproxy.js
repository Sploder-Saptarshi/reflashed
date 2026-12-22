#!/usr/bin/env node
// WebSocket -> TCP proxy for Flash sockets (Socket, XMLSocket, SecureSocket, RTMP): a page cannot open TCP connections, so
// the player opens a WebSocket here and this passes the bytes on. No packages needed.
//   node tools/socketproxy.js [--listen 8181] [--host 127.0.0.1] --allow game.example.com:9339,843 [--allow '*.example.com:*'] [--origin https://site]
// Then: AIRPlayer.start(canvas, { socketProxy: 'ws://127.0.0.1:8181/{host}/{port}?tls={tls}' }), or the element's
// socket-proxy attribute. Only what --allow names can be reached (a pattern host:port[,port...]; * for any), else anyone
// could use the proxy to look around your network; --origin (repeatable) limits which sites may use it.
// websockify works too, for one server each: socketProxy: [{ host, port, proxyUrl: 'ws://...' }].
'use strict';
const http = require('http'), net = require('net'), tls = require('tls'), crypto = require('crypto');
function parse(argv) {
  const o = { listen: 8181, host: '127.0.0.1', allow: [], origin: [], quiet: false, max: 256 };
  for (let i = 0; i < argv.length; i++) {
    const k = argv[i].replace(/^--/, ''), v = () => { if (++i >= argv.length) throw new Error(`--${k} needs a value`); return argv[i]; };
    if (k === 'listen' || k === 'max') o[k] = +v(); else if (k === 'host') o.host = v(); else if (k === 'quiet') o.quiet = true;
    else if (k === 'allow') { const m = /^(.+):([\d,*-]+)$/.exec(v()); if (!m) throw new Error('--allow host:port'); o.allow.push({ host: m[1].toLowerCase(), ports: m[2].split(',') }); }
    else if (k === 'origin') o.origin.push(v()); else throw new Error('unknown option ' + argv[i]);
  }
  return o;
}
const hostOk = (p, h) => p === '*' || p === h || (p.startsWith('*.') && h.endsWith(p.slice(1)));
const portOk = (ps, n) => ps.some((p) => { if (p === '*') return true; const [a, b] = p.split('-'); return n >= +a && n <= +(b ?? a); });

// frames of RFC 6455: the client's are masked, ours are not
const frame = (op, d) => {
  const n = d.length, h = n < 126 ? Buffer.from([0x80 | op, n]) : n < 65536 ? Buffer.from([0x80 | op, 126, n >> 8, n & 255]) : Buffer.alloc(10);
  if (n >= 65536) { h[0] = 0x80 | op; h[1] = 127; h.writeUInt32BE(n / 2 ** 32 | 0, 2); h.writeUInt32BE(n >>> 0, 6); }
  return Buffer.concat([h, d]);
};
function reader(onFrame, fail) {
  let buf = Buffer.alloc(0);
  return (d) => {
    buf = buf.length ? Buffer.concat([buf, d]) : d;
    for (;;) {
      if (buf.length < 2) return;
      let n = buf[1] & 127, p = 2; if (!(buf[1] & 128)) return fail('unmasked frame');
      if (n === 126) { if (buf.length < 4) return; n = buf.readUInt16BE(2); p = 4; } else if (n === 127) { if (buf.length < 10) return; if (buf.readUInt32BE(2)) return fail('frame too long'); n = buf.readUInt32BE(6); p = 10; }
      if (n > 1 << 26) return fail('frame too long');
      if (buf.length < p + 4 + n) return;
      const m = buf.subarray(p, p + 4), b = Buffer.from(buf.subarray(p + 4, p + 4 + n)); for (let i = 0; i < n; i++) b[i] ^= m[i & 3];
      const op = buf[0] & 15; buf = buf.subarray(p + 4 + n); onFrame(op, b);
    }
  };
}

function serve(o) {
  let live = 0;
  const log = (s) => { if (!o.quiet) console.log(new Date().toISOString().slice(11, 19) + ' ' + s); };
  const srv = http.createServer((q, r) => { r.writeHead(426, { 'Content-Type': 'text/plain', Upgrade: 'websocket' }); r.end('A WebSocket proxy for Flash sockets: /host/port\n'); });
  srv.on('upgrade', (q, ws, head) => {
    ws.on('error', () => ws.destroy()); ws.setNoDelay(true);
    const no = (code, why) => { log(`refused: ${why}`); ws.end(`HTTP/1.1 ${code} ${why}\r\nConnection: close\r\nContent-Length: 0\r\n\r\n`); };
    let host, port, secure;
    try { const u = new URL(q.url, 'http://x'), m = /\/([^/]+)\/(\d+)\/?$/.exec(u.pathname); host = decodeURIComponent(m[1]).toLowerCase(); port = +m[2]; secure = u.searchParams.get('tls') === '1'; } catch (e) { return no(400, 'Bad address'); }
    const key = q.headers['sec-websocket-key']; if (!key || !/^websocket$/i.test(q.headers.upgrade || '')) return no(400, 'Not a WebSocket');
    if (o.origin.length && !o.origin.includes(q.headers.origin)) return no(403, 'Origin not allowed');
    if (!o.allow.some((a) => hostOk(a.host, host) && portOk(a.ports, port))) return no(403, `Address not allowed`);
    if (live >= o.max) return no(503, 'Too many connections');
    live++;
    // the answer waits for the server's: a refused connection is a WebSocket that never opens, as the player expects
    const tcp = secure ? tls.connect({ host, port, servername: net.isIP(host) ? undefined : host }) : net.connect({ host, port });
    let open = false, over = false; tcp.setNoDelay(true); const timer = setTimeout(() => tcp.destroy(new Error('timed out')), 15000);
    const end = () => { if (over) return; over = true; live--; clearTimeout(timer); if (open) { try { ws.write(frame(8, Buffer.from([3, 232]))); } catch (e) { /* gone */ } ws.end(); } tcp.destroy(); };
    tcp.on('error', (e) => { log(`${host}:${port}: ${e.message}`); if (!open && !over) no(502, 'No connection'); end(); });
    tcp.on(secure ? 'secureConnect' : 'connect', () => {
      open = true; clearTimeout(timer); log(`${host}:${port}${secure ? ' (TLS)' : ''} connected`);
      const proto = (q.headers['sec-websocket-protocol'] || '').split(',').map((x) => x.trim()).find((x) => x === 'binary');
      ws.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${crypto.createHash('sha1').update(key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64')}\r\n${proto ? 'Sec-WebSocket-Protocol: binary\r\n' : ''}\r\n`);
      tcp.on('data', (d) => { if (!ws.write(frame(2, d))) { tcp.pause(); ws.once('drain', () => tcp.resume()); } });
      const read = reader((op, d) => {
        if (op <= 2) { if (d.length && !tcp.write(d)) { ws.pause(); tcp.once('drain', () => ws.resume()); } } else if (op === 9) ws.write(frame(10, d)); else if (op === 8) end();
      }, (why) => { log(why); end(); });
      if (head.length) read(head); ws.on('data', read);
    });
    tcp.on('end', end); tcp.on('close', end); ws.on('close', end);
  });
  return new Promise((ok, bad) => { srv.on('error', bad); srv.listen(o.listen, o.host, () => ok(srv)); });
}
module.exports = { serve, parse };
if (require.main === module) {
  let o; try { o = parse(process.argv.slice(2)); } catch (e) { console.error(e.message); process.exit(2); }
  if (!o.allow.length) { console.error("Say what may be reached, for example: --allow game.example.com:843,9339   (or --allow '*:*' for everything, on your own computer only)"); process.exit(2); }
  serve(o).then((s) => console.log(`ws://${o.host}:${s.address().port}/{host}/{port}?tls={tls}`), (e) => { console.error(e.message); process.exit(1); });
}
