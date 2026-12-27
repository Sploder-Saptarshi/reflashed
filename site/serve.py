#!/usr/bin/env python3
"""Serves this folder on localhost.  Usage: python3 serve.py [port]   (default 8080)

Of a file that has a compressed copy beside it, X.br, or is only there as one, that is what is sent. A visitor who has the
file already gets 304 Not Modified."""

import http.server
import io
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


class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, **options):
        super().__init__(*args, directory=ROOT, **options)

    def send_head(self):
        """Sends the headers, and returns the file that is the body, or None."""
        address = self.path.split('?', 1)[0]
        path = self.translate_path(address)
        if os.path.isdir(path) and address.endswith('/'):
            path = os.path.join(path, 'index.html')

        compressed = path + '.br'
        if os.path.exists(compressed):
            if 'br' in self.headers.get('Accept-Encoding', ''):
                return self.send_compressed(path, compressed)
            if not os.path.exists(path):
                return self.send_unpacked(path, compressed)
        return super().send_head()

    def send_compressed(self, path, compressed):
        file = open(compressed, 'rb')
        facts = os.fstat(file.fileno())
        tag = f'"{int(facts.st_mtime):x}-{facts.st_size:x}"'
        if self.headers.get('If-None-Match') == tag:
            file.close()
            self.send_headers(304, {'ETag': tag})
            return None

        self.send_headers(
            200,
            {
                'ETag': tag,
                'Content-Type': self.guess_type(path),
                'Content-Encoding': 'br',
                'Content-Length': facts.st_size,
            },
        )
        return file

    def send_unpacked(self, path, compressed):
        """Browsers offer to take brotli only over https and from localhost."""
        try:
            import brotli
        except ImportError:
            self.send_error(
                406, 'the browser does not take brotli (pip install brotli lets the server unpack it)'
            )
            return None

        with open(compressed, 'rb') as file:
            data = brotli.decompress(file.read())
        self.send_headers(200, {'Content-Type': self.guess_type(path), 'Content-Length': len(data)})
        return io.BytesIO(data)

    def send_headers(self, status, headers):
        self.send_response(status)
        for name, value in headers.items():
            self.send_header(name, str(value))
        self.send_header('Vary', 'Accept-Encoding')
        self.end_headers()

    def guess_type(self, path):
        return TYPES.get(os.path.splitext(path)[1], 'application/octet-stream')

    def end_headers(self):
        self.send_header('Cache-Control', 'no-cache')
        # the userscript on other sites' pages takes fonts from here
        self.send_header('Access-Control-Allow-Origin', '*')
        # cross-origin isolation, for precise timers
        self.send_header('Cross-Origin-Opener-Policy', 'same-origin')
        self.send_header('Cross-Origin-Embedder-Policy', 'require-corp')
        super().end_headers()


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
    server = http.server.ThreadingHTTPServer(('127.0.0.1', port), Handler)
    # the port taken, which is not the one given if that was 0
    print(f'Open http://localhost:{server.server_port}/', flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == '__main__':
    main()
