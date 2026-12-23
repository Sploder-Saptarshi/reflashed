#!/usr/bin/env python3
"""Static server for the Flash-on-WASM site.  Usage: python3 serve.py [port]   (default 8080)
A file with a ready X.br beside it (or only that) is served from it with Content-Encoding: br (wasm 3 MB instead of 14 MB),
and a visitor who has it already gets 304 Not Modified."""

import http.server
import os
import sys

ROOT = os.path.dirname(os.path.abspath(__file__))
TYPES = {
    '.html': 'text/html',
    '.css': 'text/css',
    '.txt': 'text/plain',
    '.js': 'text/javascript',
    '.json': 'application/json',
    '.wasm': 'application/wasm',
    '.swf': 'application/x-shockwave-flash',
    '.svg': 'image/svg+xml',
    '.ttf': 'font/ttf',
    '.wav': 'audio/wav',
}


class H(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **k):
        super().__init__(*a, directory=ROOT, **k)

    def send_head(self):
        path = self.translate_path(self.path.split('?', 1)[0])
        takes_br = 'br' in self.headers.get('Accept-Encoding', '')
        if os.path.isdir(path) and self.path.split('?', 1)[0].endswith('/'):
            path = os.path.join(path, 'index.html')
        if os.path.exists(path + '.br') and (takes_br or not os.path.exists(path)):
            if not takes_br:
                # browsers only offer br over https or to localhost: unpack it here when Python has brotli
                try:
                    import io

                    import brotli
                except ImportError:
                    self.send_error(406, 'browser must accept Content-Encoding: br (or: pip install brotli)')
                    return None
                d = brotli.decompress(open(path + '.br', 'rb').read())
                self.send_response(200)
                for k, v in (
                    ('Content-Type', self.guess_type(path)),
                    ('Content-Length', str(len(d))),
                    ('Vary', 'Accept-Encoding'),
                ):
                    self.send_header(k, v)
                self.end_headers()
                return io.BytesIO(d)
            f = open(path + '.br', 'rb')
            st = os.fstat(f.fileno())
            n = st.st_size
            tag = '"%x-%x"' % (int(st.st_mtime), n)
            if self.headers.get('If-None-Match') == tag:
                f.close()
                self.send_response(304)
                self.send_header('ETag', tag)
                self.send_header('Vary', 'Accept-Encoding')
                self.end_headers()
                return None
            self.send_response(200)
            for k, v in (
                ('ETag', tag),
                ('Content-Type', self.guess_type(path)),
                ('Content-Encoding', 'br'),
                ('Content-Length', str(n)),
                ('Vary', 'Accept-Encoding'),
            ):
                self.send_header(k, v)
            self.end_headers()
            return f
        return super().send_head()

    def guess_type(self, path):
        return TYPES.get(os.path.splitext(path)[1], 'application/octet-stream')

    def end_headers(self):
        self.send_header('Cache-Control', 'no-cache')
        self.send_header(
            'Cross-Origin-Opener-Policy', 'same-origin'
        )  # harmless; enables cross-origin isolation
        self.send_header('Cross-Origin-Embedder-Policy', 'require-corp')
        super().end_headers()


if __name__ == '__main__':
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', port), H)
    print('Open http://localhost:%d/  (add ?jit=1 to enable the JIT)' % port, flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
