# How it works

Reflashed is Adobe's AIR runtime for iOS, translated to WebAssembly, with a web page standing in for the iPad.

The iOS version of AIR is an unusual starting point for a Flash player, but it has one big advantage: Adobe shipped it
with its LLVM bitcode inside. Bitcode is what a compiler produces just before machine code, and it can be compiled again
for a different processor. Nearly everything that makes Flash behave like Flash is in there: the display list, the
rasteriser, the text engines, the video codecs and the ActionScript 3 virtual machine.

Three things are missing. AIR for iOS has no ActionScript 1 and 2, no just-in-time compiler for ActionScript 3, and
leaves some codecs to the phone. Each comes from somewhere else:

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
                              a page, the extension
```

## From bitcode to WebAssembly (`native/retarget/`)

AIR's runtime consists of 1134 modules of armv7 bitcode. `retarget.sh` takes one and produces a wasm32 object file. On
the way the module goes through several LLVM passes of ours:

1. **FreezeLayout** writes the armv7 offsets and sizes of every structure into the code. WebAssembly aligns some types
   differently, and AIR's modules, our C++ and the JIT all have to agree on where a field is.
2. **AsmFix** replaces ARM assembly. NEON code becomes WebAssembly SIMD. Where a function is assembly from start to
   finish, the plain C++ version is taken from the arm64 build of the same library.
3. **ObjcLower** turns Objective-C messages and classes into calls to a small runtime of our own
   (`apple/objc-runtime/`).
4. **ThreadCoro** turns background threads into coroutines, in the modules that have them, so that they can run on the
   page's one thread.
5. **GcSpill** makes pointers visible to MMgc, the garbage collector. MMgc looks for them on the stack, but
   WebAssembly's local variables can't be inspected from outside. So every value that lives across a call which might
   collect is also written to the stack in memory. `gc_graph.py` works out which functions can never collect; calls to
   those need no such care.

Two lists change AIR's own code along the way. `weak-symbols.txt` and `ir-patches.txt` rename a function so that ours
can take its place, or alter a single line of it. The comments in them say why.

## Standing in for the iPad (`native/apple/`, `native/platform/`)

The runtime believes it is an app on an iPad. `native/apple/` keeps up the illusion with its own versions of the
frameworks AIR calls. Files come from a virtual file system, in which the page has placed an app bundle containing the
movie. HTTP requests become `fetch()` calls. Sound goes to Web Audio, and glyphs are drawn on a canvas.

`native/platform/` has two kinds of code:

- Things that AIR for iOS lacks, or that Flash Player does differently on a web page: the context menu,
  ExternalInterface, LocalConnection, the rules for SharedObjects and the security sandbox.
- Faster versions of slow parts of the renderer, written with SIMD. They have to give the same result to the bit, and
  `tests/native` compares them with AIR's.

## ActionScript 3 (`native/jit/`)

iOS doesn't let apps compile code while they run, so AIR for iOS only has an interpreter. The compiler comes from
avmplus, the open-source version of Adobe's virtual machine. Its front end turns a method into LIR, a simple machine
language. Our back end (`wasm_backend.cpp` and `method_*.cpp`) turns LIR into a WebAssembly function. The page compiles
that and adds it to the player's function table (`src/player/host/engine/jit.ts`).

A method is compiled the first time it is called. If the compiler can't handle it, AIR's interpreter runs it instead.

Every WebAssembly module costs the browser a fixed amount of time, and browsers only have room for so many. Methods of
the same shape therefore begin by sharing one compiled module, and are compiled again later in batches of many to a
module.

avmplus was published in 2016 and is older than AIR 32. `native/avmplus/air32.patch` brings its classes in line with
AIR's layouts, and the scripts in `native/avmplus/checks/` verify that they match.

## ActionScript 1 and 2 (`native/avm1/`)

AIR for iOS can't run ActionScript 1 and 2, so that part comes out of Flash Player 35. No bitcode exists for it, only
arm64 machine code. `fp35lift` translates the machine code back to LLVM IR.

The hard part is fitting it into AIR. The two players share most of their classes, but the fields are at different
offsets. The scripts in `tables/` work out which field is which: `match_fields.py` compares how the functions that both
players have use their fields, and `lift_tables.py` runs `fp35lift`, answers the problems it reports and repeats until
everything lifts. When the lifted code calls something outside ActionScript 1 and 2, the call goes to AIR's function of
the same name. `calls.tsv` lists the exceptions.

## The browser side (`src/`)

- **`element/`** is `<reflashed-player>`. `player-element.ts` is the element itself, and `lifecycle.ts` has the states a
  movie goes through as it loads and starts. The folders in it find the page's `<object>` and `<embed>` tags (`page/`),
  read the options (`options/`), fetch the movie (`movie/`), draw the start and loading screens (`screen/`) and keep
  track of the size (`size/`). `flash-api.ts` has the methods and properties of the old plug-in.
- **`player/`** plays one movie on a canvas. `player.ts` puts together the host, the frame loop, keyboard and mouse
  (`input/`), glyphs (`text/`), full screen, menu and file dialogs (`page/`), and camera and microphone (`capture/`).
- **`player/host/`** has the functions that the WebAssembly module imports. `index.ts` collects them from the folders
  for each subject, such as `drawing/`, `media/` and `network/`. `engine/` has memory, threads and the JIT, and
  `run-loop.ts` gives the app its turns.
- **`gl/`** is OpenGL ES 2, with iOS's extensions, on top of WebGL 2.
- **`windows/`** and **`settings/`** draw the menus and windows the way Windows 7 did. The Settings panel is Flash
  Player's own movie, played in a second player.
- **`takeover/`** is shared by the extension and the userscript: replacing Flash content on other people's pages.
- **`options-page/`** is the settings page, shared by the extension and the site.
- **`common/`** has what all of them need, such as reading a SWF header.

Imports between these folders only go one way, types included, and ESLint enforces it (`eslint.config.js`). A folder may
import what is to the left of it:

    src/common -> src/gl, src/windows -> src/player -> src/settings -> src/element
        -> src/takeover, src/options-page -> extension, userscript, site

Folders side by side don't import each other. `scripts/` and `tests/` may import anything, and `src/testpage/` may
import the player and what the player may.

This creates one puzzle: the player opens the Settings panel, but the panel contains a player. So the player only says
what it needs from a panel (`player/settings-panel.ts`), and `engine.ts` hands it one when it starts.

`scripts/bundle.ts` builds two scripts from all this. `reflashed.js` is the one a page includes, and starts at
`element/index.ts`. `js/player.js` starts at `engine.ts` and is loaded along with the first movie.

## Three builds of the player

`src/element/runtime.ts` picks one for the browser:

- **`reflashed.wasm`** is the usual one.
- **`reflashed_nt.wasm`** does without WebAssembly tail calls. They make the player 6 to 10% faster, but Chrome before
  112 and Firefox before 121 don't have them, and Safari can crash when it compiles them.
- **`reflashed_mt.wasm`** uses several processors to paint and to apply filters. It splits a picture into bands, as AIR
  can, and hands them to web workers that share the player's memory (`platform/threads/helpers.h`). Scripts still run on
  one thread, and the pixels are the same.

Browsers only let a page share memory with workers if it is "cross-origin isolated", which its server decides by sending
two headers ([HOWTO.md](HOWTO.md#using-several-processors)). The `chrome` package of the extension isolates its own
pages in its manifest, so movies in its player page use the threads too. All other pages get `reflashed.wasm`, as do
computers with a single processor.

## The extension and the userscript

Both put the same player into the pages you visit, before the page's own scripts run. The shared code in `src/takeover/`
has two halves. `page/` runs inside the page, where it has no more rights than the page does, so it asks the other half
for whatever it can't do (`channel.ts`). `answering.ts` is the half that answers. In the extension that is a content
script; in the [userscript](../userscript/README.md) it is the userscript manager.

Anything that calls `chrome.*` stays in `extension/src/`. [extension/README.md](../extension/README.md) says what runs
where, and what a movie is allowed to load.
