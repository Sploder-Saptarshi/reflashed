# The native side

Everything here ends up in `reflashed.wasm`: AIR 32's iOS runtime, translated to WebAssembly, and the code of our own
around it. [docs/ARCHITECTURE.md](../docs/ARCHITECTURE.md) explains how the parts work together, and
[docs/HOWTO.md](../docs/HOWTO.md#rebuilding-after-a-change) says what to run after a change.

## The folders

- `build/`: the build scripts. `all.sh` runs the whole build. `player.sh`, `jit.sh`, `ffmpeg.sh`, `release.sh`,
  `no-tail-calls.sh` and `threads.sh` each do a part of it.
- `retarget/`: turns AIR's armv7 bitcode into wasm32 objects. Here are `retarget.sh`, our LLVM passes, and the lists of
  changes to AIR's code: `ir-patches.txt` and `weak-symbols.txt`, and `threads.txt` for the build with threads.
- `apple/`: our versions of what iOS would provide. There is a folder for each framework that AIR calls (Foundation,
  UIKit, CoreGraphics and so on) and one for the Objective-C runtime (`objc-runtime/`). Files are named after the class
  in them.
- `platform/`: what AIR for iOS leaves out, does differently from Flash Player, or does too slowly.
  - `graphics/`: bitmaps, blend modes, filters, Stage3D
  - `rasterizer/`: turning shapes into pixels
  - `media/`: video, sound, camera and microphone
  - `page/`: the menu, ExternalInterface, full screen, mouse and keyboard
  - `script/`: ActionScript 1 and 2, traces
  - `shaders/`: Pixel Bender
  - `system/`: files, sockets, SharedObjects, time zones
  - `threads/`: ActionScript Workers, the player's background threads, and the helpers that paint
  - `mmgc/`: the garbage collector
- `c-library/`: the C library and what C++ needs, such as memory, strings, `printf`, time and exceptions.
- `jit/`: compiles ActionScript 3 to WebAssembly. `jit.cpp` connects avmplus's compiler to AIR's interpreter,
  `calls.cpp` handles calls between the two, `wasm_backend.cpp` writes the module, and `method_*.cpp` the code of a
  method.
- `avm1/`: lifts ActionScript 1 and 2 out of Flash Player 35.
  - `fp35lift/`: translates machine code to LLVM IR
  - `tables/`: finds out which function, class and field of Flash Player corresponds to which of AIR
  - `movies/`: copies the two SWFs that Flash Player carries inside it
- `as3-api/`: changes the ActionScript half of AIR's built-in classes to match Flash Player.
- `codecs/`: H.264, AAC and MP3, using FFmpeg.
- `avmplus/`: lets our C++ include avmplus's headers (github.com/adobe/avmplus, commit 858d034, MPL 2.0) and agree with
  AIR about the layout of classes. `config/`, `ios-headers/` and `air32.patch` are the build settings, the iOS C headers
  and the changes to the classes. `checks/` verifies the result.

The functions that this code imports from the page are in `src/player/host/`.

## The work folder

`$W`, by default `~/reflashed-build/work`, holds everything that gets built. It is made from Adobe's code, so none of it
may be committed.

| Folder                             |                                                                                                |
| ---------------------------------- | ---------------------------------------------------------------------------------------------- |
| `bitcode/armv7/`, `bitcode/arm64/` | AIR's modules as Adobe compiled them                                                           |
| `passes/`                          | Our LLVM passes, compiled                                                                      |
| `objects/`                         | AIR's modules as wasm32 objects                                                                |
| `facts/`                           | Layouts, types, symbols and field uses in AIR's code, to match Flash Player 35 against         |
| `avm1/`                            | The lifted ActionScript 1 and 2, and the two movies from Flash Player                          |
| `jit/`, `codecs/`                  | Objects of these parts                                                                         |
| `player/`                          | The remaining objects and the result, `reflashed.wasm`, with the released `reflashed.opt.wasm` |
| `no-tail-calls/`                   | The build for older browsers                                                                   |
| `threads/`                         | The build with helper threads                                                                  |
