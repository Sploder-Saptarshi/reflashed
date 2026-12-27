# The engine

From AIR's bitcode to a player: layouts, assembly, garbage collection, the JIT, memory.

## What is in AIR's iOS runtime

**The SDK.** `https://airdownload.adobe.com/air/win/download/32.0/AIRSDK_Compiler.zip`, AIR SDK 32.0.0 build 116,
465,844,003 bytes, SHA-256 `0a1fc18ea9930e0d2e5931727012f64110b5630faa5d78f8572400cef5b8d28c`. The build downloads it;
nothing of it is in the repository, and nothing of it is run.

**`lib/aot/lib/libRuntimeInterpreter.arm-air.a`** (212 MB, armv7 and arm64) is what the player is made of.

- 1149 objects for each; 1133 carry their LLVM bitcode (79 MB an architecture). The 16 without are hand-written ARM
  assembly: NEON blitters and raster loops, dither, parts of VP6, `tDecodeBool` (29 symbols used from them).
- The bitcode is from Xcode 10 (`APPLE_1_1000.11.45.5`), already optimised (`-Os`),
  `-target-abi apcs-gnu -mfloat-abi soft`. Triples `armv7-apple-ios8.0.0` (908) and `thumbv7` (225), data layout
  `e-m:o-p:32:32-f64:32:64-v64:32:64-v128:32:128-a:0:32-n32-S32`.
- It has AVM2 (avmplus, MMgc, the interpreter, all glue), the player's core, the rasteriser and filters, the GPU
  renderer, SwiftShader's software Stage3D, both text engines, the codecs (H.264 through Apple's VideoToolbox), JPEG,
  PNG, GIF, ATF, zlib, LZMA, PCRE2, RTMFP and NetStream.
- It lacks ActionScript 1 and 2's dispatch loop (`sdoactions` keeps many helpers, but nothing calls them), and the JIT:
  the modules of NanoJIT and Halfmoon are empty.

**The other library**, `libRuntimeHMAOT` with ActionScript compiled ahead of time, is of no use here: its
`AbcParser::decodeAbc` takes only references to code that was compiled before, and throws VerifyError 1107 otherwise.
Its layouts differ too: `VTable::methods` is at 64 there and at 32 in the interpreter's library. Two builds of the same
release cannot share objects.

**What it calls outside itself**: 1,021 symbols, among them CoreFoundation 160, the Objective-C runtime 115 (65 modules,
4,553 `objc_msgSend`), OpenGL ES 104, CoreGraphics 55, Audio Toolbox 30, threads and the like 69, Secure Transport 14,
libc 185, libc++ 60. There is one `__cxa_throw` in the whole library, so `lowerinvoke` is safe. 500 `_setjmp` (avmplus's
TRY). 308 NEON intrinsics in 4 modules, and 523 pieces of inline assembly in 30 modules, about 15 different ones.

## From armv7 to wasm32

Only changing the triple gives wrong code: `llc` then uses wasm32's data layout, where 64-bit values are aligned to 8
bytes and not to 4 as on armv7 iOS. Accesses by type move, accesses already lowered to bytes do not, and 64-bit variadic
arguments land elsewhere. `FreezeLayout.cpp` runs before the triple changes: every address calculation becomes one in
bytes with armv7's offset, aggregates become byte arrays or packed structures with those offsets, and 64-bit variadic
arguments are split in two. Code of ours that shares structures with AIR has to go the same way: compiled for
`armv7-apple-ios` and pushed through the same pass.

The result runs at about the speed of the same bitcode compiled natively (zlib, ETC1 decoding).

SQLite's module crashes `llc`; the player does not use it. LLVM 14 is useful for reading: it keeps typed pointers, which
name fields. It can't read LLVM 18's output, so the build stays on LLVM 18.

## avmplus's headers and AIR's layouts

avmplus (github.com/adobe/avmplus, 858d034, from 2016, MPL 2.0) is close to what AIR 32 was built from. It gives us the
JIT's front end, and headers to write C++ against AIR's objects. `avmplus/air32.patch` adds the fields that came after
2016, `avmplus/config/` has the build settings, found by trying flags against AIR's bitcode
(`avmplus/checks/force_layout.py`): DEBUGGER and TELEMETRY on, MEMORY_PROFILER, JIT and AOT off. 339 structures are then
equal in size and offsets, and so are the virtual tables of the classes we use. (The checker also reports 21 that
differ, which are artefacts of bit fields and unions.)

