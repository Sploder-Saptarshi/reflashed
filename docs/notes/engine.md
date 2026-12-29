# The engine

How AIR's bitcode becomes a player: layouts, assembly, the JIT, the garbage collector, Objective-C and memory.

## What is in AIR's iOS runtime

The build downloads AIR SDK 32.0.0 build 116 from
`https://airdownload.adobe.com/air/win/download/32.0/AIRSDK_Compiler.zip` (465,844,003 bytes, SHA-256
`0a1fc18ea9930e0d2e5931727012f64110b5630faa5d78f8572400cef5b8d28c`). None of it is in the repository, and none of it is
run.

The player is made from `lib/aot/lib/libRuntimeInterpreter.arm-air.a` (212 MB, for armv7 and arm64).

- For each architecture it has 1149 objects, of which 1133 carry their LLVM bitcode (79 MB). The other 16 are
  hand-written ARM assembly: NEON blitters and raster loops, dithering, parts of VP6, `tDecodeBool`. We need 29 symbols
  from them.
- The bitcode is from Xcode 10 (`APPLE_1_1000.11.45.5`) and already optimised (`-Os`), with
  `-target-abi apcs-gnu -mfloat-abi soft`. The triples are `armv7-apple-ios8.0.0` (908 modules) and `thumbv7` (225), the
  data layout is `e-m:o-p:32:32-f64:32:64-v64:32:64-v128:32:128-a:0:32-n32-S32`.
- It contains AVM2 (avmplus, MMgc, the interpreter and all glue), the player's core, the rasteriser and filters, the GPU
  renderer, SwiftShader's software Stage3D, both text engines, the codecs (H.264 through Apple's VideoToolbox), JPEG,
  PNG, GIF, ATF, zlib, LZMA, PCRE2, RTMFP and NetStream.
- It lacks the interpreter for ActionScript 1 and 2 (`sdoactions` has many helpers that nothing calls) and the JIT (the
  modules of NanoJIT and Halfmoon are empty).

The SDK's other library, `libRuntimeHMAOT`, is for ActionScript compiled ahead of time and of no use here. Its
`AbcParser::decodeAbc` only takes references to code compiled before, and throws VerifyError 1107 otherwise. The two
can't share objects either, because their layouts differ: `VTable::methods` is at 64 there and at 32 in the
interpreter's library.

