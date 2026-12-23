// Test server for tools/tests/hx/nettest.hx: node nettest_server.js [port] ; prints one line per request to stdout
const http = require('http'),
  url = require('url');
const port = +process.argv[2] || 18099;
http
  .createServer((q, r) => {
    const u = url.parse(q.url, true),
      chunks = [];
    const origin = q.headers.origin;
    const cors = {
      'Access-Control-Allow-Origin': origin || '*',
      'Access-Control-Allow-Credentials': 'true',
      'Access-Control-Allow-Headers': q.headers['access-control-request-headers'] || '*',
      'Access-Control-Allow-Methods': 'GET,POST,PUT,DELETE,OPTIONS',
      'Access-Control-Expose-Headers': 'X-Test, X-Custom, Content-Length, Content-Type',
      Vary: 'Origin',
    };
    if (q.method === 'OPTIONS') {
      r.writeHead(204, cors);
      return r.end();
    }
    q.on('data', (c) => chunks.push(c));
    q.on('end', () => {
      const body = Buffer.concat(chunks);
      console.log(
        'REQ',
        q.method,
        q.url,
        'cookie=' + (q.headers.cookie || ''),
        'ct=' + (q.headers['content-type'] || ''),
        'body=' + body.length,
      );
      const p = u.pathname;
      if (p === '/report') {
        console.log('REPORT', u.query.m);
        r.writeHead(200, cors);
        return r.end('ok');
      }
      if (p === '/echo') {
        const j = {
          method: q.method,
          url: q.url,
          headers: q.headers,
          body: body.toString('latin1'),
          bodyLen: body.length,
          sum: body.reduce((a, b) => a + b, 0),
          cookie: q.headers.cookie || '',
        };
        r.writeHead(200, { ...cors, 'Content-Type': 'application/json' });
        return r.end(JSON.stringify(j));
      }
      if (p === '/setcookie') {
        r.writeHead(200, { ...cors, 'Content-Type': 'text/plain', 'Set-Cookie': 'tc=hello42; Path=/' });
        return r.end('cookie set');
      }
      let m = p.match(/^\/status\/(\d+)$/);
      if (m) {
        r.writeHead(+m[1], { ...cors, 'Content-Type': 'text/plain', 'X-Test': 'status-' + m[1] });
        return r.end('status ' + m[1] + ' body');
      }
      if (p === '/hdrs') {
        r.writeHead(200, { ...cors, 'Content-Type': 'text/plain', 'X-Test': 'value1', 'X-Custom': 'abc' });
        return r.end('hdrs');
      }
      if (p === '/big') {
        const mb = +u.query.mb || 4,
          chunk = +u.query.chunk || 65536,
          delay = +u.query.delay || 20,
          total = mb * 1048576;
        let sent = 0;
        r.writeHead(200, { ...cors, 'Content-Type': 'application/octet-stream', 'Content-Length': total });
        const t = setInterval(() => {
          const n = Math.min(chunk, total - sent);
          r.write(Buffer.alloc(n, 7));
          sent += n;
          if (sent >= total) {
            clearInterval(t);
            r.end();
          }
        }, delay);
        r.on('close', () => clearInterval(t));
        return;
      }
      if (p === '/nav') {
        r.writeHead(200, { 'Content-Type': 'text/html' });
        return r.end('<html><body>nav ' + q.method + ' ' + body.toString() + '</body></html>');
      }
      r.writeHead(404, cors);
      r.end('nope');
    });
  })
  .listen(port, () => console.log('listening', port));
