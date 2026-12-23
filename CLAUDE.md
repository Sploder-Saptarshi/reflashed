# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

Reflashed: Flash content on WebAssembly from Adobe AIR 32's runtime: the iOS runtime's armv7 LLVM bitcode
(AIR SDK 32.0.0.116, `libRuntimeInterpreter.arm-air.a`) retargeted to wasm32, with AVM1 lifted from Flash
Player 35 (arm64 Debugger build) and an AS3 JIT (avmplus CodegenLIR + a LIR -> wasm back end).
The Flash Player 32 x86 recompilation was removed in Session 70 (last at commit 008201f).

- `reflashed/build/all.sh`: everything from scratch in one command (`docs/HOWTO.md`, first section).
- `docs/HOWTO.md`: every command, organised by session.
- `docs/NOTES.md`: the lab notebook, with one "Session N" section per piece of work. Read the latest sessions before touching an area.
- `STATUS.md`: the one-line summary per session.

When you finish work, add a new Session section to NOTES.md and update HOWTO.md and STATUS.md.

## Hard rules

- **Never commit anything from the AIR SDK, Flash Player binaries, their bitcode or data derived from them**
  (fp35 tables, global.swf, field maps). They live under `/home/user/dl/...` and `/home/user/work/...`.
- **Never commit third-party SWFs or corpus data.** Run Python that parses untrusted files with `python3 -I`.
- A full retarget of all 1134 modules takes ~10 minutes on 4 cores; prefer retargeting one module
  (`bash reflashed/retarget/retarget.sh $W/bc7/<m>.bc $W/wa`, then `REARCHIVE=1 bash reflashed/build/player.sh $W`).

## Pipeline and layout

armv7 bitcode (`$W/bc7`, arm64 slice in `$W/a64/bc`) -> `reflashed/retarget/retarget.sh` (opt passes AsmFix, ObjcLower,
FreezeLayout; O2 for wasm32 with SIMD128; GcSpill; llc) -> `$W/wa/*.o` -> `reflashed/build/player.sh` (framework,
platform layer, libc, JIT from `reflashed/build/jit.sh`, FP35 AVM1 lift, stubs; wasm-ld) -> `$W/pl/air_player.wasm`
-> `reflashed/build/release.sh` (wasm-opt -O3 + brotli) -> `tools/make_site.sh` (site zip).

- `reflashed/objc/`: Objective-C runtime and the re-implemented Apple frameworks (Foundation, CF, UIKit, CG, ...).
- `reflashed/plat/`: platform pieces (ExternalInterface, LocalConnection, context menu, AVM1 glue, VFS, libc).
- `reflashed/jit/`: JIT glue (`airjit.cpp`) and the wasm back end (`wasmback.cpp`); `reflashed/avmplus-air32.patch`
  patches avmplus (commit 858d034) to AIR's layouts and the wasm back end.
- `reflashed/web/`: host JS (`airhost.js`, `aircapture.js`, `airgl.js`, `airglyphs.js`, `airsettings.js`, `airplayer.js`), test page
  `air.html`, harnesses `airtest.js`, `aircorpus.js`, `airfps.js`.
- `reflashed/ff/`: H.264, AAC and MP3 over FFmpeg (`ffmpeg.patch`, `reflashed/build/ffmpeg.sh`, Session 80);
  H.264 goes to the browser's hardware decoder first (WebCodecs, Session 81).
- `web/`: `reflashed.js` (`<reflashed-player>`), `gles2.js` + `gles2_sigs.json`, `ctxmenu.js/.css`, `swfsize.js`,
  `eltest.js` (element API tests with tests/pages).
- `extension/`: the Chrome and Firefox extension (`tools/make_extension.sh`, tests in `tests/extension`, Session 85; packages for Chrome 95-111 and Firefox 115-120: Session 97).

## Commands

```bash
W=/home/user/dl/air/w; export CHROME=/opt/pw-browsers/chromium   # or wherever Chromium is; ~/air-build/w after all.sh
REARCHIVE=1 bash reflashed/build/player.sh $W && bash reflashed/build/release.sh $W
node reflashed/web/aircorpus.js                                   # corpus, must be 45/45 (AS2 4/4)
cd reflashed/web && node airtest.js st3dtri60.swf out.png         # px [64,65,127,255]
bash tools/make_site.sh                                         # AIR-only site zip
```

Gates before committing player or host changes: corpus 45/45 with the JIT (and with `QS='&jit=0'`),
st3dtri60 pixel, eitest 14/14 (`INIT=../../tools/tests/eitest_init.js WAIT=7000 SETTLE=6500 node airtest.js eitest.swf`).

## Known gaps

DRM video, H.264 publishing in browsers without `VideoEncoder` (Sorenson is sent),
browsers without wasm exceptions or SIMD (before Chrome 95, Firefox 100, Safari 16.4; Safari 14 work paused). Browsers without wasm tail calls
(Chrome 95-111, Firefox 100-120) and all Safaris (Session 96) get `air_player_nt.wasm` (`reflashed/build/no-tail-calls.sh $W nt`, Session 72). ActionScript Workers need JSPI (Chrome 137, Firefox 153), else
`Worker.isSupported` is false; sockets and RTMP need a WebSocket proxy (`tools/socketproxy.js`).
