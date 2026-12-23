# The native side

What becomes `reflashed.wasm`: AIR 32's iOS runtime translated to WebAssembly, and the code around it.
[docs/ARCHITECTURE.md](../docs/ARCHITECTURE.md) explains how the parts work together,
[docs/HOWTO.md](../docs/HOWTO.md) what to run after a change.

| Folder | |
|---|---|
| `build/` | the build scripts. `all.sh` does everything; `player.sh`, `jit.sh`, `ffmpeg.sh`, `release.sh` and `no-tail-calls.sh` a part each |
| `retarget/` | AIR's armv7 bitcode to wasm32 objects: `retarget.sh`, the LLVM passes, and the lists of what is changed in AIR's code (`ir-patches.txt`, `weak-symbols.txt`) |
| `apple/` | what iOS would provide: the Objective-C runtime (`objc-runtime.c`) and the frameworks that AIR calls, a folder for each: Foundation, CoreFoundation, UIKit, CoreGraphics, ... A file is named after the class that it has |
| `platform/` | what AIR leaves out or what is faster here: `graphics/`, `rasterizer/` (shapes to pixels), `media/`, `page/` (menu, ExternalInterface, full screen, ...), `script/` (ActionScript 1 and 2, traces), `system/` (files, sockets, time zones), `threads/` (ActionScript's Workers, the player's background threads), `shaders/` (Pixel Bender), `mmgc/` (other code that uses the garbage collector) |
| `c-library/` | the C library and what C++ needs: memory, strings, `printf`, time, exceptions |
| `jit/` | ActionScript 3 to WebAssembly: `jit.cpp` joins avmplus's compiler and AIR's interpreter, `wasm-backend.cpp` writes the module, and `method-*.cpp` a method's code in it |
| `avm1/` | lifts ActionScript 1 and 2 out of Flash Player 35's arm64 code |
| `as3-api/` | changes the ActionScript part of AIR's classes to what Flash Player has |
| `codecs/` | H.264, AAC and MP3 with FFmpeg |
| `avmplus/config/`, `avmplus/ios-headers/`, `avmplus/air32.patch` | what makes C++ code that includes avmplus's headers (github.com/adobe/avmplus, commit 858d034, MPL 2.0) agree with AIR's structures: build settings, the iOS C headers, changes of the classes |
| `avmplus/checks/` | checks of that agreement |

The work folder, `$W` (`~/reflashed-build/work`), has what is built. None of it may be committed:

| Folder | |
|---|---|
| `bitcode/armv7/`, `bitcode/arm64/` | AIR's modules as Adobe compiled them |
| `passes/` | our LLVM passes |
| `objects/` | AIR's modules as wasm32 objects |
| `facts/` | layouts, types, symbols and uses of fields in AIR's code, which Flash Player 35's are matched to |
| `avm1/` | ActionScript 1 and 2 as lifted, with the two movies out of Flash Player that they need |
| `jit/`, `codecs/` | the objects of these parts |
| `player/` | the rest of the objects, and the result: `reflashed.wasm`, `reflashed.opt.wasm` |
| `no-tail-calls/` | the same for older browsers |

`src/player/host/` is the other side of the functions that this code imports.
