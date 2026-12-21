#!/usr/bin/env python3
"""Static server for the Flash-on-WASM site.  Usage: python3 serve.py [port]   (default 8080)
Any file X missing on disk but present as X.br is served with Content-Encoding: br (wasm 2.6 MB instead of 12 MB)."""
import http.server, os, sys

ROOT = os.path.dirname(os.path.abspath(__file__))
TYPES = {'.html': 'text/html', '.css': 'text/css', '.txt': 'text/plain', '.js': 'text/javascript', '.json': 'application/json', '.wasm': 'application/wasm',
         '.swf': 'application/x-shockwave-flash'}

class H(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **k): super().__init__(*a, directory=ROOT, **k)
    def send_head(self):
        path = self.translate_path(self.path.split('?', 1)[0])
        if not os.path.exists(path) and os.path.exists(path + '.br'):
            if 'br' not in self.headers.get('Accept-Encoding', ''):
                # browsers only offer br over https or to localhost: unpack it here when Python has brotli
                try: import brotli, io
                except ImportError: self.send_error(406, 'browser must accept Content-Encoding: br (or: pip install brotli)'); return None
                d = brotli.decompress(open(path + '.br', 'rb').read())
                self.send_response(200)
                for k, v in (('Content-Type', self.guess_type(path)), ('Content-Length', str(len(d))), ('Vary', 'Accept-Encoding')):
                    self.send_header(k, v)
                self.end_headers(); return io.BytesIO(d)
            f = open(path + '.br', 'rb'); n = os.fstat(f.fileno()).st_size
            self.send_response(200)
            for k, v in (('Content-Type', self.guess_type(path)), ('Content-Encoding', 'br'), ('Content-Length', str(n)), ('Vary', 'Accept-Encoding')):
                self.send_header(k, v)
            self.end_headers(); return f
        return super().send_head()
    def guess_type(self, path): return TYPES.get(os.path.splitext(path)[1], 'application/octet-stream')
    def end_headers(self):
        self.send_header('Cache-Control', 'no-cache')
        self.send_header('Cross-Origin-Opener-Policy', 'same-origin')   # harmless; enables cross-origin isolation
        self.send_header('Cross-Origin-Embedder-Policy', 'require-corp')
        super().end_headers()

if __name__ == '__main__':
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', port), H)
    print('Open http://localhost:%d/  (add ?jit=1 to enable the JIT)' % port, flush=True)
    try: srv.serve_forever()
    except KeyboardInterrupt: pass