AIR's MMgcPortMac and MacPortUtils (Mach's virtual memory) are replaced by `platform/mmgc/mmgc_port.cpp`: WebAssembly
has no virtual memory, so blocks are aligned and always there.

**The collector's clock** must never read the same twice (`VMPI_getPerformanceCounter` there: at least 100 µs apart).
MMgc paces itself by its mark rate, bytes marked / time taken. Browsers round `performance.now()` (Firefox to 1 ms or
more), so early marking took "0 µs": the rate became infinite or NaN and nothing was collected until the 2 GB of wasm
memory were full, ending in `HandleMarkStackOverflow` and the browser's script timeout (Run 3, in some launches only).
To get it on demand, round `performance.now` down to 100 ms in an init script: memory then grows while playing.

## The interpreter

`interpBoxed` contains a setjmp, for methods with exception handlers. LLVM's lowering of setjmp wraps the whole dispatch
loop for it, which made the interpreter 5 to 8 times slower than native. `split_interpreter.py` makes two copies:
methods without handlers run in one without the setjmp, and are then 1.1 to 1.8 times slower than native.

It is a plain switch interpreter, about 60 ns per iteration of an empty loop even natively. That is why there is a JIT.

## The JIT

The front end is avmplus's own (CodegenLIR, its verifier, nanojit's LIR library), compiled against AIR's layouts with
on-stack replacement, interface method tables and Halfmoon off. Fields that only a JIT build has are gated by
`REFLASHED_JIT` in the avmplus patch, and became statics, so that every class keeps AIR's layout (`diff_jit_layouts.py`
checks it). `prepare_jit.py` gives the JIT's own Verifier, FrameState and so on names of the same length, so that AIR's
stay untouched, and drops every definition AIR already has.

AIR protects its pointers with secrets of its own: lists with `Secrets::avmSecrets.values[301]`, ByteArray's buffers
with `Secrets::byteArrayBufferKey`. The patched headers and CodegenLIR's inline check for Vectors use the same.

**How it gets in** (`jit.cpp`). `BaseExecMgr::verifyMethod` is virtual, so the virtual table is copied with ours in it
once the built-in pool is there. A method is compiled unless it is native, a static initialiser or failed before;
otherwise AIR's verifyMethod runs, plus an entry from compiled code into the interpreter, which AIR leaves null. AIR's
interpreter library has no interface method tables: `reflashed_jit_iface` (`calls.cpp`) finds the method through the
receiver's traits, cached per call site and flushed before every sweep of the collector.

