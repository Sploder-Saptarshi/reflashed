Flash on WebAssembly (AIR 32 engine) - local SWF viewer
=======================================================

Run
---
  cd flash-wasm-site            (the unzipped folder)
  python3 serve.py 8080
  open http://localhost:8080/          (viewer: pick or drop a .swf)
       http://localhost:8080/demo.html (embedding demo: <object>/<embed> markup)

It must be served over http (not file://). serve.py (Python 3 standard library only) sends the .wasm
with Content-Type application/wasm and the brotli file (assets/air_player.wasm.br) with
Content-Encoding: br. Another server works if it does the same for assets/air_player.wasm.

Pick or drop another SWF at any time. ?swf=URL loads a SWF from a URL (same-origin or
CORS-enabled). First load downloads about 3 MB (14 MB wasm).

Engine
------
The player is Adobe AIR 32's runtime (32.0.0.116) retargeted to WebAssembly, with AVM1 (AS1/AS2) lifted
from Flash Player 35 and an ActionScript 3 JIT that compiles methods to wasm. The JIT is on; add
?jit=0 to the page address to run AS3 in the interpreter only (for debugging).

Needs WebGL2 and WebAssembly SIMD and exception handling: Chrome/Edge 95+, Firefox 115+ (Firefox before 121 gets
air_player_nt.wasm, a build without wasm tail calls, about 6-10% slower), Safari 16.4+. Safari 14-16.3: not yet. No JSPI or cross-origin isolation needed.

Video (FLV, MP4, StageVideo) plays; H.264, AAC and MP3 are decoded by FFmpeg n7.1.1 (LGPL 2.1, https://ffmpeg.org,
changed by airwasm/ff/ffmpeg.patch in the project's repository).

Camera and microphone work on https pages and localhost, after Flash's question and the browser's. Sockets and RTMP need a WebSocket
proxy (option socketProxy). ActionScript Workers need Chrome/Edge 137+ or Firefox 153+.

Known gaps: DRM video; a published camera is sent as Sorenson video, not H.264; AS2 onMouseWheel gets no scroll target.

Embedding (flashwasm.js)
------------------------
Add  <script src="flashwasm.js"></script>  to a page (see demo.html): every <object>/<embed> Flash element,
also ones added later by script (swfobject), becomes a <flash-wasm-player>. Optional config before the tag:
window.FlashWasm = { config: { autoplay: 'auto'|'on'|'off', publicPath: 'dir/', storage: 'ask'|'allow'|'deny', ... } }.
All options and methods: docs/API.md in the project's repository.
