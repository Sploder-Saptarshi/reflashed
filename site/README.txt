Flash Player 32 running as WebAssembly - local SWF viewer
=========================================================

Run
---
  cd flash-wasm-site            (the unzipped folder)
  python3 serve.py 8080
  open http://localhost:8080/   (use http://localhost:8080/?jit=1 for the JIT)

Pick a .swf with the file chooser or drag-drop it onto the page. One SWF per page load:
to play another, reload the page (F5) and pick again. Optional: ?swf=URL loads a SWF
from a URL (same-origin, or CORS-enabled). Python 3 standard library only.
First load downloads ~10 MB (brotli) and compiles a 168 MB wasm: expect several seconds
to a minute, and ~1+ GB RAM. It must be served over http://localhost (not file://).

Browser requirements
--------------------
Desktop Chrome/Edge 137+ or Firefox 153+ (verified: Firefox 155.0 on Linux). The wasm needs
JSPI (WebAssembly JS Promise Integration: Chrome 137, Firefox 153), wasm tail calls (Chrome 112,
Firefox 121) and WebGL2. Safari is not supported (no JSPI).
Firefox 152 and older: open about:config and set javascript.options.wasm_js_promise_integration = true
(JSPI is behind that pref there); Firefox older than 121 lacks tail calls and cannot run it.
The page shows a message instead of loading when WebAssembly.Suspending is missing.
Hardware GL is fine; headless/no-GPU needs software GL (headless Firefox on Linux needs a display,
e.g. xvfb-run -a -s "-screen 0 1280x1024x24 +extension GLX" so that Mesa llvmpipe provides WebGL2).
If an older Chrome fails with "WebAssembly.Suspending is not a constructor", update it or enable
chrome://flags/#enable-experimental-webassembly-jspi.
The author's tests ran Chromium headless with:
  --js-flags="--liftoff-only --wasm-stack-switching-stack-size=131072 --stack-size=60000"
  --use-gl=angle --use-angle=swiftshader --enable-unsafe-swiftshader --ignore-gpu-blocklist
None of these flags were needed in the verified run (stock Playwright Chromium, software GL); if a deeply recursive SWF
overflows the stack, start Chrome with --js-flags="--stack-size=60000 --wasm-stack-switching-stack-size=131072".
