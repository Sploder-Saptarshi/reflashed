<img src="extension/icons/reflashed.svg" alt="" width="96">

# Reflashed

Flash content on WebAssembly, built from Adobe AIR 32's own runtime bitcode.

AIR SDK 32.0.0.116 ships its iOS runtime as static libraries with embedded LLVM bitcode (armv7). This project
retargets that bitcode to wasm32 (layouts frozen to armv7 offsets, ARM asm and NEON lowered, Objective-C run on a
small wasm runtime), re-implements the Apple frameworks it calls over browser APIs, adds AVM1 (AS1/AS2) lifted
from Flash Player 35's arm64 code, and an ActionScript 3 JIT that compiles methods to wasm.

- `reflashed/`: the player (host, platform layer, Objective-C runtime and frameworks, JIT, web pages)
- `tools/air/`: the retarget passes (FreezeLayout, AsmFix, ObjcLower, GcSpill) and the analysis/lift tools
- `web/`: `<reflashed-player>` polyfill (`reflashed.js`), GL ES -> WebGL (`gles2.js`), context menu
- `site/`: the deployable site (`tools/make_site.sh` fills `assets/` and `js/`)
- `extension/README.md`: the Chrome and Firefox extension
- `docs/API.md`: putting the player on a page: configuration and JavaScript methods
- `docs/HOWTO.md`: every command; `docs/NOTES.md`: the lab notebook; `STATUS.md`: one line per session

## Building

```bash
bash reflashed/build/all.sh --fp35 "/path/to/Flash Player Debugger.app"
```

One command on Ubuntu 24.04: it installs the tools, downloads the AIR SDK from Adobe, and ends with a site zip in
`~/air-build`. `--fp35` is your own copy of Flash Player 35's macOS Debugger (for AS1/AS2; optional). Details in
docs/HOWTO.md. Nothing from Adobe's SDK or Flash Player is committed.

The earlier engine, a static x86 -> C -> wasm recompilation of Flash Player 32's PPAPI plugin, was removed in
Session 70; it is at commit 008201f (the last commit with it).
