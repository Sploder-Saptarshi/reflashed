Reflashed (AIR 32 engine) - local SWF viewer
============================================

Run
---
  cd reflashed-site            (the unzipped folder)
  python3 serve.py 8080
  open http://localhost:8080/            (the site)
       http://localhost:8080/viewer.html (viewer: pick or drop a .swf)
       http://localhost:8080/embed.html (embedding demo: <object>/<embed> markup)

It must be served over http (not file://). serve.py (Python 3 standard library only) sends the .wasm
with Content-Type application/wasm and the brotli file (assets/reflashed.wasm.br) with
Content-Encoding: br. Another server serves the plain assets/reflashed.wasm, or the brotli file in its place as serve.py
does.

Pick or drop another SWF at any time. ?swf=URL loads a SWF from a URL (same-origin or
CORS-enabled). First load downloads about 3 MB (14 MB wasm).

Engine
------
The player is Adobe AIR 32's runtime (32.0.0.116) retargeted to WebAssembly, with AVM1 (AS1/AS2) lifted
from Flash Player 35 and an ActionScript 3 JIT that compiles methods to wasm. The JIT is on; add
?jit=0 to the page address to run AS3 in the interpreter only (for debugging).

Needs WebGL2 and WebAssembly SIMD and exception handling: Chrome/Edge 95+, Firefox 100+, Safari 16.4+; older
ones get a message that says so. Chrome before 112, Firefox before 121 and Safari get reflashed_nt.wasm, a build without wasm
tail calls, about 6-10% slower. No JSPI or cross-origin isolation needed; pages that are cross-origin isolated get reflashed_mt.wasm,
which paints with several processors.

Video (FLV, MP4, StageVideo) plays; H.264, AAC and MP3 are decoded by FFmpeg n7.1.1 (LGPL 2.1, https://ffmpeg.org,
changed by native/codecs/ffmpeg.patch in the project's repository).

Camera and microphone work on https pages and localhost, after Flash's question and the browser's. Sockets and RTMP need a WebSocket
proxy (option socketProxy). ActionScript Workers need Chrome/Edge 137+ or Firefox 153+.

Known gaps: DRM video; H.264 publishing in browsers without VideoEncoder (Sorenson is sent).

Embedding (reflashed.js)
------------------------
Add  <script src="reflashed.js"></script>  to a page (see embed.html): every <object>/<embed> Flash element,
also ones added later by script (swfobject), becomes a <reflashed-player>. Optional config before the tag:
window.Reflashed = { config: { autoplay: 'auto'|'on'|'off', publicPath: 'dir/', storage: 'ask'|'allow'|'deny', ... } }.
All options and methods: docs/API.md in the project's repository.
