# The native side

What becomes `reflashed.wasm`: AIR 32's iOS runtime translated to WebAssembly, and the code around it.
[docs/ARCHITECTURE.md](../docs/ARCHITECTURE.md) explains how the parts work together, [docs/HOWTO.md](../docs/HOWTO.md)
what to run after a change.

- `build/`: the build scripts. `all.sh` does everything; `player.sh`, `jit.sh`, `ffmpeg.sh`, `release.sh`,
  `no-tail-calls.sh` and `threads.sh` a part each.
- `retarget/`: AIR's armv7 bitcode to wasm32 objects. `retarget.sh`, the LLVM passes, and the lists of what is changed
  in AIR's code (`ir-patches.txt`, `weak-symbols.txt`; `threads.txt` for the build with threads).
- `apple/`: what iOS would provide, in the files of the classes that they have: the Objective-C runtime
  (`objc-runtime/`), and a folder for each framework that AIR calls: Foundation, CoreFoundation, UIKit, CoreGraphics,
  ...
- `platform/`: what AIR leaves out or what is faster here.
  - `graphics/`: bitmaps, blend modes, filters, Stage3D
  - `rasterizer/`: shapes to pixels
  - `media/`: video, sound, camera and microphone
  - `page/`: the menu, ExternalInterface, full screen, mouse and keyboard
  - `script/`: ActionScript 1 and 2, traces
  - `shaders/`: Pixel Bender
  - `system/`: files, sockets, SharedObject, time zones
  - `threads/`: ActionScript's Workers, the player's background threads, helpers that paint
  - `mmgc/`: code that uses the garbage collector
- `c-library/`: the C library and what C++ needs: memory, strings, `printf`, time, exceptions.
- `jit/`: ActionScript 3 to WebAssembly. `jit.cpp` joins avmplus's compiler and AIR's interpreter, `calls.cpp` has the
  calls between them, `wasm-backend.cpp` writes the module, `method-*.cpp` a method's code in it.
- `avm1/`: lifts ActionScript 1 and 2 out of Flash Player 35's arm64 code.
  - `fp35lift/`: machine code to LLVM IR
  - `tables/`: which function, class and field of Flash Player's is which of AIR's
  - `movies/`: the two SWFs that Flash Player has inside
- `as3-api/`: changes the ActionScript part of AIR's classes to what Flash Player has.
- `codecs/`: H.264, AAC and MP3 with FFmpeg.
- `avmplus/`: makes C++ code that includes avmplus's headers (github.com/adobe/avmplus, commit 858d034, MPL 2.0) agree
  with AIR's structures.
  - `config/`, `ios-headers/`, `air32.patch`: build settings, the iOS C headers, changes of the classes
  - `checks/`: checks of that agreement

The work folder, `$W` (`~/reflashed-build/work`), has what is built. None of it may be committed:

| Folder                             |                                                                                                  |
| ---------------------------------- | ------------------------------------------------------------------------------------------------ |
| `bitcode/armv7/`, `bitcode/arm64/` | AIR's modules as Adobe compiled them                                                             |
| `passes/`                          | our LLVM passes                                                                                  |
| `objects/`                         | AIR's modules as wasm32 objects                                                                  |
| `facts/`                           | layouts, types, symbols and uses of fields in AIR's code, which Flash Player 35's are matched to |
| `avm1/`                            | ActionScript 1 and 2 as lifted, with the two movies out of Flash Player that they need           |
| `jit/`, `codecs/`                  | the objects of these parts                                                                       |
| `player/`                          | the rest of the objects, and the result: `reflashed.wasm`, `reflashed.opt.wasm`                  |
| `no-tail-calls/`                   | the same for older browsers                                                                      |
| `threads/`                         | the same with helper threads                                                                     |

`src/player/host/` is the other side of the functions that this code imports.