The library calls 1,021 symbols outside itself: 160 in CoreFoundation, 115 in the Objective-C runtime (from 65 modules,
with 4,553 calls of `objc_msgSend`), 104 in OpenGL ES, 55 in CoreGraphics, 30 in Audio Toolbox, 69 for threads and the
like, 14 in Secure Transport, 185 in libc and 60 in libc++. There is a single `__cxa_throw`, so `lowerinvoke` is safe.
There are 500 calls of `_setjmp` (avmplus's TRY), 308 NEON intrinsics in 4 modules, and 523 pieces of inline assembly in
30 modules, about 15 of them different.

## From armv7 to wasm32

It isn't enough to change the triple. `llc` then uses wasm32's data layout, which aligns 64-bit values to 8 bytes, while
armv7 iOS aligns them to 4. Accesses by type move. Accesses that were already lowered to bytes don't. 64-bit variadic
arguments land in other places.

`FreezeLayout.cpp` therefore runs before the triple changes. It turns every address calculation into one in bytes with
armv7's offset, turns aggregates into byte arrays or packed structures with those offsets, and splits 64-bit variadic
arguments in two. Code of ours that shares structures with AIR goes the same way: it is compiled for `armv7-apple-ios`
and pushed through the same pass.

The result runs at about the speed of the same bitcode compiled natively (measured with zlib and ETC1 decoding).

SQLite's module crashes `llc`, but the player doesn't need it. For reading the bitcode, LLVM 14 is handy, because it
still has typed pointers and so names fields. It can't read LLVM 18's output, so the build uses LLVM 18.

## The parts that are assembly in armv7

Only one place in the arm64 half of the library has inline assembly, against 30 modules in the armv7 half.
`AsmFix/snippets.cpp` turns the common pieces into LLVM IR. A function that has any other piece, or uses a routine that
only exists as assembly (`assembly-only.txt`), gets its arm64 body instead (`AsmFix/arm64_bodies.cpp`).

To graft such a body, structures are matched by name, padding is lined up, 64-bit fields are narrowed to armv7's 32
bits, and calls are cast to armv7's signatures. If any access is left on a structure without a match, the graft is
refused. This covers 17 functions of the rasteriser, `MatrixTransformPoint`, the dispatch of VP6 and Sorenson, and
`InitializeBlitLUT`. `ClipPackedShorts` is assembly in both halves, so it is written in C (`codec_routines.c`).

AIR's hardened integers carry checksums with a secret, and the two architectures keep it in different places. Grafted
code reads `avmSecrets` as 64-bit entry 57 where armv7 code uses 32-bit entry 49. Before that was handled, every check
in a grafted function failed, and the player shut down as soon as a movie used a BlurFilter. `arm64_bodies.cpp` maps the
entries (57 to 49, 287 to 236, 338 to 676, 475 to 156; matched by how often each is used) and loads them as 32 bits.

## avmplus's headers and AIR's layouts

avmplus (github.com/adobe/avmplus, commit 858d034 of 2016, MPL 2.0) is close to what AIR 32 was built from. We take the
JIT's front end from it, and the headers for writing C++ against AIR's objects.

`avmplus/air32.patch` adds the fields that came after 2016. `avmplus/config/` has the build settings, which were found
by trying flags against AIR's bitcode (`avmplus/checks/force_layout.py`): DEBUGGER and TELEMETRY on, MEMORY_PROFILER,
JIT and AOT off. With that, 339 structures have the same size and offsets, and the virtual tables of the classes we use
match. The checker also reports 21 that differ, but those are artefacts of bit fields and unions.

`platform/mmgc/mmgc_port.cpp` replaces AIR's MMgcPortMac and MacPortUtils, which use Mach's virtual memory. WebAssembly
has none, so blocks are aligned and always there.

## The interpreter

`interpBoxed` contains a setjmp, for methods with exception handlers. LLVM lowers it by wrapping the whole dispatch
loop, which made the interpreter 5 to 8 times slower than native. `split_interpreter.py` makes two copies, so that
methods without handlers run in one without the setjmp. Those are 1.1 to 1.8 times slower than native.

It is a plain switch interpreter that takes about 60 ns for each turn of an empty loop, even natively. That is why there
is a JIT.

## The JIT

The front end is avmplus's own (CodegenLIR, its verifier, nanojit's LIR library), compiled against AIR's layouts with
on-stack replacement, interface method tables and Halfmoon off. Fields that only a JIT build has became statics, behind
`REFLASHED_JIT` in the avmplus patch, so that every class keeps AIR's layout. `diff_jit_layouts.py` checks this.

`prepare_jit.py` gives the JIT's own Verifier, FrameState and so on new names of the same length, so that AIR's stay
untouched, and drops every definition that AIR already has. AIR also scrambles some pointers with secrets: lists with
`Secrets::avmSecrets.values[301]`, ByteArray's buffers with `Secrets::byteArrayBufferKey`. The patched headers and
CodegenLIR's inline check for Vectors use the same ones.

**Getting in** (`jit.cpp`). `BaseExecMgr::verifyMethod` is virtual, so once the built-in pool is there, the virtual
table is copied with our function in it. A method gets compiled unless it is native, is a static initialiser, or failed
before. Otherwise AIR's `verifyMethod` runs, and we add an entry from compiled code into the interpreter, which AIR
leaves null.

AIR's interpreter library has no interface method tables. `reflashed_jit_iface` (`calls.cpp`) finds the method through
the receiver's traits. The result is cached at each call site and flushed before every sweep of the collector.