**The back end** (`wasm-backend.cpp`; a method's code in `method-*.cpp`) writes one wasm module per method. A setjmp
becomes wasm's own try and catch. Every value is a local.

**Loops are loops of wasm** (`method-order.cpp`). LIR has a loop's condition at the end and a jump to it from before the
loop. Written in that order, every backward jump went through one `br_table` around the whole method, and the browsers'
compilers saw no loop at all, so they kept nothing in registers over it. The blocks are now written with a loop's header
first and the rest of the loop after it; the loops are found as Havlak does. What cannot be written so (a loop entered
in two places, or one that a longjmp comes back into) still goes through the `br_table`.

**Variables are locals, too** (`method-variables.cpp`). CodegenLIR stores ActionScript's variables in the frame and
loads them anew in each block. Loads now read a wasm local. The stores stay, because the collector looks in the frame.
Places whose address goes anywhere (a call, a setjmp's catch) are left alone. The same is done with the counter that
says when a loop has to look for the script time limit (`pollLoop`), in loops that call nothing else.

These locals are not counted in what `writeBody` takes for the browser's own stack, so recursion ends as deep as it did
before them. It costs headroom: in Chromium with `--stack-size=750` (984 is usual), recursion through `valueOf` ends in
the browser's RangeError instead of ActionScript's error, with 4 variables already. With the usual stack Chromium,
Chrome 95 and Firefox 100, 115 and the current one all give ActionScript's error, with up to 900 variables. Safari was
not tried.

**Helpers written into the method** (`method-inline.cpp`): Number to int, atom to int, Number to atom, `==`, `===` and
`%` of ints. Only the usual case, which has to be the helper's result to the bit; -0, NaN and what is out of range call
the helper as before. `fmod` (`c-library/math.c`) works out whole numbers itself instead of calling the browser.

A benchmark of loops, in Chromium, times as fast as before these three: ints 1.6, Numbers 1.7, Vector 4.5, sieve 1.9,
Mandelbrot 1.6, method calls 1.2, ByteArray 1.2, `switch` 2.1, Array 1.0. A game gains a few percent, as most of its
time is in the player and not in its own code.

| milliseconds, Node 22                     | interpreter | JIT       |
| ----------------------------------------- | ----------- | --------- |
| integer loop, 30M iterations              | 2860-3640   | 69-83     |
| Number loop, 10M                          | 1370-2230   | 31-32     |
| recursive fib(27), late-bound calls       | 154-157     | 50-75     |
| chain of 3M arrays (mostly the collector) | 2240-2450   | 1660-1880 |

**Methods that return a Number** can't be called through `env->_implFPR` directly: a new MethodEnv's entry is
`BaseExecMgr::delegateInvoke`, which returns an Atom, and wasm checks signatures. The entry is compared with that before
the call, and `resolveNumberMethod` resolves it first, as delegateInvoke itself does.

**Frames are shared as nanojit shares them.** The back end gave every `LIR_allocp` and every spilled value a place of
its own in the frame. CodegenLIR makes one allocp per call for the arguments, so SSF2 (supersmashflash.com) had a method
with a 1,001,820-byte frame: past the 480 KB the #1023 check allows, and throwing that StackOverflowError recursed until
the player ran out of memory ("memory access out of bounds", about 10 s into loading; Flash Player plays it). Now
`shareAllocations` gives allocps with disjoint lifetimes the same place (definition to last use, `LIR_livep` included,
which is how CodegenLIR keeps one across a loop, as nanojit's `arReserve` and `arFree` see it), and a spilled value's
slot goes with its wasm local. An allocp whose address is stored, or used in arithmetic, keeps its own place. Smaller
frames also let recursion go deeper.

**Making the browser compile less.** When SSF2 first punches, some 470 small methods are compiled, and nearly all the
time the browser takes is a fixed cost for each module: about 50 µs, where another instance of a module it has costs 2
µs, and 474 empty modules take as long as most of the real ones. Methods of one shape differ only in large constants
(addresses of traits and names, functions) and in the offsets of fields. So the back end writes a small method twice:
the module of its own, and a shared one that reads those values from a table in memory, whose address it imports
(`host_jit_compile` gets both, and the page keeps the shared modules by their bytes). The 474 have some 170 shapes by
constants and load offsets, fewer with store offsets; compiling them took 10 ms instead of 27 in Chromium and 13 instead
of 23 in Firefox 140, measured with a rewriter in JavaScript. The shared code is a little slower (loads for constants),
so the batch is made of the modules of their own, and one that stays unfilled for a second is merged as it is: every
method ends up with the code it had before. The merged module is compiled in the background.

One imported global for the table's address is faster to compile than one for each constant (10 ms against 14). Leaving
the unused signatures out of the type section gains nothing, and rewriting the bytes in JavaScript cost more than it
saved. An access to a `LIR_allocp` now has the whole address in its offset. SSF2's load spends some 84 ms in the compile
step instead of 132.

**The table grows in steps.** Firefox tells every instance that imports a table of each growth, so one `table.grow(1)`
costs as much as there are instances: in a benchmark of small modules (Firefox 140), about 8 µs with a few hundred alive
and 364 µs with 8,000, against some 130 µs to compile and instantiate one. A profile of SSF2's first punch in Firefox
had a 1.1 s frame, 1 s of it in `host_jit_compile`, most of that in one function of libxul (no symbols; the growth is
the likely one). The table therefore grows 1,024 places at a time (`TABLE_STEP` in `jit.ts`), and growth no longer shows
in the benchmark. A place not filled yet is null, and nothing calls it.

## Pointers the collector must see

MMgc finds pointers by scanning the stack, and what wasm keeps in locals is not there. `GcSpill.cpp` therefore stores
every 32-bit value that lives across a call that may collect in a slot of its own on the stack, once, where it is
defined. Storing it before every such call instead made the interpreter 3 to 4 times slower; this way it costs 10 to
20%. `gc_graph.py` works out over the whole program which calls may collect. The JIT does the same for values used in
another block or after a call.

To find a pointer that is missing, build a player that collects all the time: in a copy of the work folder, change
MMgc's `GCPolicyManager` and `GC` to do a full collection every 60 KB and to keep no reference-counted objects back, and
run the corpus with it. Without the spills of only four modules (`NO_GC_SPILL=1`), 8 movies fail there. One movie fails
in that build now and then in any case: `worker_at_once`, whose channel closes before the message is read.

**The pass also clears its slots at the start of a function, and that must stay so.** A version that stored later,
cleared less and skipped small numbers was up to 4% faster and passed the corpus, but 30 of 404 other movies stopped:
AIR reads variables that it never set (`CTEAGLSurface::PostGLSurface` puts back a renderbuffer that it only asked for
when it multisamples), and they were 0 only because the pass had cleared that part of the stack before. That one is
patched now; nobody knows which others there are.

## Pauses of the collector

**Run 3 stuttered** every 1.4 seconds: a frame of 36 ms (2.7 is usual) in which MMgc ends its marking and sweeps. The
game makes many closures in every frame, and each was five objects in a cycle that only the collector can free: the
function, its environment, its scope, its `prototype` and that one's hash table.

- **A closure's `prototype` is made when something asks for it** (`platform/script/closure_prototypes.c`). Nearly none
  is ever asked for. Readers of the field that can meet such a function are its getter, `FunctionObject::construct` and
  `Toplevel::instanceof`; every other one reads the prototype of a class or of `Function` itself, which nothing changes.
  Until then the field holds the string "constructor" and not null, as null is what a script gets by setting it to null.
  `closures.swf` of the corpus has what was compared with Flash Player. Making a closure takes 0.6 of the time.
- **Empty pages are cleared once** (`platform/mmgc/empty_pages.c`): `GC::Sweep` called `SweepGuts` for each, which
  clears its objects one by one, and `FreeInternal` then cleared the whole page. This helps every movie.

The sweep went from 31 ms to 16.5 on the same machine, and comes every 1.8 seconds. What is left is mostly the
finalizers of dead objects (`Traits::destroyInstance`), which have to run before anything is reused. AIR's pacing is as
it was.

Comparing pictures of a player whose collector works less: `Math.random` is seeded with `VMPI_getPerformanceCounter`,
which advances by 100 µs at every reading, so with a clock that stands still the seed counts the collector's steps. With
a constant seed all 413 movies gave the same pictures, but for one that shows `System.totalMemory`.

**60 frames a second on another screen** are uneven without any pause: at 144 Hz a picture stays for 2 or 3 refreshes in
turn, at 75 Hz for 1 or 2. Flash Player has the same: on Windows its `enterFrame` comes every 16 or 17 ms whatever the
screen does, which is the same 2, 3, 2, 3, 2 at 144 Hz (3 of 5 pictures stay for 2). Showing each for as long as the
others would need another frame rate, and movies count frames. A recording at 60 fps adds repeats of its own.

## The parts that are assembly in armv7

AIR's library is fat, and its arm64 half has inline assembly in one place only, where armv7 has it in 30 modules.
`AsmFix/snippets.cpp` turns the common pieces into LLVM IR. A function with any other, or one that uses a routine that
exists as assembly only (`assembly-only.txt`), gets its arm64 body instead (`AsmFix/arm64_bodies.cpp`): structures are
matched by name, padding lined up, 64-bit fields narrowed to armv7's 32, and calls cast to armv7's signatures. A graft
that leaves any access on a structure without a match is refused. That covers 17 functions of the rasteriser,
`MatrixTransformPoint`, the dispatch of VP6 and Sorenson and `InitializeBlitLUT`. `ClipPackedShorts` is assembly in both
halves and written in C (`codec_routines.c`).

## Linking the player

Like Apple's linker with `-ObjC`: the 66 modules with Objective-C are linked whole, everything else comes from an
archive when something refers to it. The root is `main`, which starts `UIApplicationMain` with AIR's `CTApplication`. In
ARM's C++ ABI constructors and destructors return `this`: stubs in C have to as well.

**wasm-opt.** `release.sh` only packs the local variables. `-O3`, on top of what clang and lld do, made a Sploder game
some 5% slower (merging equal functions and inlining both cost), and nested objects in a ByteArray go a little deeper
without it.

## Helper threads

`reflashed_mt.wasm` (`native/build/threads.sh`, `platform/threads/helpers.c`, `src/player/host/engine/helpers.ts`). AIR
can split painting, filters, colour transforms, blits and YUV to RGB into bands for a `BackgroundThreadManager`. Its
threads are web workers here, with the same module on the same memory; the page's thread takes the jobs that no worker
has begun, so a worker that starts late or not at all costs nothing. Scripts, the collector and everything that calls
the page stay on the page's thread, and locks do nothing while there is no job.

**AIR's own bands do not give the pixels of one thread**, so:

- an edge's place in a row depends on all the steps since its first row. A band takes its edges through the rows above
  it without painting (`walk_to` in `active_edges.c`);
- a drop shadow's or glow's bands each blur a picture of their own. Our blur has bands instead (`box_blur_bands.c`);
- a filter that changes a bitmap into itself, a picture with Pixel Bender in it (its programs are modules that workers
  do not have) and text with glyphs in one place (a quicksort decides which is first) have one band (`bands.c`,
  `threads.txt`);
- a band of video may begin at an odd row, whose colours it then took from the wrong one. It begins a row earlier
  (`YUVtoRGBThread` in `helpers.c`; seen from 480 rows on, with heights like 540).

`NumberOfCPUs` stays 1 elsewhere: caches of bitmaps, video decoders and ShaderJobs behave differently with more.
`tests/movies/src/threads.as` has the cases; to compare whole movies, play them with both players and compare every
frame.

**Temporary bitmaps were not cleared** (`empty_canvas.c`): filters and `copyPixels` of a bitmap onto itself read what an
earlier picture had left, with any number of threads. They are not cleared where their size overflows: AIR makes them of
2e9 x 2e9 with hardly any memory (`as2stress/c14`). `drawWithQuality` with 8x8 or 16x16 wrote past a run's counts
(`active_edges.c` copied four).

## Objective-C and Apple's frameworks

AIR's iOS shell (controllers, views, text input, sound, camera) is 64 modules of Objective-C. They run as they are, on a
small runtime, and the frameworks they use are written anew for the browser, so that as much of AIR as possible stays
AIR.

- `ObjcLower.cpp` turns `objc_msgSend` into a lookup and an indirect call with the call site's own signature. A nil
  receiver gets a function that returns zero, one for each signature. Selectors have one address across all modules.
- `apple/objc-runtime/` has classes (instance variables slide when our superclass is bigger than Apple's), categories,
  `+load` and `+initialize`, method caches, retain counts, properties and blocks.
- The frameworks are Foundation, CoreFoundation, UIKit, CoreGraphics, CFNetwork and NSURLSession over fetch, Audio,
  libdispatch on the run loop, a keychain, and EAGL.
- **Variadic methods**: clang makes a variadic call only where it sees a variadic declaration, and an armv7 callee reads
  the arguments from elsewhere otherwise. ObjcLower makes calls to known variadic selectors anew, and sending an
  undeclared selector is a compile error.
- `performSelector:`, targets and actions, timers and observers call a method with the arguments and result of its type
  encoding: calling a void method as one that returns an object traps in wasm.

**What AIR's launcher expects**: the app descriptor's values in Info.plist; `UILaunchStoryboardName`, or the stage is
turned by 90 degrees; device orientation landscape-left (3) with interface orientation landscape-right (4). AIR may
release its drawable after a frame and ask for another one.

**Stage3D's direct mode**: the display list reaches the screen only through `Context3D.present`. A movie that presents
once shows what the display list was at that time.

## Where iOS differs from a browser

- **The screen's framebuffer.** iOS has none of the window system's, and AIR binds 0 when it means the screen. `gles.ts`
  maps 0 to the framebuffer with EAGL's drawable.
- **Big files**: AIR reads files over 64 KB on a thread. `ir-patches.txt` sends every file down the synchronous path.
- **Stage3D's standard profile** needs "OpenGL ES 3.0" in `GL_VERSION`. AIR's rule that `configureBackBuffer`'s depth
  and stencil flag has to match the app descriptor (error 3709) is dropped, since Flash Player has no such descriptor.
- **The keyboard**: AIR for iOS has no path for a hardware keyboard. `keyboard_events.py` makes `reflashed_key_event`
  out of `CTPlayer::PostKeyboardEvent`, which sends down, press and up in one.

## isle.swf: a huge JIT method; members of NSSet

- **isle.swf** (a 440 MB CrossBridge/FlasCC game, 554 MB uncompressed): the browser rejected one JIT module ("local
  count too large"): the back end gave every LIR value its own wasm local and V8 allows 50,000 per function. The method
  then ran in AIR's interpreter, with two stalls of 2.4-3.2 s before the LEGO logo. Now `assignLocals` shares locals
  between values whose live ranges don't overlap (LIR is SSA in program order; a value lives from its definition to its
  last use, stretched to the source of every back edge whose label it is live across, and to the end when it is live
  across the setjmp resume point); an allocp has none, its address being the frame plus an offset. A method that still
  needs more than 49,000 locals, or a body over 7.6 MB, stays in the interpreter without being sent to the browser.
  isle: 0 rejected, stalls 1.7-1.9 s and 1.2 s, LEGO logo at 20.5-22.5 s instead of 25-26 s (headless SwiftShader).
- **`[unimpl] InterruptionListener copyWithZone:`**: our NSSet stored members as dictionary keys, which copies them;
  NSSet only retains. AIR's CTAudioSessionManager keeps its InterruptionListener objects (not NSCopying) in an
  NSMutableSet. FWDict has `fwRetainKeys` now; NSSet's dictionary retains its keys.

## Memory of big movies

**Memory** (sm64, isle). c-library/memory.c has a coalescing allocator for big blocks; JIT modules are merged in
batches; SWFs over 1 MB stay outside wasm memory (platform/system/file_system.c "held" files). isle: 1467 -> 1047 MB at
the peak.

## Crashes

**Crashes.** AVM1's string comparison wrote past a buffer. A heap growth close to 4 GB wrapped
(platform/system/gc_heap.c). Endless recursion ends in #1023 at the wasm stack's limit. Long trace lines are no longer
cut.

## Memory after a restart, and large blocks

**After `destroy()` nothing may point at the player**, or its whole wasm memory stays (72 MB per restart in a small
game). What did: an open MessagePort with a handler (the threads' `chan`), the cursor timer, a function put over
`gl.getError` (the element keeps its canvas, the canvas its context, the context our closure),
`PermissionStatus.onchange`, and the ExternalInterface callbacks, which are methods on the element: they go away with
the movie now. A test looks for them with WeakRefs after a forced collection. With a big canvas the process still grows
for about a dozen restarts and then stays level (measured over 18): every player is collected by then, so it is probably
Chromium keeping the buffers of recent WebGL contexts.

**The movie's file** is not kept twice: the player has it in its own memory, so the element and `host_file_read` drop
theirs (over 1 MB) and fetch it again (from the browser's cache) if the movie is started again.

**Blocks of 1 MB and more** come straight from malloc now and go back when they are freed (MMgc's `LargeAlloc`, as on
Windows; it was off because wasm has no virtual memory, see `mmgc_port.cpp` and `ir-patches.txt`). In the heap's own
regions a growing ByteArray left every earlier size behind, and small blocks in a region's tail kept it from being
released. isle: 1065 -> 862 MB (528 of them are the unpacked SWF). Checked against Adobe's player: lengths over the
limit (Error #1000), growing, shrinking, zeroed memory, compress, Vectors, domainMemory resized while in use, large
BitmapData. A 512 MB string or `new Vector.<Number>(0x1fffffff)` stops both players.

## Out of memory; damaged files

**Out of memory**: AIR shuts the player down from inside itself and waits for its own thread, so the page hung. The
movie stops now (`CorePlayer::OutOfMemoryShutdown`, platform/system/script_timeout.c). Adobe's process ends there.

**Damaged movies** (`npm run fuzz:files`): copies of 772 movies with 1 to 12 random changes each. The first 1600 or so
found the two hangs above (endless script, out of memory) and no traps; 1200 more with both fixed found nothing.

**Damaged files that movies load** (`DATA=1 npm run fuzz:files`): PNG, JPEG, GIF, SWF, MP3, FLV, MP4 and plain data for
zlib, AMF, XML, JSON, CSS, regular expressions and shaders. A PNG whose data is cut or wrong stopped the movie:
`SObject::BuildEdges` asks the fill's bitmap whether its edges snap to pixels, but a bitmap that does not decode has
turned the fill into a plain colour by then, and the pointer was colour bytes. The answer was not used (edges are not
snapped, as on Windows), so `ir-patches.txt` takes the question out.
