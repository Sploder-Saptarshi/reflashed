# The native side

What becomes `air_player.wasm`: AIR 32's iOS runtime translated to WebAssembly, and the code around it.
[docs/ARCHITECTURE.md](../docs/ARCHITECTURE.md) explains how the parts work together,
[docs/HOWTO.md](../docs/HOWTO.md) what to run after a change.

| Folder | |
|---|---|
| `build/` | the build scripts. `all.sh` does everything; `player.sh`, `jit.sh`, `ffmpeg.sh`, `release.sh` and `no-tail-calls.sh` a part each |
| `retarget/` | AIR's armv7 bitcode to wasm32 objects: `retarget.sh`, the LLVM passes, and the lists of what is changed in AIR's code (`ir-patches.txt`, `weak-symbols.txt`) |
| `objc/` | the Objective-C runtime, and in `fw/` the Apple frameworks the runtime calls: Foundation, CoreFoundation, UIKit, CoreGraphics, Audio Queues, networking |
| `plat/` | what AIR leaves out or what is faster here: `graphics/`, `media/`, `page/` (menu, ExternalInterface, full screen, ...), `script/` (ActionScript 1 and 2, traces), `system/` (files, sockets, threads, C library), `mmgc/` (code that uses the garbage collector) |
| `rt/` | the start of the program, memory and exceptions |
| `jit/` | ActionScript 3 to WebAssembly: `airjit.cpp` joins avmplus's compiler and AIR's interpreter, `wasmback.cpp` writes the wasm |
| `fp35/` | lifts ActionScript 1 and 2 out of Flash Player 35's arm64 code |
| `abc/` | changes the ActionScript part of AIR's classes to what Flash Player has |
| `ff/` | H.264, AAC and MP3 with FFmpeg |
| `avmcfg/`, `dsys/`, `avmplus-air32.patch` | what makes C++ code that includes avmplus's headers (github.com/adobe/avmplus, commit 858d034, MPL 2.0) agree with AIR's structures: build settings, the iOS C headers, changes of the classes |
| `analysis/` | checks of that agreement |

`src/player/host/` is the other side of the functions that this code imports.