**The back end** (`wasm_backend.cpp`, with a method's code in `method_*.cpp`) writes one WebAssembly module per method.
A setjmp becomes WebAssembly's own try and catch, and every value is a local.

| Milliseconds, Node 22                     | Interpreter | JIT       |
| ----------------------------------------- | ----------- | --------- |
| Integer loop, 30M iterations              | 2860-3640   | 69-83     |
| Number loop, 10M iterations               | 1370-2230   | 31-32     |
| Recursive fib(27), late-bound calls       | 154-157     | 50-75     |
| Chain of 3M arrays (mostly the collector) | 2240-2450   | 1660-1880 |

**Methods that return a Number** can't be called through `env->_implFPR` directly. The entry of a new MethodEnv is
`BaseExecMgr::delegateInvoke`, which returns an Atom, and WebAssembly checks signatures. So the entry is compared with
that before the call, and `resolveNumberMethod` resolves it first, as delegateInvoke itself does.

### Faster code

**Loops are real loops** (`method_order.cpp`). In LIR a loop's condition is at the end, and the code before the loop
jumps to it. Written in that order, every backward jump went through one `br_table` around the whole method. The
browsers' compilers saw no loop at all, so they kept nothing in registers over it. Now a loop's header is written first
and the rest of the loop after it. The loops are found with Havlak's algorithm. A loop that is entered in two places, or
that a longjmp comes back into, can't be written like that and still uses the `br_table`.

**Variables are locals** (`method_variables.cpp`). CodegenLIR keeps ActionScript's variables in the stack frame and
loads them again in every block. Loads now read a WebAssembly local. The stores stay, because the collector looks in the
frame. Places whose address goes elsewhere (to a call, or a setjmp's catch) are left alone. The counter that says when a
loop has to check the script time limit (`pollLoop`) gets the same treatment in loops that call nothing else.

`writeBody` doesn't count these locals towards the browser's stack, so recursion ends as deep as it did before, but with
less headroom. In Chromium with `--stack-size=750` (the usual is 984), recursion through `valueOf` ends in the browser's
RangeError instead of ActionScript's error, with as few as 4 variables. At the usual size, Chromium, Chrome 95 and
Firefox 100, 115 and current all give ActionScript's error, with up to 900 variables. Safari wasn't tried.

**Helpers are written into the method** (`method_inline.cpp`): Number to int, atom to int, Number to atom, `==`, `===`
and `%` of ints. Only the usual case is inlined, and it has to give the helper's result to the bit. For -0, NaN and
anything out of range the helper is called as before. `fmod` (`c-library/math.c`) computes whole numbers itself instead
of calling the browser.

Together, these three made a benchmark of loops in Chromium this many times as fast: ints 1.6, Numbers 1.7, Vector 4.5,
sieve 1.9, Mandelbrot 1.6, method calls 1.2, ByteArray 1.2, `switch` 2.1, Array 1.0. A game gains a few percent, as most
of its time goes into the player and not into its own code.

### Smaller frames

The back end used to give every `LIR_allocp` and every spilled value its own place in the frame. CodegenLIR makes one
allocp per call for the arguments, so a method of SSF2 (supersmashflash.com) had a frame of 1,001,820 bytes. The check
for error #1023 allows 480 KB. Throwing that StackOverflowError recursed until the player ran out of memory, about 10
seconds into loading, in a game that Flash Player plays.

`shareAllocations` now does what nanojit does (`arReserve` and `arFree`) and gives allocps with disjoint lifetimes the
same place. A lifetime runs from the definition to the last use, including `LIR_livep`, which is how CodegenLIR keeps
one alive across a loop. A spilled value's slot goes with its WebAssembly local. An allocp whose address is stored or
used in arithmetic keeps its own place. Smaller frames also let recursion go deeper.

### Very large methods

The browser rejected one method of isle.swf, a 440 MB game made with CrossBridge, with "local count too large". Every
LIR value had its own local, and V8 allows 50,000 in a function. The method ran in the interpreter instead, with two
stalls of 2.4 to 3.2 seconds.

`assignLocals` now shares locals between values whose live ranges don't overlap. LIR is SSA in program order, so a value
lives from its definition to its last use. That is stretched to the source of every back edge whose label it is live
across, and to the end of the method if it is live across the point where a setjmp resumes. An allocp needs no local, as
its address is the frame plus an offset. A method that still needs over 49,000 locals, or has a body over 7.6 MB, stays
in the interpreter without being sent to the browser. In isle none is rejected now, the stalls are 1.7 to 1.9 s and 1.2
s, and the LEGO logo appears after 20.5 to 22.5 s instead of 25 to 26.

### Making the browser compile less

When a character first punches in SSF2, some 470 small methods are compiled. Nearly all the time goes into a fixed cost
for each module, about 50 µs, while another instance of a module the browser already has costs 2 µs. Compiling 474
_empty_ modules takes as long as most of the real ones.

Methods of the same shape only differ in large constants (addresses of traits, names and functions) and in the offsets
of fields. So the back end writes a small method twice. One is a module of its own. The other is a shared module, which
reads those values from a table in memory whose address it imports. `host_jit_compile` gets both, and the page keeps the
shared modules by their bytes. The 474 methods have about 170 shapes, if constants and the offsets of loads are taken
out; taking out those of stores gives fewer. Compiling them took 10 ms instead of 27 in Chromium, and 13 instead of 23
in Firefox 140 (measured with a rewriter in JavaScript). Loading SSF2 now spends about 84 ms compiling instead of 132.

The shared code is slightly slower, because it has to load its constants. So batches are made from the methods' own
modules, and a batch that hasn't filled up within a second is merged as it is. In the end every method has the code it
had before. The merged module is compiled in the background.

Things we tried: importing one global for the table's address is faster to compile than one for each constant (10 ms
against 14). Leaving unused signatures out of the type section gains nothing. Rewriting the bytes in JavaScript cost
more than it saved. An access to a `LIR_allocp` now has the whole address in its offset.

**The function table grows 1,024 places at a time** (`TABLE_STEP` in `jit.ts`). Firefox tells every instance that
imports a table each time it grows, so one `table.grow(1)` costs more the more instances there are. In a benchmark of
small modules in Firefox 140 it was about 8 µs with a few hundred instances and 364 µs with 8,000, while compiling and
instantiating one takes about 130 µs. A profile of SSF2's first punch in Firefox had a frame of 1.1 s, with 1 s in
`host_jit_compile` and most of that in one function of libxul. We have no symbols for it, but the growth is the likely
one. In steps, growth no longer shows in the benchmark. A place that isn't filled yet is null, and nothing calls it.

## Pointers the collector must see

MMgc finds pointers by scanning the stack, and it can't see what WebAssembly keeps in locals. So `GcSpill.cpp` stores
every 32-bit value that lives across a call that may collect in a stack slot of its own, once, where it is defined. This
costs 10 to 20%. An earlier version stored it before every such call, which made the interpreter 3 to 4 times slower.
`gc_graph.py` works out over the whole program which calls may collect. The JIT does the same for values used in another
block or after a call.

**The pass also clears its slots at the start of a function, and that must stay.** A version that stored later, cleared
less and skipped small numbers was up to 4% faster and passed the corpus, but 30 of 404 other movies stopped working.
AIR reads variables that it never set, and they were 0 only because the pass had cleared that part of the stack before.
For example, `CTEAGLSurface::PostGLSurface` puts back a renderbuffer that it only asked for when it multisamples. That
one is patched, but nobody knows which others there are.

**To find a pointer that is missing**, build a player that collects all the time. In a copy of the work folder, change
MMgc's `GCPolicyManager` and `GC` to do a full collection every 60 KB and to hold back no reference-counted objects.
Then run the corpus. If you leave out the spills of only four modules (`NO_GC_SPILL=1`), 8 movies fail in it. One movie,
`worker_at_once`, sometimes fails in that build anyway, because its channel closes before the message is read.

## The collector's clock and pauses

**The clock must never read the same twice** (`VMPI_getPerformanceCounter`: at least 100 µs apart). MMgc paces itself by
its mark rate, which is bytes marked divided by time taken. Browsers round `performance.now()`, Firefox to 1 ms or more,
so early marking took "0 µs" and the rate became infinite or NaN. Nothing was collected until the 2 GB of memory were
full, which ended in `HandleMarkStackOverflow` and the browser's script timeout. This happened in some launches of
Run 3. To get it every time, round `performance.now` down to 100 ms in an init script, and memory grows while you play.

**Run 3 stuttered every 1.4 seconds**, with a frame of 36 ms instead of the usual 2.7, in which MMgc finishes marking
and sweeps. The game makes many closures in every frame. Each was five objects in a cycle that only the collector can
free: the function, its environment, its scope, its `prototype`, and that one's hash table. Two changes helped:

- **A closure's `prototype` is made when something asks for it** (`platform/script/closure_prototypes.c`), which hardly
  ever happens. Three readers of the field can meet a function without one: its getter, `FunctionObject::construct` and
  `Toplevel::instanceof`. All others read the prototype of a class or of `Function` itself. Until it is made, the field
  holds the string "constructor". Null wouldn't do, because that is what a script gets after setting it to null. The
  corpus movie `closures.swf` has what we compared with Flash Player. Making a closure takes 0.6 of the time.
- **Empty pages are cleared once** (`platform/mmgc/empty_pages.c`). `GC::Sweep` called `SweepGuts`, which clears a
  page's objects one by one, and `FreeInternal` then cleared the whole page again. This helps every movie.

The sweep went from 31 ms to 16.5 on the same machine and comes every 1.8 seconds. What remains is mostly the finalizers
of dead objects (`Traits::destroyInstance`), which have to run before anything is reused. AIR's pacing is unchanged.

**If you compare pictures** of two players and one collects less, beware of `Math.random`. It is seeded with
`VMPI_getPerformanceCounter`, which advances by 100 µs at every reading, so with a clock that stands still the seed
counts the collector's steps. With a constant seed all 413 movies gave the same pictures, except one that shows
`System.totalMemory`.

**60 frames a second look uneven on some screens** without any pause. At 144 Hz a picture stays for 2 or 3 refreshes in
turn, at 75 Hz for 1 or 2. Flash Player is no different: on Windows its `enterFrame` comes every 16 or 17 ms whatever
the screen does, which at 144 Hz gives the same 2, 3, 2, 3, 2. Evening it out would mean a different frame rate, and
movies count frames.

## Linking the player

The link works like Apple's linker with `-ObjC`. The 66 modules with Objective-C are linked whole, and everything else
comes out of an archive when something refers to it. The root is `main`, which starts `UIApplicationMain` with AIR's
`CTApplication`. In ARM's C++ ABI constructors and destructors return `this`, so stubs written in C have to as well.

`release.sh` only lets wasm-opt pack the local variables. `-O3`, on top of what clang and lld already do, made a Sploder
game about 5% slower; merging equal functions and inlining both cost time. Without it, nested objects in a ByteArray can
also go a little deeper.

## Helper threads

`reflashed_mt.wasm` is made by `native/build/threads.sh`, with `platform/threads/helpers.c` and
`src/player/host/engine/helpers.ts` as its two sides.

AIR can split painting, filters, colour transforms, blits and YUV to RGB into bands for a `BackgroundThreadManager`. Its
threads are web workers here, running the same module on the same memory. The page's thread takes the jobs that no
worker has begun, so a worker that starts late, or never, costs nothing. Scripts, the collector, and anything that calls
the page stay on the page's thread. Locks do nothing while there is no job.

AIR's own bands don't give the same pixels as one thread. To get them the same:

- An edge's place in a row depends on all the steps since its first row. So a band first takes its edges through the
  rows above it without painting (`walk_to` in `active_edges.c`). It only steps the edges. It need not know which fills
  they show: every sub-scanline begins with none, and no two visible ones have the same `order`, by which they are
  sorted (a trap for that never went off in the corpus). This made the Dance Contest's painting a fifth faster with
  three helpers.
- The bands of a drop shadow or glow each blur a picture of their own. Our blur has bands instead (`box_blur_bands.c`).
- Some work stays in one band (`bands.c`, `threads.txt`): a filter that turns a bitmap into itself, a picture with Pixel
  Bender in it (its programs are modules that the workers don't have), and text with several glyphs in one place, where
  a quicksort decides which comes first.
- That last check needs each glyph's columns, which AIR fills in only when it first paints the glyph. Read before that,
  they are all 0, and every line of text looked like glyphs in one place: the frame was painted by one thread the first
  time (every time, for changing text), and on every frame for a field that runs off the top or bottom of the stage,
  whose outer glyphs are never painted. In Super Mario 63 that could leave three helper threads idle. `bands.c` now has
  AIR make the images of the glyphs in the rows being painted before it looks. Glyphs that really share columns and
  rows, such as the same letter on two tightly spaced lines, still keep the frame on one thread.
- A band of video could begin at an odd row and then took its colours from the wrong one. It now begins a row earlier
  (`YUVtoRGBThread` in `helpers.c`). This showed from 480 rows on, with heights like 540.
- AIR calls `SBitmapCore::Restore` for each pixel it samples from a smoothed bitmap, to unpack the pixels if they were
  dropped. Behind the bitmaps' lock that made the threads queue: in the Dance Contest with its lights, which paints a
  stage-sized bitmap every frame, sampling cost ten times what it does on one thread. The lock is now taken once for a
  bitmap and a job, and after that only when `Restore` would change something. Most of those sampled bitmaps have no
  unpacked pixels and no cache item, so a test for "pixels are there" alone missed all of them. The frame got about 10%
  shorter at 1500×945 on four cores.
- More, smaller bands than threads (to even out bands of unequal work, which they are) made the same frame 1.5 to 2
  times longer. Why was not looked into.
- Neither did cutting AIR's bands where each had taken as long at the last paint of the same picture (a patch of
  `PaintBits`, each band timing itself): the slowest band was still 1.25 times the average, against 1.3, and the frame
  took no less time. Measured on four cores that the software GPU shares.

`NumberOfCPUs` stays 1 everywhere else, because bitmap caches, video decoders and ShaderJobs behave differently with
more. `tests/movies/src/threads.as` has the cases. To compare whole movies, play them with both players and compare
every frame.

**Two bugs in AIR** came up on the way. Temporary bitmaps weren't cleared (`empty_canvas.c`), so filters, and
`copyPixels` of a bitmap onto itself, read what an earlier picture had left, with any number of threads. We clear them,
except where their size overflows: AIR makes them of 2e9 x 2e9 with hardly any memory (`as2stress/c14`). And
`drawWithQuality` with 8x8 or 16x16 samples wrote past a run's counts, because `active_edges.c` copied four.

**A third stopped the player.** A movie's stored bitmaps are unpacked for whoever paints them and dropped after the
last, counted without a lock. Bands share them, so Super Mario 63 stopped with "unreachable" within a few minutes in
about two runs of three: a band found the pixels gone and AIR's check of the pointer failed (`failHardeningChecksum`).
`SBitmapCore::LockBits`, `UnlockBits` and `Restore` now take one lock while there are jobs (`helpers.c`). There is no
test: a movie of many shapes that share stored bitmaps never made the old player fail. To check, leave the game running
on an isolated page for several minutes, several times.

## Objective-C and Apple's frameworks

AIR's iOS shell (controllers, views, text input, sound, camera) is 64 modules of Objective-C. They run as they are, on a
small runtime, with the frameworks they use written anew for the browser. That way as much of AIR as possible stays AIR.

- `ObjcLower.cpp` turns `objc_msgSend` into a lookup and an indirect call with the call site's own signature. A nil
  receiver gets a function that returns zero, one for each signature. Selectors have one address across all modules.
- `apple/objc-runtime/` has classes, categories, `+load` and `+initialize`, method caches, retain counts, properties and
  blocks. Instance variables slide if our superclass is bigger than Apple's.
- The frameworks are Foundation, CoreFoundation, UIKit, CoreGraphics, CFNetwork and NSURLSession (over fetch), audio,
  libdispatch (on the run loop), a keychain, and EAGL.
- **Variadic methods.** clang only makes a variadic call if it sees a variadic declaration, and an armv7 callee would
  look for the arguments elsewhere otherwise. ObjcLower makes calls to known variadic selectors anew, and sending an
  undeclared selector is a compile error.
- **Indirect calls.** `performSelector:`, targets and actions, timers and observers call a method with the arguments and
  result that its type encoding gives. Calling a void method as one that returns an object traps in WebAssembly.
- **NSSet only retains its members**, while a dictionary copies its keys. AIR's CTAudioSessionManager keeps objects in a
  set that can't be copied, so our NSSet's dictionary has `fwRetainKeys`.

AIR's launcher expects the app descriptor's values in Info.plist. It needs `UILaunchStoryboardName`, or the stage is
turned by 90 degrees, and a device orientation of landscape-left (3) with an interface orientation of landscape-right
(4). It may release its drawable after a frame and ask for another.

## Where iOS differs from a browser

- **The screen's framebuffer.** iOS has no framebuffer of the window system, and AIR binds 0 when it means the screen.
  `gles.ts` maps 0 to the framebuffer with EAGL's drawable.
- **Big files.** AIR reads files over 64 KB on a thread. `ir-patches.txt` sends every file down the synchronous path.
- **Stage3D.** The standard profile needs "OpenGL ES 3.0" in `GL_VERSION`. AIR also demands that the depth and stencil
  flag of `configureBackBuffer` matches the app descriptor (error 3709). Flash Player has no descriptor, so we dropped
  the rule.
- **Stage3D's direct mode.** The display list only reaches the screen through `Context3D.present`. A movie that presents
  once shows what the display list was at that time.
- **The keyboard.** AIR for iOS has no path for a hardware keyboard. `keyboard_events.py` makes `reflashed_key_event`
  out of `CTPlayer::PostKeyboardEvent`, which sends down, press and up in one.

## Memory

- **Big blocks** come from a coalescing allocator in `c-library/memory.c`.
- **Blocks of 1 MB and more** come straight from malloc and go back when freed (MMgc's `LargeAlloc`, as on Windows; see
  `mmgc_port.cpp` and `ir-patches.txt`). In the heap's own regions, a growing ByteArray left every earlier size behind,
  and small blocks at the end of a region kept it from being released.
- **SWFs over 1 MB** stay outside WebAssembly's memory (the "held" files in `platform/system/file_system.c`). Once the
  player has a movie in its own memory, the element and `host_file_read` drop theirs, and fetch it again from the
  browser's cache if the movie is restarted.
- **JIT modules** are merged in batches.

In isle.swf these brought the peak from 1467 MB to 862, of which 528 are the unpacked SWF. We checked large blocks
against Adobe's player: lengths over the limit (error #1000), growing, shrinking, zeroed memory, compress, Vectors,
`domainMemory` resized while in use, and large BitmapData. A 512 MB string or `new Vector.<Number>(0x1fffffff)` stops
both players.

**After `destroy()` nothing may point at the player**, or its whole memory stays: 72 MB per restart in a small game.
These did: an open MessagePort with a handler (the threads' `chan`), the cursor timer, a function put over `gl.getError`
(the element keeps its canvas, the canvas its context, the context our closure), `PermissionStatus.onchange`, and the
ExternalInterface callbacks, which are methods on the element. A test looks for such references with WeakRefs after a
forced collection. With a big canvas the process still grows for about a dozen restarts and then stays level (measured
over 18). Every player has been collected by then, so it is probably Chromium keeping the buffers of recent WebGL
contexts.

## Crashes and damaged files

- ActionScript 1's string comparison wrote past a buffer.
- A heap growth close to 4 GB wrapped around (`platform/system/gc_heap.c`).
- Endless recursion ends in error #1023 at the limit of the WebAssembly stack.
- **Out of memory.** AIR shuts the player down from inside itself and waits for its own thread, so the page hung. The
  movie stops now (`CorePlayer::OutOfMemoryShutdown`, `platform/system/script_timeout.c`). In Adobe's player the process
  ends.

**Damaged movies** (`npm run fuzz:files`): we made copies of 772 movies with 1 to 12 random changes each. The first 1600
or so turned up two hangs, the endless script and running out of memory, and no traps. With both fixed, 1200 more found
nothing.

**Damaged files that movies load** (`DATA=1 npm run fuzz:files`): PNG, JPEG, GIF, SWF, MP3, FLV, MP4, and plain data for
zlib, AMF, XML, JSON, CSS, regular expressions and shaders. A PNG with cut or wrong data stopped the movie.
`SObject::BuildEdges` asks the fill's bitmap whether its edges snap to pixels. If the bitmap doesn't decode, the fill
has become a plain colour by then, and the pointer was really colour bytes. The answer wasn't used, because edges don't
snap (as on Windows), so `ir-patches.txt` removes the question.
