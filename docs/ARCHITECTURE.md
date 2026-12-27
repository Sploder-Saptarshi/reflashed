# How it works

```
 AIR SDK 32 (iOS runtime,         Flash Player 35           avmplus              FFmpeg
 armv7 LLVM bitcode)              (arm64 debugger)          (open source)
        |                               |                       |                   |
    retarget/                         avm1/                    jit/                codecs/
   LLVM passes, patches          lift AS1 and AS2       AS3 to wasm compiler   H.264, AAC, MP3
        |                               |                       |                   |
        +-------------------------------+-----------+-----------+-------------------+
                                                    |
                         apple/ (iOS's frameworks), platform/, c-library/
                                                    |
                                             reflashed.wasm
                                                    |  imported functions
                                       src/player/host/ (TypeScript)
                                                    |
                    src/element/ (<reflashed-player>)      src/gl/ (OpenGL ES on WebGL 2)
                                                    |
                              a page, the site's viewer, the extension
```

## From bitcode to WebAssembly (`native/retarget/`)

AIR's iOS runtime is 1134 modules of armv7 bitcode. `retarget.sh` turns one into a wasm32 object:

1. **FreezeLayout** writes the armv7 offsets and sizes of every structure into the code. wasm32 aligns some types
   differently, and AIR's modules, our C++ and the JIT have to agree on them.
2. **AsmFix** replaces ARM assembly. NEON code becomes SIMD; for functions that are nothing but assembly, the plain C++
   version is taken from the arm64 build of the same library.
3. **ObjcLower** turns Objective-C messages and classes into calls of our small runtime (`apple/objc-runtime/`).
4. `weak-symbols.txt` and `ir-patches.txt` change AIR's own code: they give a function another name, so that ours can
   stand in for it, or change a line of it. The comments there say why.
5. **ThreadCoro** makes coroutines of the background threads of some modules: they run on the page's thread.
6. **GcSpill**: the garbage collector (MMgc) looks for pointers on the stack, but WebAssembly's local variables are out
   of its reach. Every value that lives across a call which may collect is stored on the stack in memory first.
   `gc_graph.py` finds the functions that can never collect, for which this is not needed.

## The platform (`native/apple/`, `native/platform/`)

The runtime believes it is an app on an iPad. The frameworks in `apple/` answer it: files come from a virtual file
system in which the page has put an app bundle with the movie, HTTP from the browser's `fetch()`, sound goes to Web
Audio, and glyphs are drawn on a canvas.

`platform/` has two kinds of code. Some is what AIR for iOS lacks or does otherwise than Flash Player on a web page: the
context menu, ExternalInterface, LocalConnection, SharedObject rules, the security sandbox. Some replaces slow parts of
the renderer by SIMD code with the same results to the bit; `tests/native` compares them with AIR's.

## ActionScript 3 (`native/jit/`)

iOS does not allow compiling at run time, so AIR for iOS only has an interpreter. Its open-source sibling avmplus has
the compiler's front end, which turns a method into LIR, a simple machine language. The back end (`wasm-backend.cpp`,
`method-*.cpp`) makes a WebAssembly function of that, and the page (`src/player/host/engine/jit.ts`) compiles it and
puts it into the player's function table. That happens when a method is first called; what the compiler cannot take runs
in AIR's interpreter. Methods of the same shape start out sharing one compiled module, and are later compiled again in
batches, many to a module (compiling a module has a fixed cost, and browsers have room for only so many).

avmplus is older than AIR 32. `avmplus/air32.patch` changes its classes to AIR's layouts; `avmplus/checks/` checks that.

## ActionScript 1 and 2 (`native/avm1/`)

AIR has no AVM1. `fp35lift` translates that part of Flash Player 35 from arm64 machine code back to LLVM IR. Both
players share most of their classes, though at other offsets. The scripts in `tables/` find the counterparts:
`match_fields.py` compares how the same functions of both players use their fields, and `lift_tables.py` runs `fp35lift`
and answers what it asks until it lifts everything. Calls that leave AVM1 go to AIR's function of the same name;
`calls.tsv` has the exceptions.

## The page's side (`src/`)

The imports between these folders go one way, types included, and the linter keeps it so (`eslint.config.js`). Each may
import only what is before it:

    src/common -> src/gl, src/windows -> src/player -> src/settings -> src/element
        -> src/takeover, src/options-page -> extension, userscript, site

Folders side by side do not import each other. `scripts/` and `tests/` may import anything; `src/testpage/` imports what
the player may, and the player.

- `element/`: `<reflashed-player>`. `player-element.ts` is the element, `lifecycle.ts` the states of loading and
  starting its movie; around them are finding the page's `<object>` and `<embed>` (`page/`), the options (`options/`),
  getting the movie's file (`movie/`), the start and loading screens (`screen/`), its size (`size/`), and the methods
  and properties of Flash's plug-in (`flash-api.ts`).
- `player/`: one movie on a canvas. `player.ts` puts it together: the host (`movie-host.ts`), the frame loop, keyboard
  and pointer (`input/`), glyphs (`text/`), full screen, menu and file dialogs (`page/`), camera and microphone
  (`capture/`).
- `player/host/`: the functions that the player imports. `index.ts` collects them from `engine/` (memory, threads, the
  JIT), `drawing/`, `media/`, `network/`, `files/`, `language/` and `page/`; `run-loop.ts` runs the app's turns.
- `gl/`: OpenGL ES 2 with iOS's extensions, on WebGL 2.
- `windows/`, `settings/`: windows and menus as Windows 7 drew them; the Settings panel is Flash Player's own movie. It
  plays in a second player, so the player does not import it: `engine.ts` hands it to `start()`
  (`player/settings-panel.ts` says what the player calls).
- `takeover/`: what takes a page's Flash content over and answers it, for the extension and the userscript.
  `options-page/`: the settings page, for the extension's options and the site.
- `common/`: what any of them may need, such as the wasm memory's view and the SWF header.

`scripts/bundle.ts` makes two scripts of it: `reflashed.js` (`element/index.ts`), which a page includes, and
`js/player.js` (`engine.ts`), loaded with the first movie.

## Three builds

The element chooses (`src/element/runtime.ts`):

- `reflashed.wasm` is for most.
- `reflashed_nt.wasm` has no WebAssembly tail calls. They make the player 6 to 10% faster, but Chrome before 112,
  Firefox before 121 and Safari lack them or crash in them.
- `reflashed_mt.wasm` paints and filters with several processors (`platform/threads/helpers.h`): AIR's own bands of a
  picture run in web workers on the same memory. Browsers share memory with workers only on a page that is "cross-origin
  isolated", which its server decides with two headers. Other pages, the extension and computers with one processor get
  `reflashed.wasm`. Scripts always have one thread, and the pixels are the same.

## The extension (`extension/`)

It puts the same scripts into every page, before the page's own. [extension/README.md](../extension/README.md) says what
runs where and what a movie may load.

In `src/takeover/`, `page/` runs in the page and asks (`channel.ts`); `answering.ts` is the side that has rights and
answers. The extension's content script is one such side, the [userscript](../userscript/README.md) the other. What
calls `chrome.*` stays in `extension/src/`: it hands `src/takeover/policy.ts` the way to the web and
`src/options-page/settings.ts` the place where the settings are kept.
