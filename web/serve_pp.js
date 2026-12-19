// Static server for the PPAPI player: GEN=/home/user/work/gen_ppr WASM=flash.opt.wasm node web/serve_pp.js [port]  ->  http://localhost:PORT/?swf=/tests/tone.swf
// Serves <WASM>.br with "Content-Encoding: br" (also .gz as gzip) when the client accepts it: the release is 10.2 MB brotli vs 19.8 MB gzip vs 168 MB raw.
const http = require('http'), fs = require('fs'), path = require('path');
const R = path.join(__dirname, '..'), GEN = process.env.GEN || '/home/user/work/gen_ppr', ELFD = process.env.ELF_DIR || '/home/user/work/pp403', WASM = process.env.WASM || 'flash.opt.wasm';
const map = (u) => { if (u.startsWith('/assets/')) { const n = u.slice(8); if (n === 'gles2_sigs.json') return path.join(R, 'host/gles2_sigs.json'); if (n === 'flash.wasm') return path.join(GEN, fs.existsSync(path.join(GEN, WASM)) ? WASM : 'flash.wasm'); return n === 'got.json' ? path.join(GEN, n) : path.join(ELFD, n); }
  if (u.startsWith('/tests/')) return path.join(R, 'tools/tests', u.slice(7)); return path.join(__dirname, u === '/' ? 'pp.html' : u.slice(1)); };
const types = { '.css': 'text/css', '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.json': 'application/json' };
http.createServer((q, r) => { let f = map(q.url.split('?')[0]), enc = null; const ae = q.headers['accept-encoding'] || '';
  if (f.endsWith('.wasm')) { if (/\bbr\b/.test(ae) && fs.existsSync(f + '.br')) { f += '.br'; enc = 'br'; } else if (/\bgzip\b/.test(ae) && fs.existsSync(f + '.gz')) { f += '.gz'; enc = 'gzip'; } }
  if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
  const st = fs.statSync(f), etag = '"' + st.size + '-' + Math.floor(st.mtimeMs) + '"'; if (q.headers['if-none-match'] === etag) { r.writeHead(304); return r.end(); }
  r.writeHead(200, { 'cross-origin-opener-policy': 'same-origin', 'cross-origin-embedder-policy': 'require-corp', 'cross-origin-resource-policy': 'same-origin', etag, 'cache-control': /\.(wasm|br|gz|elf)$|pp\.elf|got\.json|pp\.json/.test(f) || f.includes('/assets/') ? 'public, max-age=3600' : 'no-cache', 'content-type': types[path.extname(f.replace(/\.(br|gz)$/, ''))] || 'application/octet-stream', 'content-length': fs.statSync(f).size, ...(enc ? { 'content-encoding': enc, vary: 'Accept-Encoding' } : {}) }); fs.createReadStream(f).pipe(r);
}).listen(+process.argv[2] || 8080, () => console.log('serving PPAPI player on port', +process.argv[2] || 8080));
