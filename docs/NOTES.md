# Lab notebook

What was found out about AIR and Flash Player, and why things are done as they are, a section for each session of work, the latest last.
[ARCHITECTURE.md](ARCHITECTURE.md) explains the player as it is now; [HOWTO.md](HOWTO.md) has the commands.

Sessions 1 to 58, about an earlier engine, are in [history/flash-player-32.md](history/flash-player-32.md).

The code moved to its present places in Session 100. Paths in older sections were changed to the new ones where a file has
one successor; the test programs, and scripts that are gone, keep their old names (the table is in Session 100).

## Session 59: AIR 32 iOS bitcode as a second base (study only)

Question: Adobe's last AIR SDK ships its iOS runtime as static libraries with embedded LLVM
bitcode. Can that bitcode be retargeted to wasm32 and beat the x86 lift?

**SDK.** `https://airdownload.adobe.com/air/win/download/32.0/AIRSDK_Compiler.zip`, AIR SDK
32.0.0 build 116, 465,844,003 bytes,
SHA-256 `0a1fc18ea9930e0d2e5931727012f64110b5630faa5d78f8572400cef5b8d28c`. Nothing from it is
in the repo; nothing from it was run. Unpacked under `/home/user/air/` (outside the repo).

**What is in `lib/aot/lib`.**
- `libRuntimeInterpreter.arm-air.a` (212 MB) and `libRuntimeHMAOT.arm-air.a`: fat armv7 + arm64.
  1149 objects each; 1133 carry `__LLVM,__bitcode` + `__cmdline` (79 MB of bitcode per arch).
  The 16 without bitcode are hand-written ARM assembly: NEON blitters/rasterloops, dither,
  VP6 IDCT/recon/motion pieces, `tDecodeBool` (29 symbols used from them).
- `libRuntimeInterpreter.x86-simulator-air.a`: x86-64 Mach-O, also with bitcode (64-bit, not
  for wasm32, but usable for a native reference build later).
- Bitcode producer `APPLE_1_1000.11.45.5` (Xcode 10). `llvm-dis-18` reads all 1133 modules.
  Triples `armv7-apple-ios8.0.0` (908) / `thumbv7` (225); datalayout
  `e-m:o-p:32:32-f64:32:64-v64:32:64-v128:32:128-a:0:32-n32-S32`; cmdline
  `-target-abi apcs-gnu -mfloat-abi soft -Os -disable-llvm-passes` (bitcode is post-opt).
- Coverage: AVM2 (avmplus, MMgc, AbcParser, Verifier, switch Interpreter, Toplevel, all glue),
  player core (splay/splayer/sobject/sdisplay, raster, bitmap filters, edittext, morph),
  GPU renderer (opengles2*, gpu*, Context3DOpenGL/GLSL shaders), SwiftShader software Stage3D
  (Context3DSwift, QuadRasterizer, ShaderGenerator...), FTE/CTS text engine, Saffron/ADF fonts,
  codecs (Sorenson, VP6, H.264 through `HWVideoCodec` = VideoToolbox, mp3/mad, AAC, Speex,
  G.711), JPEG/PNG/GIF/JPEG-XR/ATF/ETC/PVRTC/DXT, zlib, LZMA, PCRE2, sqlite,
  RTMFP, NetStream.
- Missing: **AVM1 dispatch.** `sdoactions` keeps many AVM1 helpers (ActionGetVariable,
  ActionSetMember, ActionEnumerate, ScriptThread, ActionList) but nothing calls them; the
  opcode loop is gone. **No JIT:** NanoJIT (CodegenLIR, LIR, Assembler, NativeARM) and wordcode
  modules are empty, Halfmoon modules too except `hm-stubs` (HMAOT lib). Arbitrary SWF AS3 would
  run in the plain AVM2 switch interpreter.

**Externals (armv7 interpreter lib).** 45,881 defined, 1,021 external symbols:
CoreFoundation 160, Obj-C runtime 115 (65 Obj-C modules, 4,553 `objc_msgSend` sites, mostly
`CT*` platform layer), UIKit/Foundation/AV constants 88, OpenGL ES 104, CoreGraphics 55,
AudioToolbox 30, CoreVideo/CoreMedia 18, dispatch/pthread/mach/OSAtomic 69, SecureTransport 14,
libc/libm/posix 185, libc++ 60, misc. No CoreText. Exceptions: SjLj personality in 430 modules
(28k landingpads, all `catch (...)`), but only **one** `__cxa_throw` in the whole library, so
`lowerinvoke` is safe. `_setjmp` 500 sites (avmplus TRY). Intrinsics: 308 `llvm.arm.neon.*` in 4
modules (bmpfiltersNeon, geomNeon, mcbmpcacheNeon, raster). Inline asm: 523 sites in 30 modules,
about 15 distinct snippets (237 `ftosis` float->int, 145 `smull` fixed-point mul, `pkhbt` pixel
packs, a few multi-line NEON/ARM loops in raster/bitmap code).

**Retargeting.** Naive retarget is wrong: llc uses wasm32's datalayout (i64/f64 align 8) while
armv7 iOS aligns them to 4, so struct-typed GEPs move but already-lowered byte GEPs do not;
8-byte varargs also land on different slots. `reflashed/retarget/passes/FreezeLayout.cpp` (opt plugin) runs
before the triple change: every GEP becomes an i8 GEP with the armv7 offset, aggregate allocas
become byte arrays, aggregate globals become packed structs with armv7 offsets, and 64-bit
varargs are split into two i32. Then `lowerinvoke,simplifycfg`, strip cpu/features/ssp attrs,
set triple wasm32, `llc -mattr=+simd128,+bulk-memory -enable-emscripten-sjlj`.
Result: **1102 of 1133 modules compile** to wasm32 objects. Failures: 26 ARM inline asm, 4 NEON
intrinsics, and sqlite3_all (llc 18 crashes in `AsmPrinter::emitGlobalVariable` even without
the pass; not chased).
Shims must see the armv7 layout too: compile them as `armv7-apple-ios` bitcode and push them
through the same pass, rather than writing them for the wasm32 C ABI.

**Speed (same IR, llc for each target, node 22).**
- AIR zlib (compress2 then 10x uncompress+adler32 of 8 MB): wasm 215-228 ms, native i686
  214-247 ms. Hashes equal.
- AIR ETC1 texture decode (40x 1024x1024): wasm 227-232 ms, native x86-64 272-290 ms,
  native i686 425-432 ms. Hashes equal.
- Synthetic armv7 test (struct/varargs/blend loop): exact after freeze; wasm+simd128 94-101 ms
  vs native -msse4.2 87-107 ms.
So retargeted AIR code runs at roughly native speed, versus ~2x native for the lifted
rasterizer today.

**ActionScript AOT.** `lib/aot/bin/compile-abc{,-64}.exe` (Windows) embed a full LLVM with
Halfmoon; strings show `-triple`, `-raw.bc`/`-raw.ll`, `<abc and bitcode files>` and
`<llvm target triple>`. It looks able to dump LLVM IR for ABC, which could go through the same
retarget path offline (per SWF, on a dev machine; not at page load). It has no WebAssembly
backend. Not run (SDK binaries are not executed here).

**Assessment.**
- Viable for the engine: compile works at scale, layout issue solved, speed about native.
- Work: replace the iOS platform layer (CT*/Obj-C: write a new platform adapter in C against
  the existing PPB-style host, or a small Obj-C runtime), port ~15 asm snippets and 4 NEON
  modules to C/wasm SIMD, re-implement the 29 asm-only symbols (C fallbacks exist in the source
  tree but not here), GLES -> WebGL (gles2.js is reusable), audio, sockets/URL, fonts. Months.
- Script speed: without a JIT, AS3 runs in the switch interpreter; likely slower than today's
  NanoJIT->wasm bridge for heavy scripts. Options: offline AOT via compile-abc IR, or a new
  JIT (ABC -> wasm) on top of the interpreter.
- AVM1: absent. Options: keep the x86 lift for AVM1 SWFs, or port the FP32 AVM1 dispatch loop
  (the helpers it calls are still in the bitcode; class layouts differ from the PPAPI build).

## Session 60: merging AIR's bitcode engine with a JIT (study)

Question from the user: get both a JIT for ActionScript and AIR's LLVM-built code; then, more specifically,
"keep the ActionScript runner on Flash and the actual runtime on AIR". Nothing was built; this is the
evidence for picking a design. SDK as in Session 59 (re-downloaded, same SHA-256). archive.org is blocked
in this container, so the Flash 32 PPAPI binary was not available for direct comparison.

**New material in the SDK.**
- `runtimes/air/android/device/x86/Runtime.apk` -> `lib/x86/libCore.so`: AIR 32.0.0.116 for Android x86,
  ELF i386 (same ABI as the Pepper plugin), 25.6 MB, **58,751 exported dynamic symbols with C++ names**, and
  the JIT compiled in: 670 `nanojit::` + 128 `avmplus::CodegenLIR` functions, OSR, IMT dispatch,
  `BaseExecMgr::verifyJit/setJit/jitInvokerNow`, 40 exported `ci_*` CallInfos.
- `lib/aot/lib/air-fields.arm-air.txt`: sizes of 1,141 structs and offsets of the fields AOT code uses,
  for the HMAOT (Halfmoon AOT) iOS library.
- The two iOS libraries differ in layout: Interpreter lib `VTable::methods` at 32 (no IMT), HMAOT lib
  at 64 (ImtHolder + one pointer); Android x86 at 0x3c (7 IMT slots). Three VTable layouts in one release.

**Boundary if Flash keeps the VM and AIR supplies the rest** (`tools/air/boundary.py`, AIR armv7
interpreter bitcode, static counts). Modules: 95 VM core (avmplus core + MMgc), 188 glue (AS3 player
classes, `PlayerAvmCore` native tables), 850 player runtime.
- Calls glue -> VM 27,019 sites (393 functions); runtime -> VM 10,351 (249); runtime -> glue 1,416;
  glue -> runtime 5,481 (1,395 functions); VM -> glue/runtime 544.
- Inlined VM layout use outside the VM (struct GEPs on VM classes, i.e. field reads/writes compiled
  into the caller): glue 48,274 in 180 modules (AvmCore 9.7k, VTable 7.2k, PoolObject 7.1k, MethodInfo
  6.8k, Traits 4.6k, MethodFrame 4.5k, MethodEnv 2.3k, GC 1.1k); runtime 4,785 in 142 modules (GC 1.4k,
  FixedMalloc 0.8k, VTable 0.5k).
- Plus C++ inheritance across the cut: every glue class derives from ScriptObject/ClassClosure,
  `PlayerAvmCore` from AvmCore; one MMgc heap must own all objects; vtables would mix x86 addresses
  (lifted) and wasm table indices.
- So the cut is not thin: it needs identical object and GC layouts on both sides and a unified
  function-pointer space. Flash 32.0.0.403 and AIR 32.0.0.116 are different products (playerglobal vs
  airglobal native tables) and versions, and the next check shows layouts differ even inside one AIR release.

**Layout check, AIR Android x86 (JIT) vs AIR iOS HMAOT (no JIT), same release** (`tools/air/layoutcmp.py`:
per function, field offsets used in llc's ARM output vs the x86 disassembly, 1,722 VM functions with the
same mangled name). Control: 81 C library functions (libjpeg, LZMA, PNG, PCRE; same layout by construction)
mean Jaccard 0.80; VM functions 0.79, so most fields agree, but with consistent shifts:
AvmCore +12 from about offset 248 (arm 248/488/588/596/612 = x86 260/500/600/608/624), Traits and
PoolObject +4 (116/120, 176/180, 196/200), VTable +4 (methods 64 vs 60), MMgc::GC largely different
(arm 852 vs x86 1956 etc.). Conclusion: two builds can't share objects without per-field fixes, even
with the same version.

**Size of the JIT in the Android build** (`tools/air/jitset.py`): functions absent from HMAOT and named
nanojit/CodegenLIR/OSR/Invoker/CodeMgr/ci_: 851 functions, 253 KB of x86; other avmplus functions absent
from HMAOT 1,429 (195 KB, mostly Android natives and templates). Called from outside the JIT core by 19
entry points (verifyJit, setupJit, shouldJitFirst, OSR::execute, ...); the core calls 74 outside functions
directly (344 sites) plus helpers through CallInfo tables.

**Options weighed.**
1. Flash VM + JIT (lifted) with AIR runtime (user's split): not workable as a cut (above). Effort would be
   rewriting the glue layer against Flash's VM, i.e. most of the 188 glue modules.
2. AIR bitcode engine + AIR Android's own JIT lifted from libCore.so (same release, names available):
   the closest match found, but the JIT hardcodes field offsets of AvmCore, VTable, Traits, PoolObject,
   GC that differ from the iOS build; every `offsetof` in CodegenLIR/nanojit's emitted code would need
   finding and patching, and the JIT's own code would still run at lifted speed. High risk.
3. AIR bitcode engine + a new ActionScript JIT that emits wasm directly, written against that build's own
   layouts (known exactly from the bitcode types and air-fields). Plugs in through
   `MethodEnv/MethodInfo` impl pointer (+4, `MethodEnvProcHolder`) via `BaseExecMgr::setNative`-style
   install of a wasm table index; helpers are the engine's own functions (no marshalling); V8 optimises
   the result. Cleanest; largest new code (a verifier-driven baseline compiler for ~170 ABC opcodes).
4. compile-abc AOT: per SWF offline only; not for arbitrary SWFs at load time.
- AVM1 has no dispatch loop in AIR in any option, so AVM1 SWFs stay on the current lifted Flash 32 player
  (choose the binary by the SWF's ActionScript3 FileAttributes flag).

**Follow-up: does the open-source avmplus repository help?** (github.com/adobe/avmplus, cloned read-only
to /home/claude/adobe/avmplus, last commit 2016-03-23 "Update for Flash Player Rankin+1a", MPL 2.0.)
- Contents that matter: `core/CodegenLIR.cpp` (9.2k lines, ABC -> LIR JIT front end), `core/jit-calls.h`,
  `exec-jit.cpp`, `nanojit/` (LIR, CSE, Nativei386 4.1k lines, NativeARM 3.5k, X64...), `halfmoon/`,
  `aot/` and `aot-compiler/` (the compile-abc source: `llvm-emitter.cpp`, and `generate-offset-data.py`,
  the script that wrote the SDK's air-fields file), `shell/` (avmshell), `eval/` (built-in AS3/ES
  compiler, so test scripts run from source without Adobe's asc), `generated/builtin.abc`.
- Layout check (`tools/air/fieldsdump.py` + `tools/air/avmplus_cc.sh`: i386 clang syntax-only compile of
  `avmplus.h`, `-fdump-record-layouts`, compared with air-fields; i386 and armv7 apcs-gnu align alike):
  default shell config (JIT on) already reproduces the Android x86 VTable exactly (7 IMT slots, methods at
  60). With `-DAVMFEATURE_JIT=0 -DAVMFEATURE_AOT=1 -DAVMFEATURE_HALFMOON_AOT_RUNTIME=1`, **95 of 108 VM
  structs listed in air-fields have the same size as AIR 32's HMAOT build** (VTable 68, MethodInfo 60,
  Traits 140, PoolObject 276, ScriptObject 16, MethodEnv 20 all equal). The 13 that differ are fields
  added after 2016: ArrayObject +2 flag bytes before m_denseArray, Exception +1 GC member, MethodClosure +2
  GC members, AbcEnv +1 member, ByteArrayObject/XMLListObject +4, AvmCore 1380 vs 1424 (currentMethodFrame
  48 vs 52, gc 100 vs 116, exceptionAddr 1356 vs 1396), MMgc::GC 2124 vs 2052, ExceptionFrame (jmp_buf
  size is per platform). Every AIR struct type is in the bitcode, so these can be patched field by field.
- So avmplus gives us the real JIT front end and a version of the VM within a few fields of AIR 32. What
  is missing is a backend for WebAssembly: nanojit emits machine code; a LIR -> wasm translator (LIR is
  SSA with labels; CallInfo carries each helper's exact signature, so calls become `call_indirect` with no
  marshalling) replaces the Assembler. avmshell gives a small host to develop and measure it on before the
  AIR engine runs.
- Revised plan: (1) avmshell to wasm (interpreter), run asmicro/jsbench through eval, measure against a
  native avmshell with its JIT, ~1 week; (2) LIR -> wasm backend under unchanged CodegenLIR, measure,
  ~3-4 weeks; (3) reconcile the 13 structs with AIR's bitcode types and link CodegenLIR + backend into
  the AIR engine build, ~1-2 weeks once that engine runs; AIR platform layer still months; AVM1 stays on
  the lifted Flash 32 player. JIT estimate drops from 6-10 to about 4-6 weeks, and becomes measurable
  early. License: MPL 2.0 is file-level; keep its headers and publish changes to its files.

## Session 61: AIR 32's AVM2 running on wasm from its own bitcode (step 1)

Goal (user, after Session 60): an AIR-powered player at the level of the Flash 32 recomp, using AIR's
bitcode wherever it exists and avmplus only where AIR lacks something (JIT front end, small host).

**Which AIR library.** The HMAOT library (`libRuntimeHMAOT`, with IMT and AOT-compiled builtins,
`builtin_abc.arm-air.o` = 22 MB of bitcode, 1105 methods) refuses ABC loaded at run time:
`AbcParser::decodeAbc` only accepts 24-byte SHA-1 references to AOT blocks and throws VerifyError 1107
otherwise. So the base is `libRuntimeInterpreter.arm-air.a` (generic `AbcParser::parse`, switch
interpreter, builtins interpreted). VM closure: 151 modules (avmplus core, MMgc, glue it needs: ByteArray,
ObjectIO, Dictionary, Proxy, Concurrency, pcre2, zlib, LZMA), externals: libc/Darwin/pthread/C++ ABI.

**avmplus headers at AIR's layout** (`airwasm/avmplus-air32.patch` on avmplus 858d034; `airwasm/avmcfg`,
`airwasm/dsys` minimal Darwin armv7 headers; `airwasm/hcc.sh` compiles host C++ as armv7-apple-ios bitcode).
Feature set found by sweeping flags against AIR's IR (`reflashed/analysis/force_layout.py`, `layoutcheck.py`,
`vtcheck.py`, `irlayout.py`, `irshow.py`): DEBUGGER=1, TELEMETRY=1, MEMORY_PROFILER=0, JIT/AOT=0,
non-shell heap partitions (one partition each, from the GC IR). Patches for fields added after 2016:
Config +2 i32, Toplevel +1 member, DomainEnv +1 i32, MethodClosure owns the two weak refs
(WeakMethodClosure adds none), ByteArray::Buffer +spin lock, AbortUnwindObject +ptr, GCHeap::HeapBlock +ptr,
GCHeapConfig without `secret`, GCHeap +1 thread-local, AvmCore +{i32, i8, telemetry::ISampler*} before
livePools (field types read with LLVM 14, which keeps typed pointers), NativeMethodInfo keeps
samplerThunker, AvmCore vtable +disableShareableByteArray. Result: 339 IR structs equal in size and scalar
offsets (the rest of the 21 "different" are bitfield/union artefacts of the checker), vtables of AvmCore,
ScriptObject, ClassClosure, Toplevel, BaseExecMgr, MethodEnv, Traits equal.

**Build** (`airwasm/build.sh`, `reflashed/retarget/retarget.sh`): FreezeLayout, lowerinvoke, Darwin `_setjmp`/`_longjmp`
renamed so LLVM's wasm SjLj lowering (wasm exception handling) handles avmplus TRY/CATCH, personality
stripped, `reflashed/retarget/weak-symbols.txt` for the one doubly defined class (FixedHeapRCObject in Isolate.o).
Replaced from AIR: MMgcPortMac + MacPortUtils (Mach VM) by `airwasm/rt/port.cpp` (no virtual memory,
aligned blocks). `airwasm/rt/rt.c`: allocator, string/stdio/time/ctype (`_DefaultRuneLocale` at AIR's
offsets), single-thread pthreads, OSAtomic, C++ ABI, saveSetjmp/testSetjmp/__wasm_longjmp, math via JS
imports; `_initialize` makes the module a reactor (otherwise wasm-ld wraps every export with constructor
calls). Host `airwasm/host/host.cpp`: AvmCore/Toplevel/CodeContext subclasses, MMGC_ENTER, builtins,
user domain, `reflashed_run(abc)`. Output 2.9 MB wasm; init 20-35 ms in node.

**Native reference** (`airwasm/build_native.sh`, `tools/air/retarget_native.sh`, `airwasm/rt/rt_native.c`):
the same frozen IR compiled for i386 Linux, static, no libc (raw syscalls, x87 maths, own setjmp). Found a
missing MMGC_ENTER that wasm hid (null+0x78 reads are legal in wasm). Known issue: a thrown AS3 error
crashes the native build (longjmp path), not the wasm one.

**Tests** (`tools/air/abcasm.py`, a small ABC assembler; `tools/air/abc_tests.py`; `airwasm/run.mjs`):
1+2, int loop, Number loop, Array.push, try/catch inside a method, uncaught throw: all correct.

**Speed and the fix.** First wasm runs were 5-8x slower than native. Cause: `interpBoxed` contains a
setjmp (TRY, only taken for methods with exception handlers), so LLVM's wasm SjLj lowering wraps the whole
dispatch loop; it also bloated the module by 0.7 MB. `reflashed/retarget/split_interpreter.py` (run by retarget.sh for
Interpreter) makes `interpBoxed` a wrapper: MethodInfo+40 (abc exceptions) null -> `_fast` clone with the
TRY branch removed (simplifycfg deletes the setjmp block), else the original `_eh`. Now (node 22, 3 runs;
native i386 from the same IR):

| benchmark | wasm ms | native ms |
|---|---|---|
| int loop, 30M iterations | 2720-3490 | 1865-1990 |
| Number loop, 10M | 1040-1680 | 950-970 |
| Array.push, 2M | 215-340 | 181-186 |

So AIR's interpreter runs at 1.1-1.8x native in wasm (wide spread from V8 tiering of the 375k-line
function). It is a plain switch interpreter (~60 ns per loop iteration natively), so a JIT is the next step.
The Flash 32 recomp could not be timed on these ABC files: its gendir is gone with the container and
rebuilding it is a full lift (needs approval); comparison will be on SWFs once the AIR player runs them.

**LLVM 14** (user tip): reads all 1133 modules, keeps typed pointers (useful to name AIR-only fields),
crashes on sqlite3_all like 18, and cannot read the LLVM 18 frozen IR; the build stays on LLVM 18.

## Session 62: JIT for AIR's engine (avmplus CodegenLIR + new LIR->wasm back end), GC safety

**JIT front end against AIR's layouts.** CodegenLIR, its Verifier/FrameState/Coder, LirHelper and nanojit's
LIR library compile with `airwasm/avmcfg/air-features-jit.h` (JIT on, OSR/IMT/Halfmoon off). Fields a JIT build
adds are gated by `AIRWASM_JIT` in the avmplus patch so every class keeps AIR's layout
(`reflashed/analysis/diff_jit_layouts.py` on clang record dumps: only FrameValue and Verifier differ): Config's
njconfig/jitconfig, AvmCore's flush flag, BaseExecMgr's OSR/observer/noise and PoolObject::codeMgr became
statics; VTable's IMT is gone. `reflashed/retarget/prepare_jit.py` renames the JIT's own Verifier/FrameState/FrameValue/
CodeWriter/NullWriter/CodegenDriver/RestArgAnalyzer to same-length names (AIR's stay untouched), drops every
definition AIR already has and internalizes inline copies. AIR secrets: AIR keys list cookies with
`Secrets::avmSecrets.values[301]` and ByteArray buffers with `Secrets::byteArrayBufferKey` (not GCHeap::secret);
headers patched (`AVM_LIST_SECRET`), and CodegenLIR's inline Vector cookie check uses it too.

**Hooking in** (`airwasm/jit/jit.cpp`): BaseExecMgr::verifyMethod is virtual (last primary vtable slot); the
vtable is copied with our verifyMethod after initBuiltinPool. Ours: JIT unless native/static init/failed
before, else AIR's verifyMethod plus a JIT->interpreter entry in `_implGPR` (AIR leaves it NULL). Interface
calls (no IMT in AIR's interpreter library): `reflashed_jit_iface` finds the concrete MethodEnv through the receiver's
traits bindings, cached per call site; caches and binding caches are flushed at every GC presweep. setjmp:
CodegenLIR's call to `reflashed_jit_setjmp_marker` becomes the back end's own wasm try/catch.

**Back end** (`airwasm/jit/wasmback.cpp`, ~500 lines): LIR in program order -> one wasm module per method
(imports memory, table, `__stack_pointer`, the `__c_longjmp` tag), instantiated by `host_jit_compile` and put in
the table. Blocks at labels; forward jumps are br/br_if out of nested blocks, backward jumps go through a
br_table dispatcher in a loop; the setjmp catch resumes the block after the setjmp with the longjmp value.
Every value is a wasm local, immediates are folded, unused pure values dropped. All 411 builtin AS3 methods
that can be reached compile and validate (`AIRJIT_ALL=1`, 0.6 ms per method); results unchanged.

**GC safety** (found with `AIR_GC_MODE=2`, a collection at every allocation: AvmCore's constructor crashed, and
a 3M-array chain returned NaN in the interpreter). Values wasm code keeps in locals are invisible to MMgc's
conservative stack scan. `reflashed/retarget/passes/GcSpill.cpp` (LLVM pass, run by retarget.sh before llc): every 32-bit value
live across a call that may collect (`reflashed/retarget/gc_graph.py`: whole-program, MMgc allocator/collector/ZCT roots,
indirect calls) is stored once at its definition into a frame slot it owns (slots shared by non-interfering
values; area zeroed on entry). Per-call spilling cost 3-4x in the interpreter; store-at-definition costs ~10-20%.
JIT side: values used in another block or after a non-pure call get a frame slot written at definition.
All smoke tests pass with greedy GC in both modes; native i386 build (no spills needed) agrees.

Timings (node 22, ms, 3 runs; functions are JIT-compiled, script bodies stay in the interpreter):

| test | interpreter | JIT |
|---|---|---|
| int loop in a function, 30M | 2860-3640 | 69-83 |
| Number loop in a function, 10M | 1370-2230 | 31-32 |
| recursive fib(27), late-bound calls | 154-157 | 50-75 |
| 3M-array chain (GC) | 2240-2450 | 1660-1880 |

Next: JIT fast paths for late-bound calls (fib), then the browser host (step 3).

## Session 63: whole AIR runtime retargeted; arm64 grafts; Objective-C on wasm (step 3, in progress)

**Full retarget.** All 1133 interpreter-library modules go through `reflashed/retarget/retarget.sh`; 1132 build (only
`sqlite3_all` crashes llc, not needed yet). ARM inline asm is handled by `reflashed/retarget/passes/AsmFix.cpp` (pass
`arm-asm-fix`): common snippets (ftosis, 16.16 smull, pkhbt pixel expand, vmov nops, int-length sqrt) become IR.

**arm64 slice instead of porting asm.** `libRuntimeInterpreter.arm-air.a` is fat: armv7 + arm64. The arm64
bitcode has inline asm in one place only (`CTPlayer::ComputeStackBase`, a `mov sp` read); armv7 has it in 30
modules / 523 sites. Extracted to `$W/a64/bc` with `tools/air/extract.sh` (16 modules have no bitcode in either
slice: hand-written asm). `reflashed/retarget/passes/A64Graft.h` (inside AsmFix.so, used when `$W/a64/bc` exists):
- a function whose asm AsmFix can't port, or that calls/stores an asm-only routine (`reflashed/retarget/assembly-only.txt`),
  gets its arm64 body. Named structs map by name (numbered template / anon names by position inside their
  parent); clang's explicit LP64 padding fields (i8 / [N x i8] in packed structs) are lined up and GEP field
  indices renumbered; i64 loads/stores of 32-bit (long/size_t) fields narrowed; calls cast to the armv7
  callee's signature; libc functions only the arm64 code declares get 32-bit long/size_t; any GEP still on an
  unmatched arm64 struct rejects the graft (stays a trap).
- `gUseNEON` (raster.cpp's runtime switch) is pinned to 0 and the branches folded, so NEON-only asm is dead.
- Result: 0 reachable traps. Grafted: 17 rasterizer functions (Blt*, DrawRGBSlab*, gradients, CompositeSlab,
  color map...), MatrixTransformPoint, the VP6/Spark codec dispatch (UtilMachineSpecificConfig, AddIn8x8RefBlock,
  InvDctFixedPointIntra, VP6_ReadTokensPredictA_MB), InitializeBlitLUT. `ClipPackedShorts` is asm in both
  slices: C version in `airwasm/plat/codec.c`. Byte-offset GEPs flagged "review" were all pixel-pointer steps.

**Linking the player.** Like Apple's linker with `-ObjC`: the 66 modules with Objective-C are linked whole,
everything else comes from an archive (`llvm-ar` of `wa/*.o`, minus MMgcPortMac/MacPortUtils, which port.cpp
replaces) only when referenced; root is `main` (main.m: `UIApplicationMain(..., @"CTApplication")`). That pulls a
consistent subset with no duplicates (rt.c's VM-build stand-ins are now weak). Undefined: 532 functions, 234 data
symbols: Objective-C classes 89 + metaclasses 12, CF 150, GL ES 104, CoreGraphics 55, AV/Audio 48, sqlite 32,
Security 28, libc/POSIX ~120, C++ library ~26.

**Objective-C on wasm (decision).** AIR's iOS shell (app controller, stage view, window, text input, audio,
camera...) is 64 Objective-C modules. Instead of rewriting them, they run as they are on a small runtime, and
Apple's frameworks are re-implemented for the browser (Foundation/UIKit/CF subset), so the most AIR code stays.
- `reflashed/retarget/passes/ObjcLower.cpp` (pass `objc-lower`, in retarget.sh): `objc_msgSend[Super2][_stret]` ->
  `objc_msg_lookup[_super2](recv, sel)` + indirect call with the call site's own signature (nil receiver selects
  a per-signature zero-returning function); selector strings become `linkonce_odr "objc.sel.<name>"` so a
  selector has one address across modules; class/category lists go to `objc_register_module` from a ctor.
- `airwasm/objc/objc.c`: class realization (non-fragile ivar slide when our superclass is bigger than Apple's),
  categories (pending until the class is realized), +initialize/+load, per-class method cache, selector
  registry (string fallback for run-time selectors), retain counts in a side table, property accessors, blocks.
- Framework classes will be Objective-C compiled with clang for armv7-apple-ios (same ABI as AIR's) and sent
  through retarget.sh. 597 selectors are sent by AIR code and implemented by no AIR class: that is the framework
  surface.

**AVM1.** AIR keeps AVM1's object model (ScriptAtom, ScriptObject 109 methods), ActionContext and many opcode
helpers (ActionGetUrl, ActionSetMember, ActionEnumerate...), but `CorePlayer::HandleDoActions` only clears the
queue (dispatch loop removed) and no AS2 built-in library was found. Plan stays: AVM1 content on the Flash 32
build; an AVM1 port into AIR is a later, separate piece.

## Session 64: the AIR player runs SWFs in Chromium

Picked up from Session 63 (framework Objective-C started). Goal: AIR's own iOS player (all of libRuntimeInterpreter) booting and drawing in a browser.

**Framework layer (airwasm/objc/fw, Objective-C built for armv7-apple-ios and retargeted):** Foundation (strings, collections, values, plists, notifications, bundle, defaults, timers, threads as one, locks, locale, URLs, file manager over the VFS, NSFileHandle, KVC by method type encodings), CoreFoundation over the same classes, UIKit (app, windows, views, controllers, screen and device, pasteboard, fonts, images, alerts, touches, gestures, animations applied at once), CoreGraphics (affine transforms, CGImage, a software CGBitmapContext, CGFont tables from the host), CFNetwork + NSURLSession/NSURLConnection over fetch (polled each tick), SCNetworkReachability, libdispatch (queues and timer sources on the run loop), a keychain plist, SecRandomCopyBytes, EAGL contexts (ES2/ES3).
- Clang emits a variadic message send only when it sees a variadic declaration; otherwise armv7 passes the extra args as plain ones. ObjcLower now re-makes calls to known variadic selectors with the variadic type, and occ.sh makes undeclared sends an error (-Werror=objc-method-access): an implicit `id (id, SEL, ...)` send is a wasm signature trap.
- performSelector:, target/action, timers and notification observers go through fw_perform, which calls the IMP with the argument count and return type of its type encoding (a void method called as returning id traps on wasm).
- plat/: vfs.c (in-memory FS for the bundle and home, POSIX fds, stdio, /dev/random), libc.c (string, strtod via the host, rand, float math, uname/sysctlbyname/getrusage, Mach ports, semaphores, C++ throw stubs), rtmfputil.cpp, codec.c; gl.c is generated (reflashed/build/gl_entry_points.py) from src/gl/gles2_sigs.json + plat/gl_extra.json: each entry point packs its args like PPB_OpenGLES2 and calls host_gl.
- ARM C++ ABI: constructors/destructors return this; stubs written in C must too (wasm-ld signature-mismatch warnings flag it).
- rt.c's weak Isolate/Sample stand-ins (engine-only harness) shadowed AIR's real definitions in the archive; built out of the player with -DAIR_PLAYER.
- AsmFix: `mov $0, sp` (CTPlayer::ComputeStackBase) -> llvm.stacksave.

**Host (airwasm/web):** airhost.js (env imports shared by node and browser: HTTP over fetch, images via a JS inflate/PNG codec, clipboard, fonts, time zone, random), gles.js (ES3/Apple entry points over gles2.js; ES2 client-side vertex/index arrays copied to scratch buffers at draw time, element buffers shadowed for the max index; the EAGL drawable is an RGBA8 renderbuffer blitted to the canvas at presentRenderbuffer:, and a nil drawable leaves the canvas alone), air.html/air.js, airtest.js (headless Chromium, PX sample), player/run.mjs (node, mock WebGL2).

**Launch details learned:** AIR's iOS launcher (CTAppDescriptor) reads the app descriptor from Info.plist (CTInitialWindowContent etc.) with defaults "/<app>.swf"; the launch orientation is stored only when UILaunchStoryboardName is set (iOS >= 8), else it is 0 and CTViewRotationContext rotates the stage 90 degrees. UIDevice landscape-left (3) pairs with interface landscape-right (4). After each present AIR may release the drawable (renderbufferStorage:fromDrawable:nil) and reallocate it.

**Results (headless Chromium, SwiftShader):** st3dtri60.swf: AGAL triangle drawn and presented every frame, 232 frames in 4.1 s (vsync-bound), centre pixel (64,65,127) = the interpolated colour expected (docs/air-st3dtri60.png). st3d.swf shows the red rectangle (204,34,34): in AIR's direct mode the display list reaches the screen only through Context3D.present, and st3d presents once, in the handler that clears the rectangle, so the composite still has it. (FP32's browser compositor redraws every frame, so it shows green.) st3d is therefore not a gate for the AIR build as written.

**Debugging aids:** TraceFn pass (AIR_TRACE regex -> reflashed_trace at function entry), objc_trace (1: first send per pair, 2: every send), objc_debug_last after a trap, fw_vfs_trace.

**Open:** AIR's SQLite module still crashes llc (one function group; the per-function bisect didn't reproduce it alone). Threads (one TSafeThread: the script-timeout watchdog) refused. Sockets/SSL, audio, input events, device fonts in the browser, JPEG for UIImage. Corpus and measurements next.

## Session 65: AIR player plays real games (sm64, rainbow); JIT, audio, keyboard

Two user SWFs (kept under /home/user/work/swf_user, not committed): `sm64.swf` (FlasCC port, 7 MB, Stage3D
"standard") and `rainbow.swf` (AS3 display list, 1080x1080 @ 24 fps). Measured with `airwasm/web/airfps.js`
(presents per 5 s window, headless Chromium + SwiftShader, 4 cores):

| SWF | FPS (target) | notes |
|---|---|---|
| rainbow | 18-20 (24) | software rasterizer + upload of a 1024x768 frame each frame |
| sm64 title / file select / in game | 28-30 (30) | Enter twice, 20 s apart: in game at 41 s |
| corpus | 31/37 AS3 pass (was 0/37 at the start of the session) | 4 AS2 need AVM1 |

Fixes, in the order they came up:
- **NEON routines** reached through dispatch tables (CRaster's GeneralBltProcs/DrawRGBSlabProcs/
  GetBackgroundProcs, fixedMatrixTransformPoint; jpeg idct/ycc; PixelBlit32*): listed in
  `reflashed/retarget/assembly-only.txt`; AsmFix now also counts routines *defined* in the module, so their users (the
  table init etc.) take the arm64 body, which stores the C versions.
- **Screen framebuffer**: iOS has no window-system framebuffer, and AIR's resolve/blit passes bind 0 for "the
  screen" (OpenGLFBO::ResolveTarget, OpenGLES2DisplayContext's blit). gles maps BindFramebuffer(0) to the
  framebuffer holding EAGL's drawable. This was the cause of every corpus HANG (nothing but Stage3D reached
  the canvas).
- **Big files**: CocoaURLStreamProvider reads files over 64 KB on a TSafeThread; `reflashed/retarget/ir-patches.txt`
  (new: per-module sed on the IR after opt, applied by retarget.sh) sends every file down the synchronous path.
- **Audio** (`objc/fw/Audio.m`): Audio Session C API, AVAudioSession, Audio Queue output. fw_audio_poll (from
  fw_tick) hands enqueued buffers to the host while it holds < 0.2 s and returns them through the callback;
  host plays them with AudioBufferSourceNodes back to back (wall clock stands in without a running context).
- **JIT in the player**: build.sh links `<workdir>/wj` (NOJIT=1 leaves it out); PlayerAvmCore's
  initBuiltinPool call goes to `reflashed_jit_initBuiltinPool` (irpatch), which installs the JIT; host_jit_compile in
  airhost.js. sm64: 1 fps -> 30 fps (8.8k methods compiled at startup, ~10k in game).
- **Errors made visible**: `?jittrace=4` prints every error the engine throws (`[as3] throw <id> <args>`,
  AvmCore::throwErrorV wrapped via irpatch + jitprep KEEP); uncaught errors always print (`[as3] uncaught`).
- **Stage3D standard profile**: AIR reads the GL major version from GL_VERSION; gles reports
  "OpenGL ES 3.0 (WebGL 2.0)" (gles2.js says ES 2.0 for the FP32 build). And AIR's rule that
  configureBackBuffer's depth/stencil flag must match the descriptor (error 3709) is dropped:
  CorePlayer::IsValidDepthStencil is libc.c's (always true), and the descriptor asks for depth/stencil.
- **Keyboard**: AIR iOS has no hardware-keyboard path. `reflashed/retarget/keyboard_events.py` copies CTPlayer::PostKeyboardEvent
  (down+press+up in one) into `reflashed_key_event(player, key, mode)` with the View calls gated by mode, plus
  `reflashed_key(code, special, mode)`; air.js sends DOM keydown/keyup (no auto-repeat) through host.key.

Next: rainbow's software path (profile), touch/mouse input, AVCaptureDevice stubs, blend_modes' NEON,
txt_html crash, sockets; stage scaling (both games draw at the top left, unscaled).

## Session 66: AIR ExternalInterface, LocalConnection, FlashVars; AVM1 transplant groundwork

**ExternalInterface** (`airwasm/plat/extif.c`, irpatch renames): AIR iOS compiles the platform side out
(`available()` false, CTPlayer::CallOut/EvalJS/AddCallback empty). Ours: CallOut/EvalJS go to the page
(airhost.js: dotted name or expression, Flash's XML invoke format), AddCallback defines `player.name(...)`, which
calls `reflashed_ei_callin(xml)` -> ExternalInterfaceGlobalData::CallIn inside the player (reflashed_key_event mode 4 enters
the player). objectID from the canvas id / `objectId` option. eitest 14/14.

**LocalConnection.** AIR iOS ships flash.net.LocalConnection as an AS3 stub (empty methods, isSupported false) but
links the C++ LocalConnectionObject. `reflashed/abc/patch_avmglue.py` (build.sh, from bc7/PlayerAvmCore) writes a copy of
avmglue's ABC with LC's 10 methods native (bodies removed; the parser rejects native methods with bodies;
same size, zero padded) and isSupported's pushfalse -> pushtrue; irpatch points avmglue_abc_data at the copy and
sends the one fillInMethods call to `reflashed_fillInMethods` (`airwasm/plat/lconn.c`), which adds thunks
(GprMethodProc: argv[0] this, typed args unboxed, rest args as (argv+n, argc-n), void -> undefinedAtom 4).
The manager in use is OsXLocalConnectionManager (OSXLocalConnection, linked whole for its Obj-C): in-process
"shared memory", 64528-byte block at manager+36, lock time at +40, LcdLock/LcdUnlock return the depth.
Between players: lconn.c wraps LcdLock/LcdUnlock (irpatch renames): outermost lock pulls the page's master
copy into the block, last unlock pushes the bytes that changed (diff against what was pulled). Master is per
page (globalThis.__airLC); tabs exchange diffs over BroadcastChannel `airwasm-localconnection`, a new tab asks
for the block (`hello`) and a tab that creates one announces it (`full`); a block arriving late is merged (the
receiving tab's own changes since its first block stay). Lock time comes from the wall clock
(host_lc_ticks, 1/60 s) so tabs agree on message age. Results: one player both roles got=1 status=status;
recv tab + send tab got=1 (green), sender status; sender alone status=error (as native).
**FlashVars**: CTStageView sets "" ; CTPlayer::GetFlashVarsString (what ScriptPlayer::PushDataBuf asks for the
root movie) is renamed and `airwasm/plat/flashvars.c` returns the page's (`?flashvars=` in air.html,
`flashVars` option, string or object).
airtest.js: PAGE2=<swf>&<query> opens a second player in another tab. Build: LINKMAP=1 writes reflashed.map.
Gates: st3dtri60 [64,65,127,255], eitest 14/14, corpus 31/37 AS3 (unchanged).

**AVM1 groundwork (user decision: keep the 32-bit build; lift Flash Player 35's arm64 AVM1 code and rewrite its
64-bit field offsets to AIR's 32-bit layouts).** Inputs: FP 35.0.0.60 universal, Debugger build has symbols
(84,266 functions) and is **unoptimized** (-O0: arguments spilled to stack slots, getters are real calls).
- What AIR lacks: CorePlayer::HandleDoActions (FP35 46 KB, AIR only clears the queue) and 131 of 231 AS2
  `DispatchProc(NativeInfo*)` natives (BitmapData, Sound, MovieClip, Drawing, filters, MovieClipLoader...).
  Closure of those plus FP35 callees AIR lacks: 1,707 functions, ~236k instructions (some printing, settings,
  certificate code can be cut). AIR keeps the rest of AVM1 (ScriptObject/ScriptThread/ActionContext, many
  Action* helpers, 100 natives).
- Layouts: AIR's arm64 and armv7 slices are not the same build config (CorePlayer 423 vs 365 fields), and FP35's
  CorePlayer differs from AIR's arm64 (action stack 0x570 vs 0x528). So no fixed 64->32 table: fields are
  matched one by one. Tools: `LayoutDump.so` (struct layouts under a module's datalayout), `layoutmap.py`
  (AIR a64 -> v7 leaf map), `FieldUse.so` (per function, struct field offsets addressed, armv7),
  `fp35fields.py` (types registers/slots of the -O0 code from demangled params, GCRef conversions, AIR's
  typed-pointer return types and field types; records offsets per class), `fieldmatch.py` (per shared
  function and class, sorted offsets pair up when counts match; votes; heaviest monotone chain per class).
  `a64cmp.py` compares per-function offset sets (not useful against -O0 code, where offsets are `add` immediates).
  Result (2 rounds): 26,208 shared functions, 2,141 classes, 9,686 fields mapped; of the transplant set's
  typed (class, offset) uses 848/1091 map (CorePlayer 0x570->768, 0x340->428 checked by hand). 22,442 non-stack
  memory accesses in the transplant set; the rest are on untyped bases (results of FP35-only functions, addresses
  of stack objects), which the lifter's own typing has to cover.
Next: arm64 lifter for the -O0 code (stack slots -> allocas, O2 afterwards), typed so every field access and
every stack object gets AIR's 32-bit layout; HandleDoActions first, then the natives, then the 4 AS2 corpus SWFs.

## Session 67: AVM1 runs in the AIR player (HandleDoActions lifted from FP35 with fp35lift)

**Lifter.** The user supplied `fp35lift.cpp` (an arm64 -> armv7-form LLVM lifter for FP35's -O0 Debugger code,
driven by a table of rows: lift, call, result, data, field, sizeof, vtable; every field and sizeof row is witnessed
by an FP35 function and an AIR function). Built locally (`clang++ -O1 -std=c++17 $(llvm-config-18 ...)`); neither
it nor its tables or output are committed. `reflashed/fp35/lift_tables.py` writes the table: it runs fp35lift, reads its
problem list, adds rows, and repeats until the lift is clean. Rules it learned, in order of how many problems
each removed:
- **Function types** from the demangled name and the -O0 prologue (spilled argument count tells a method from a
  static); results from what reaches `ret` (a callee's result returned as is is resolved through the callee,
  AIR's declarations give AIR functions' types; a path that sets nothing makes it void; a bool or byte result is
  returned as i32, since a name cannot say how it extends); x8 spilled in the prologue = a class returned by value
  (`ptr sret`, with a result row for its type: what it constructs, or the sret callee it hands x8 to);
  GCRef<T> parameters by value as `[1 x i32]` (one pointer in a register, as armv7 passes it); ScriptAtom by
  reference (it has a copy constructor).
- **Fields**: fieldmap2 (Session 66), then the a64 leaf map; a member whose address is taken is the outermost
  aggregate at its offset, named as FP35 names it (the class of the method it is passed to as `this`, or that
  parameter's type: `member_type`); a member no shared function maps is placed between the AIR places of its
  mapped neighbours (the one field of its size and int/float kind, or of the class FP35 passes it as; a run of
  like members at a fixed step maps by index; ties go to the neighbour it sits next to); a member of a base class
  at offset 0 uses that class's map; members AIR has but no AIR code reaches get their path from the layout dump
  with a type-only (`~`) witness. `reflashed/fp35/layout_fixes.tsv` holds what changed shape: SParser (FP35 adds an
  "unsafe" flag at 0x17 and a bounds field at 0x20; both absent in AIR 32), sizeof 40.
- **Base classes and GC wrappers**: "passes a pointer to X where Y* is expected" -> X+0 is obj:<element 0> in AIR's
  struct, one row per level down to Y, each witnessed (inner levels by the constructor or, for template wrappers,
  by a method of that instance that hands `this` to the next wrapper; its callee is lifted so the witness
  resolves); a level no AIR code names is `base:`; with no witness for the inner levels the outer row points at
  the innermost member (`0.0`). GCMember<T> -> GCMemberBase<T> -> GCRef<T> -> T*. AIR's template instance names
  have no arguments, so FP35's are rebuilt from the pointee (from FP35's use, or from AIR's typed IR).
- **Virtual calls**: `ldr xA,[xB]` followed by a slot load -> vtable row for the type, with the AIR module that
  defines `_ZTV<type>` (CorePlayer, ScriptObject, telemetry::Telemetry).
- **Calls that are not lifted** (`reflashed/fp35/calls.tsv`): MMgc's inline functions that FP35 compiled out of line
  with debug checks (RCObject Inc/DecrementRef, GC::GetActiveGC, IsPointerToGCPage, GCFinalizedObject new,
  DeleteTagged*) go to `airwasm/plat/mmgc/fp35gc.cpp`, the same avmplus inline code compiled against AIR's config
  (hcc.sh) and renamed to FP35's names at build; ScriptAtom::GetNumber too (FP35 reads the boxed double through the
  atom's untagged bits, which the lifter cannot type; the bridge does what AIR 32's inlined copy in
  CorePlayer::ToNumber does). Printing (PrintJobComplete), the desktop audio-device sync and the Debugger's console
  error output are nops; FP35's ScriptThread "variable name" (ScriptThread+0x48, no such member in AIR 32) reads as
  a new thread's (undefined). Debug asserts (mpi_debugstr, _AvmAssertMsg) are logged (`[avm1] ...` in the page log)
  and the code goes on, as in FP35 (airwasm/plat/avm1.c).
Result: 475 rows, problems 2,519 -> 0; fp35lift writes 230 functions, 13,605 instructions; IR verifies.

**Player.** `airwasm/player/build.sh` takes `$W/fp35/fp35.bc` (fp35lift's output): opt -O2, the lifted
`fp35__ZN10CorePlayer15HandleDoActionsEb` renamed to the real symbol, retargeted like AIR's modules; sdoactions's
stub is made weak (weaken.txt). AIR for iOS shows "Uncompiled ActionScript ... unsupported on iOS" before it queues
a DoAction tag (ScriptThread::DoTag calls CorePlayer's AOT-warning hook, `showAOTUncompiledABCWarning`): replaced
by an empty function (weak in CTAIRAppController). reflashed.wasm 15.05 MB (+0.14 MB).
A trap in HandleDoActions turned out to be a stale fp35.bc in `$W/fp35` (the assert then still trapped); checked by
a canary probe after every call (1,336 sites), which found the frame intact. air.html: `&stack=1` logs the wasm
stack of an error.

**Tests.** `tests/movies/src/avm1.ts` -> `tools/tests/avm1/t_*.swf` (version 6, no natives: gotoAndStop to a red frame,
then to a green one when a condition holds). 7/7: true, false (red), 5==5, 2+3==5, var x, 2<3, "a"+"b"=="ab".
The 4 AS2 corpus SWFs now run without error but draw only the background: they draw their result with
createEmptyMovieClip/beginFill, which are among the 131 AS2 natives AIR lacks.
Gates: st3dtri60 [64,65,127,255], eitest 14/14, corpus 31/37 AS3 (unchanged).
Known gaps: the -O0 lifted code keeps its frame in volatile memory (slow paths); FP35's "variable name" feature;
AS2 printing.
Next: the AS2 natives (lift FP35's DispatchProc natives with the same generator; roots = the 131), then the
corpus AS2 SWFs, then speed of the lifted code.

## Session 68: AIR player at FP32 level: AS2, input, text, menus, settings, speed, packaging

**AS2.** AIR for iOS replaced FP's AS2 global setup (CorePlayer::InitGlobalObject plays a built-in 40,073-byte v8
movie with one DoAction that defines the AS2 globals through ASnative) with `InitGlobalsWithoutScript`, which sets
up nothing. `reflashed/fp35/global_movie.py` takes that movie out of the FP35 binary at build time (data, never committed:
`$W/fp35/global.swf`; build.sh embeds it); `airwasm/plat/avm1.c` overrides InitGlobalsWithoutScript to play it
(PushDataBuf, PushDataComplete, StopPlay, ForceActions). AIR's DoActions passed `undef` as HandleDoActions' flag
(its stub ignored it): irpatch passes the real value. AS2 corpus 4/4.

**Input and stage.** `reflashed_mouse(type, x, y, buttons)` (plat/page/extif.c) drives coreplayer::View's Mouse*/RightMouse*/
MiddleMouse* entry points; coordinates are drawing-buffer pixels (the bundle asks for AIR's "high" display
resolution when devicePixelRatio > 1, as a Retina iPad). Cursor: AIR never asks, so View::CalculateCursor runs
after each mouse event and the page sets the CSS cursor (hand, I-beam). Resize: UIKit autoresizing in objc/fw and
DisplayList::Invalidate after a resize (noScale stages redraw). Wheel: AIR has no View::MouseWheel; extif.c does
Flash Player's part: MouseEvent.MOUSE_WHEEL to the object under the mouse (HitButton, else the root), AS2
`Mouse` listeners' onMouseWheel through CorePlayer::InvokeListenerScripts, and TextField scrolling.
TextField.mouseWheelEnabled is a stub (false) in AIR: kept in extif.c (on unless turned off).

**Text.** Device text draws through CGContextShowGlyphsWithAdvances: airglyphs.js renders TrueType outlines from
the Liberation fonts (airwasm/web/fonts, SIL OFL; Arial/Times/Courier metrics) into wasm memory. CGFontCopyTableTags
must return raw tag numbers (AIR checks for 'glyf'/'CFF '). roundf/round/ldexp in plat/system/libc.c compiled to calls to
themselves (infinite recursion hidden by the 60 KB stack): written out.

**APIs.** ContextMenu, ContextMenuItem, ContextMenuBuiltInItems and NativeMenuItem.enabled are AS3 stubs in AIR's
avmglue ABC: reflashed/abc/patch_avmglue.py makes 31 of their methods native (plat/page/ctxmenu.c), with real constructors.
Relative URLLoader/Loader paths resolve against app:/ (the bundle): a bundle miss is fetched next to the SWF
(plat/system/vfs.c -> host_bundle_fetch). Sockets fail as on a machine with no network (connect thread run inline: the
page has no threads); AVCaptureDevice reports no devices. Corpus 41/41.

**Context menu.** On a right press AIR's View dispatches MouseEvent.CONTEXT_MENU (not when the movie listens for
rightMouseDown, as Flash Player 11.2+); AS3 InteractiveObject.onContextMenuEvent then calls the menu's
dispatchContextMenuSelect and display, both made native: MENU_SELECT goes to the menu (owner from
InteractiveObject::_setContextMenuOwner, target kept as CorePlayer's custom-menu weak ref), and display() marks
the menu for the page. A wrapper around EventDispatcherObject::DispatchMouseEvent (irpatch renames the original)
notes whether CONTEXT_MENU went out at all. The page (airplayer.js, src/windows/context-menu.ts) shows the movie's items, then
the built-ins its ContextMenu leaves on: Zoom In/Out, Show All, Quality, Play, Loop, Rewind, Forward, Back
(PlayerDebugger's handlers inside CorePlayer at +68; the root timeline's frame count at ScriptThread+96 decides the
timeline items), then Settings and About. A custom item gets MENU_ITEM_SELECT (MenuItemEventManagerAS3's steps).

**Settings, storage.** airsettings.js: Flash Player's Settings panel in 7.css (Privacy: camera/microphone
ask/allow/deny, answered by AVCaptureDevice's authorization; Local Storage: the site's limit, default 100 KB, use,
delete) and About. The app's home directory (SharedObjects, files under Documents/Library) persists in
localStorage per SWF URL (airhost.js): written once per frame for changed files, restored before main; over the
limit a file stays for the session only.

**BlurFilter crash.** 18 rasterizer functions are grafted from the arm64 slice (their armv7 asm has no port). Their
Hardened<int> checksums read `avmSecrets` as i64 entry 57; armv7 code uses i32 entry 49, so every check in the
grafted CompositeFastBitmapSlab failed (abort through OutOfMemoryShutdown) as soon as a cached bitmap (a filter)
was drawn. A64Graft.h maps the arm64 entries to armv7 ones (matched by use counts across both slices: 57->49,
287->236, 338->676, 475->156) and loads them as i32.

**Speed.** (1) glGetError is a synchronous GPU round trip (5.6% of a software-rendered frame): answered 0 unless
`?glerrors`. (2) Apple built the bitcode -Os for armv7: retarget.sh now strips optsize/minsize and runs LLVM's O2
for wasm32 with SIMD128 (AIR_OPT, default O2) before gc-spill; +4% size. (3) AsmFix pinned gUseNEON to 0, so no
NEON path of the rasterizer ever ran (and BuildRenderTables, grafted from arm64, never set it). Now only functions
whose NEON path has unported asm, calls an asm-only routine or an intrinsic lowerNeon lacks are pinned; the rest
keep the flag (on) and run their NEON code as SIMD128 (AIR_NEON, default 1). vqdmulh on 8 x i16 lowers to
i32x4 multiplies and i16x8.narrow_i32x4_s. Release: airwasm/player/release.sh (wasm-opt -O3 + brotli):
15.8 MB -> 12.0 MB, 2.6 MB brotli.

| (Chromium, SwiftShader, medians of 3) | -Os (before) | O2 + NEON |
|---|---|---|
| render.swf (640x480 software raster) ms/frame | 27.5 (29.4 with glGetError) | 23.9 |
| rainbow.swf (1080x1080, 3D bitmaps) ms/frame | 46.9 | 38.5-40.8 |
| jitbench until green, jit / interpreter | 1413 / 5337 ms | 1147-1301 / 4968 ms |
| perf.swf ms/frame | 1.04 (2.26 with glGetError) | 0.96 |
| sm64 in game | 60 fps, 3.2 ms/frame busy | |

The FP32 build measured render.swf at 17-19 fps (Session 56) where this build gives 37-40 fps; jitbench until
green ~1.2-1.3 s in both. Timings on this machine vary by about 20% from run to run.

**Memory.** airtest MEMLOG: memchurn (4-8 MB BitmapData/ByteArray per frame), render and sm64 over 60 s: wasm
memory flat (128, 128, 211 MB), JS heap flat; System.totalMemory steady at 7.4 MB in memchurn.

**Packaging.** airplayer.js holds the player (canvas, input, menu, settings, storage) for both the test page
(air.js) and `<reflashed-player>`: src/element/ has engine 'air' (config.engine, ?engine=air), also the
automatic choice when the browser has neither JSPI nor cross-origin isolation, since this build needs neither.
ExternalInterface callbacks appear on the element; pause/resume/destroy/probe work. scripts/site.ts adds
assets/reflashed.wasm.br, gl_extra.json, fonts/ and js/air/.

Gates: corpus 41/41 (AS2 4/4) with jit and with jit=0; st3dtri60 [64,65,127,255]; eitest 14/14; lctest got=1.
Known gaps: AS2 onMouseWheel gets no scroll target; camera and microphone have no devices; sockets do not connect.

## Session 69: AIR player rebuilt from scratch; two JIT fixes; release site

The workspace was new (no SDK, bitcode or work dir), so the whole AIR player was rebuilt from the SDK zip
(SHA-256 matched Session 59) and the user's FP35 Debugger upload, following HOWTO. Steps that HOWTO did not
record are now in HOWTO's Session 69 section: the GC-safety list `nogc_full.txt` (gcgraph.py over the
FreezeLayout/AsmFix/ObjcLower output of every module, with externals that call back into the engine treated as
collecting), the inputs fp35tables.py reads (`/tmp/sym/all.tsv`, `$W/layout/map.json`, `$W/vtables/`), and the
disassembly format fp35fields.py/fp35tables.py parse (`name:` headers, `addr:\top\targs` lines, `bl name`
operands). With those, the FP35 field map came out exactly as in Session 66 (26,208 shared functions, 2,141
classes, 9,686 fields) and fp35lift lifts HandleDoActions in 5 rounds (477 rows, 230 functions).
Retarget: 1132/1133 modules (sqlite3_all still crashes llc; not linked); traps only in NEON-pinned functions.

**JIT fixes (the clone of avmplus had edits the committed patch lacked).**
- InvokerCompiler::assemble still called nanojit's Assembler (no back end here: the player failed at the first
  compiled invoker with `missing _ZN7nanojit9AssemblerC1...`). With AIRWASM_JIT it now hands the fragment to
  `reflashed_jit_assemble` like CodegenLIR does.
- JIT calls to a method returning Number went through `env->_implFPR` with a `(i32,i32,i32)->f64` call_indirect,
  but a new MethodEnv's entry is `BaseExecMgr::delegateInvoke`, which returns an Atom: "function signature
  mismatch" (13 corpus movies trapped, video.swf too). Found by recording the indirect target and CallInfo
  typesig before each JIT indirect call (temporary): target delegateInvoke, typesig 4684 = D(P,I,P). Now
  CodegenLIR calls `reflashed_jit_dcall(env, argc, ap)` (jit.cpp) for Number results, which resolves delegateInvoke
  first, as delegateInvoke itself does, then calls the entry as Number-returning.
Both are in `airwasm/avmplus-air32.patch` now. Corpus 41/41 (AS2 4/4) with the JIT; jit=0 still works.

**Defaults.** The JIT, AIR_OPT=O2, AIR_NEON=1 (SIMD128), the interpreter split (interpsplit.py) and wasm-opt -O3
were already the defaults; the page/element turn the JIT on unless `?jit=0` / `config.jit === false`. What was
not: player/build.sh linked the JIT only if `$W/wj` existed, silently building an interpreter-only player
otherwise. It now builds the JIT first when it is missing (NOJIT=1 still leaves it out). build_jit.sh takes
AIR's definitions from `wa/` when the VM-only `wi/` set is absent.

**Release.** reflashed.opt.wasm 11.9 MB, 2.6 MB brotli. AIR-only site (index.html + demo.html with
`engine: 'air'`, st3dtri60/hover test SWFs) checked in headless Chromium: viewer and all four demo players run.

**Flash 32 vs AIR.** Before removing the Flash 32 build: Flash 32 plays NetStream video (video.swf Sorenson +
MP3, video264.swf H.264 + AAC, Session 12); the AIR player does not (Sorenson: Buffer.Full, no picture, time
stays 0; H.264: NetStream.Play.Failed, since AIR iOS decodes H.264 with VideoToolbox, not implemented). Neither
has camera, microphone or sockets.

## Session 70: Flash Player 32 engine removed

The user chose to remove the Flash 32 build (x86 PPAPI recompilation) now and fix video in the AIR build later.
Its last commit is 008201f (a `last-flash32` tag could not be pushed from this environment: the git proxy refuses
tag pushes and the REST ref API). Removed: build.sh, runtime/, host/, tools/gen.py, lifter.py, simd*.py and the
post-lift patchers, tools/native/, tools/jitsurvey/, tools/corpus.js and the FP32 release/link scripts, web/pp*.js,
player.js, jit.js, test.js, pptest*.js, the site's FP32 copies.

- `src/element/`: the AIR engine only (no JSPI/threads/backend choice; `config.engine`/`backend` are gone, `jit`
  stays). `callbacks` lists the ExternalInterface callbacks the SWF added (airhost.js now records them on the target
  and fires `reflashed-callback`).
- `scripts/site.ts`: AIR-only site (`site/js/` and `site/assets/` are generated, no longer committed).
- `web/eltest.js`: serves the site layout from the source tree with the AIR player; eltest.html all checks pass with
  `?test=1` (probes need preserveDrawingBuffer). The echo check compares objects with sorted keys (AIR enumerates
  AS3 object properties in its own hash order).
- README.md and CLAUDE.md describe the AIR engine.
Corpus 41/41 (AS2 4/4) with the JIT.

Known gaps carried over: video (Sorenson: no picture; H.264: AIR iOS used VideoToolbox), camera/microphone,
sockets, AS2 onMouseWheel scroll targets.

## Session 71: Settings movie, Key.isDown, a GC crash, a sound-clock freeze

Four user reports, each fixed in the AIR build.

- **Settings panel 1:1.** The HTML panel (airsettings.js openHtml) was a look-alike. FP35 carries its own Settings
  movie (a CWS v6 SWF, 215x138) inside the binary; `reflashed/fp35/settings_movie.py` copies it to `$W/fp35/settings.swf`
  and puts one DoAction in front of frame 1 standing in for SettingsManager: `inputState` from FlashVars `is_*`,
  `CheckVisibility` (without it the movie ignores clicks), `System.security.escapeDomain` (without it the domain
  line is empty), and a 50 ms poll that reports a set `AlertResponse` as `getURL("http://reflashed-settings.invalid/
  <answer>?...")`. airsettings.js `openSwf` plays it in a second ReflashedEngine over the movie (overlay `#flash-settings`,
  keys go only to it while it is up, `openURL` takes the answers: `ok` closes, `klimit` sets the storage limit);
  the HTML panel stays as the fallback when settings.swf is absent. make_site.sh copies it into site/assets.
- **Text colour.** CoreGraphics glyphs() drew red and blue swapped into BGRA contexts (`(info & 0x7000) == 0x2000`):
  the settings movie's blue text was orange. Fixed in airwasm/objc/fw/CoreGraphics.m.
- **SMBZ spacebar (Key.isDown).** AIR iOS stubs `CTPlayer::IsKeyDown` to return false (no hardware keyboard), so AS2
  `Key.isDown` was never true. `airwasm/plat/keystate.c` overrides it (weaken.txt) with `host_key_down`, a set of
  held key codes that airplayer.js keeps from keydown/keyup (cleared on blur). SMBZ now continues on space.
- **Binding of Isaac "memory error".** The lifted FP35 DefineFunction2 hands `FunctionScriptObject::
  SetRegisterParameters` a `DebugRegisterRecord` allocated by FP35's FixedMalloc; AIR's destructor later frees it with
  free(), which trapped (out of bounds in free() from ~FunctionScriptObject during GC finalisation). The call now goes
  to an MMgc-bridge function (calls.tsv, fp35gc.cpp) that destroys the record and frees it the FP35 way, so AIR
  never holds it (AIR only uses it for the debugger). Isaac plays to character select, memory ~200 MB.
- **Dance animation freezes until Play is toggled.** The sound clock: airhost.js uses the page clock while the
  AudioContext is suspended (Chrome: until the first click) and the AudioContext clock once it runs. Stream sound
  queued on the page clock (seconds since the page opened) then counted as seconds "ahead" on the AudioContext's clock
  (seconds since it started), so the player stopped feeding sound and the stream-synced timeline stood still for as
  long as the page had been open before the click. Toggling Play rebuilt the streams. Fix: when the clock source
  changes, every stream's end time moves to the new clock's now. Reproduced with dojo.swf (suspended context resumed
  at 10 s: one 10.6 s gap before, none after).

Gates: corpus 41/41 (JIT and `jit=0`), st3dtri60 px [64,65,127,255], eitest 14/14, eltest all ok.

## Session 72: isle.swf (huge JIT method), NSSet members, Firefox 115 (no wasm tail calls)

- **isle.swf** (a 440 MB CrossBridge/FlasCC game, 554 MB uncompressed): the browser rejected one JIT module
  ("local count too large"): wasmback.cpp gave every LIR value its own wasm local and V8 allows 50,000 per function.
  The method then ran in AIR's interpreter, with two stalls of 2.4-3.2 s before the LEGO logo. Now `assignLocals`
  shares locals between values whose live ranges don't overlap (LIR is SSA in program order; a value lives from its
  definition to its last use, stretched to the source of every back edge whose label it is live across, and to the
  end when it is live across the setjmp resume point); allocp values keep their own local (the prologue sets them).
  A method that still needs more than 49,000 locals, or a body over 7.6 MB, stays in the interpreter without being
  sent to the browser. isle: 0 rejected, stalls 1.7-1.9 s and 1.2 s, LEGO logo at 20.5-22.5 s instead of 25-26 s
  (headless SwiftShader).
- **`[unimpl] InterruptionListener copyWithZone:`**: our NSSet stored members as dictionary keys, which copies them;
  NSSet only retains. AIR's CTAudioSessionManager keeps its InterruptionListener objects (not NSCopying) in an
  NSMutableSet. FWDict has `fwRetainKeys` now; NSSet's dictionary retains its keys.
- **Firefox 115 ESR** ("wasm validation error: unrecognized opcode: 13 0", i.e. return_call_indirect): llc had
  `+tail-call`, so LLVM turned tail calls into return_call (5,542 in the release build; 9,030 before wasm-opt).
  Firefox has wasm tail calls from 121, Safari from 18.2. Everything else the release uses is in Firefox 115
  (checked with `wasm-opt --detect-features` and a scan for newer opcodes): SIMD128, bulk memory, legacy wasm
  exceptions, non-trapping float-to-int, sign extension, mutable globals. The JIT's modules use none of the newer ones.
  Without tail calls the render benchmark drops from 36.2 to 32.7-34.0 presents/s (6-10%), so there are two players:
  `reflashed.wasm` (tail calls, the default) and `reflashed_nt.wasm` (`airwasm/player/variant.sh $W nt`: its own
  wa/ wj/ pl/ in `$W/v_nt`, `AIR_TAILCALL=0` for retarget.sh and release.sh). reflashed.js validates a
  26-byte module with one return_call and loads the nt player when the browser rejects it. The objc framework
  objects (pl/fw) are only rebuilt when their sources change: delete them when switching flags.
  Tested: corpus, triangle, eitest and eltest with both players; eltest with `NOTAIL=1` (the probe fails, as in
  Firefox 115) loads the nt player. No real Firefox 115 here (the download host is blocked from this environment).
- **Safari 14** ("WebAssembly.Module doesn't parse ... invalid section"): paused at the user's request. Safari 14
  has no wasm exceptions (15.2), SIMD (16.4), bulk memory or non-trapping conversions (15); a player for it needs
  setjmp/longjmp through JS instead of wasm exceptions, no SIMD, and a JIT without try/catch. Known gap.

## Session 73: movies in the "remote" sandbox, loaderInfo.url as on the web

creator5_b15.swf (Sploder's Physics Puzzle Maker) stopped with `uncaught SecurityError: Error #3207` at
`Security.allowDomain`. AIR packages our movie as the app's own SWF (app:/<name>), so it ran in AIR's
"application" realm, where SystemSecurityGlue's allowDomain / allowInsecureDomain throw #3207 (the only two
throw sites of 3207 in the runtime) and Security.sandboxType reads "application".

- First try: `SecurityContextTable::GetRealmForURL` mapped app:/ (UrlResolution kind 5) to realm 0, "remote".
  It worked, but the realm also picks the SecurityDecisionCallout (GetDomainForURL: realm 5 ->
  ApplicationFileSecurityDecisionCallout, 1-3 LocalFile, 4 ApolloRuntime, 0 none), and with none SharedObjects moved
  from `Library/Application Support/com.example.airwasm/Local Store/#SharedObjects/` to
  `Documents/#SharedObjects/<random>/app:/<swf>/`: every existing save would have vanished. Dropped.
- Kept: the realm stays "application" inside the runtime (storage, LocalConnection names, load permissions as
  before); what the movie sees is the remote sandbox. irpatches: SecurityDomain::GetRealmName's switch table names
  realm 5 "remote" (SecurityContext module), and the two realm-5 tests in SystemSecurityGlue compare with -1, so
  allowDomain / allowInsecureDomain return normally. Realm names: 0 remote, 1 localWithFile, 2 localWithNetwork,
  3 localTrusted, 5 application.
- `loaderInfo.url` / `loaderURL` said app:/<name>; sitelocks compare them with their sites. airwasm/plat/sandbox.c
  wraps AIR's two getters (renamed by irpatch, LoaderInfoGlue) and turns app:/ into the web address
  (airhost.js `host_map_url`: the page's SWF URL for the main movie, other files relative to it). Relative loads
  still resolve against app:/ inside the runtime and go through the VFS (fetchSync next to the SWF), as before.
- creator5: no error; served as www.sploder.com (Chromium `--host-resolver-rules`) its sitelock passes and the
  editor opens. From another host it shows its own "Sitelock activated." screen, as Flash Player would.
- New corpus test `sec_sandbox` (sandboxType "remote", allowDomain / allowInsecureDomain / loadPolicyFile don't
  throw, loaderInfo.url is http). SharedObject path unchanged (sharedobj with `&verbose=1`).
- variant.sh also retargets the modules irpatch.txt / weaken.txt name when those lists changed.
- site/serve.py: browsers offer `Content-Encoding: br` only over https or to localhost, so a plain-http host name
  got HTTP 406 for the player; serve.py now unpacks the .br itself when Python has the brotli module.

## Session 74: SharedObjects as in the browser Flash Player

The user asked for Flash Player's SharedObject behaviour exactly, without keeping the saves of the earlier builds.
AIR runs Flash Player's own SharedObject code (sharedobject module: ResolvePersistentStore, UpdateClient,
DiskUsageCallback, the .sol writer); what differed was the movie's address, the storage limit and the request.

- **Address.** Every security context gets its URL in `SecurityContextTable::GetContextForURLCore`; airwasm/plat/
  sandbox.c (irpatch rename) changes an app:/ URL in place to the web address it stands for (`host_map_url`). The
  movie is then a web page's SWF in every respect: realm "remote" (no SecurityDecisionCallout), its site and path,
  relative URLs and policy files against the real address, loaderInfo.url from the context. The Session 73 patches
  (realm 5 named "remote", allowDomain's realm-5 test) now only matter for content that stays app:/: the Settings
  movie, which airsettings.js starts with `appSandbox: true` (in the remote realm its buttons ignore clicks: its
  nativeVisibleCheck wants the player-UI context). Ordinary AS2 mouse input works in the remote realm (tested).
- **Folder.** Flash Player's layout from the real URL: `Documents/#SharedObjects/<random>/<host>/<swf path>/<name>.sol`
  (`#localhost` for localhost, as Flash Player's code does), `localPath` a prefix of the SWF's path ("/" shares a
  site's saves), secure SharedObjects only for https SWFs, bad names / foreign paths / secure on http throw #2134.
  airhost.js keeps everything under `#SharedObjects` for the whole page origin (`reflashed:so:<path>`), so movies of one
  site share saves through localPath; the app's other files stay per movie (`reflashed:<swf url>:<path>`).
- **Limit.** AIR's `SettingsManager::GetDiskUsageLimit` (privacyui) always said -2 (no limit). plat/system/sostore.c
  replaces it (weaken.txt): the page's Local Storage setting for the movie's host, 100 KB by default (Flash Player's),
  -2 for unlimited (`host_storage_limit` -> `FlashSettings.limitBytes(url)`, per host now). The host store layer no
  longer enforces a limit of its own.
- **Pending.** AIR's `UpdateClient` returns 0 when the data does not fit (Flash Player's request step was taken out).
  irpatch: that case returns -1 (DispatchProc then answers "pending", already in AIR's code), and `reflashed_so_need`
  records the bytes needed and free. sostore.c gives the SharedObject a request id (offset 168, the field
  `SharedObjectList::DiskUsageCallback` matches) and asks the page (`host_storage_request`); the answer
  (`reflashed_storage_answer`) calls Flash Player's DiskUsageCallback, which flushes and sends netStatus
  `SharedObject.Flush.Success` (status) or `SharedObject.Flush.Failed` (error). Offsets: SharedObject+4 CorePlayer,
  CorePlayer+2328 SharedObjectList.
- **The request.** airsettings.js `requestStorage` plays the Settings movie with inputState.Mode 1 (its pop_storage
  frame: "Allow <host> to store information on your computer?"). Allow calls `pop_changeKlimit(-2)` ("what was asked
  for") and Deny only answers 'ok', so 'ok' with klimit -2 is Allow; the movie runs without remembered settings for a
  request (`store: null`). Allow sets the host's limit to the first level that holds the request. Without
  settings.swf an HTML dialog asks. Test pages (air.html `?test`) answer at once (`&storage=allow`, otherwise deny).
- **.sol format** unchanged from Flash Player's writer: `00 BF <len> 'TCSO' 00 04 00 00 00 00 <name> 00 00 00 03`
  then AMF3 entries (checked byte by byte on a small save).
- site/index.html passes `?swf=` movies with their URL (`load({ bytes, name, url })`), so they get their real
  folder; dropped files keep the page's address.
- New corpus test `so_rules` (flushed, localPath "/", #2134 cases, pending + Flush.Failed). Corpus 43/43.

Still differs: the Settings panel keeps the limits in the page's localStorage per page origin and host, not in
Flash Player's `#SharedObjects/<random>/macromedia.com/support/flashplayer/sys/` files; saves are per browser
origin (localStorage), where Flash Player's are per computer; "Never ask again" in the Local Storage tab is not
tied to the request.

## Session 75: application domains and the API web movies see (creator5_b21)

creator5_b21.swf stopped at "VerifyError: Error #1053" then "ReferenceError: Error #1065". The user then asked for
the whole built-in API to be compared with Flash Player's, so that every SWF sees what it would in the browser.

- **The movie's own domain.** The editor loads an embedded haxe SWF (its texture generator) with
  `LoaderContext(false, new ApplicationDomain())`. That SWF defines `flash.Boot` (with an instance `init`) and `haxe
  extends flash.Boot` overriding `init`; the editor itself has a different `flash.Boot`. In Flash Player the loaded SWF
  is a sibling of the editor's domain (both children of the system domain), so it gets its own Boot. AIR's runtime
  sets the main SWF's DomainEnv (ScriptPlayer+1500) to the player builtins' own (Runtime::initCommon and
  runtime::playContent), so the editor's classes went into the domain flash.* lives in, every new ApplicationDomain
  inherited them, and `haxe` overrode a Boot without `init`: #1053, then #1065 for the movie's document class.
  Found with temporary wrappers around Domain::newDomain / DomainEnv::newDomainEnv / DomainMgr::addNamedTraits /
  AvmCore::prepareActionBlock (the main movie's pool had the player pool's domain). Fix: irpatch renames those two
  writes to `reflashed_root_domainenv` (plat/system/sandbox.c), which keeps the domain PlayerAvmCore::GetToplevel has already made
  (the security domain's, a child of the player domain) and gives it to the content player.
  ApplicationDomain.currentDomain now holds the movie's classes (getQualifiedDefinitionNames was empty before).
  currentDomain.parentDomain is still null (AIR's get_parentDomain hides a toplevel's root domain; FP35's code is the
  same). New corpus test `app_domain` (assets/adchild.swf from assets/adchild.hx). The Physics Puzzle Maker opens
  with its textures.
- **API versions.** avmplus marks a name with the API version that introduced it (a U+E000+660+v character at the end
  of its namespace URI); a movie sees names up to its own version, in its series. AIR's core runs the AIR series
  (AvmCore(gc, kApiVersionSeries_AIR)) and gives a SWF 16 movie AIR_3_3, which also sees every AIR-only name: a web
  movie could see flash.filesystem.File, SQLConnection, StageWebView, URLRequest.userAgent... Flash Player runs the FP
  series, where AIR-only versions become VM_INTERNAL. irpatch makes PlayerAvmCore's core FP-series and renames
  `getDefaultAPI`; plat/system/sandbox.c turns AIR's version into its FP twin (kApiVersionSeriesTransfer: SWF_16 for
  AIR_3_3), as Flash Player's getDefaultAPI picks from the SWF version (FP35: SWF 10 -> 7, 11 -> 10, n -> 2n-12).
  AIR 32's table: 77 versions, latest AIR 75, latest FP 74, 76 VM_INTERNAL. The FP series is 0, 2, 5, 7, 10, then the
  even versions from 12.
- **The diff.** reflashed/abc/diff_api.py reads the builtin and avmglue ABC from AIR's IR (AbcData, PlayerAvmCore) and from
  the FP35 Mach-O (symbols avmglue_abc_data / _length) and compares classes, functions, constants and every public
  member (kind, final/override, signature with defaults, slot types, getter/setter) at a SWF version (`--swf 32`).
  Before: 126 AIR-only names, 163 FP-only. With the FP series alone: 26 AIR-only classes still visible (unversioned in
  AIR's ABC: NativeApplication, NativeWindow, HTMLLoader, URLRequestDefaults, XMLSignatureValidator, ...) and ~70
  members (MouseEvent.clickCount/commandKey/controlKey, Socket.remoteAddress..., Event.CLOSING..., FocusEvent.direction,
  Capabilities.languages, DRM extras), plus names Flash Player versions differently (System.disposeXML FP 10.1,
  MouseEvent.RIGHT_CLICK SWF 15, SecureSocket SWF 13, VideoTexture).
- **airapi.py** (run by lcabc.py on its copy of avmglue's ABC) gives those names AIR_1_0's marker (hidden, and a
  subclass may define the same name without #1053) or Flash Player's marker; tables from `apidiff.py --plan`. It adds
  ContextMenuBuiltInItems.clone (an AS3 body: a new instance with the eight flags), so avmglue has one method more:
  irpatch gives AIR's NativeInitializer 5572 methods and 363028 bytes (lcabc pads to the original + 4096). Left alone:
  NativeMenu / NativeMenuItem and their members (ContextMenu's bases: renaming them made ContextMenu's overrides
  illegal, #1053 numItems), the ContextMenu family's AIR overrides (items, numItems...; ContextMenu is final in Flash
  Player, so no movie can clash), names newer than AIR 32's VM knows (> 735).
- LocalConnection.isPerUser (asked for) was already there (FP_10_0_32): the first diff counted the FP series as the
  even versions and missed it.
- After: no AIR-only name visible at any SWF version. FP-only left: TVSDK / Primetime (135, com.adobe.tvsdk.*), the AV*
  streaming classes (flash.media.AV*, AVLoader, flash.events.AV*, avSendToURL), DRMMetadataEvent, StageVideo.
  attachAVStream, AuthorizedFeatures.enable*, NetStream.resetDRMVouchers. Still different: constructors keep AIR's
  extra optional arguments (MouseEvent, KeyboardEvent...), Context3D.drawToBitmapData its two extra optional ones,
  InteractiveObject.contextMenu is typed NativeMenu (Flash Player: ContextMenu), ContextMenu/ContextMenuItem are not
  final.
- New corpus test `api_surface` (SWF 16: File/NativeApplication/Worker hidden, a MouseEvent subclass with its own
  clickCount, a Socket subclass with its own remoteAddress, ContextMenuBuiltInItems.clone, System.disposeXML).
  aircorpus.js takes QS (e.g. `QS='&jit=0'`). The JIT's throw trace (`&jittrace=4`) prints the third argument too.

Gates: corpus 45/45 (AS2 4/4) with the JIT, with jit=0 and on the no-tail-call player; st3dtri60 [64,65,127,255] and
eitest 14/14 on both; AVM1 smoke 7/7; element tests 24/24 (both players); lcpage 4/4; creator5_b15 / b21, isaac,
smbz, dojo, isle run as before.


## Session 76: Settings panel inside the movie, 3D bitmap speed, loading another SWF

**Settings panel.** The panel (FP35's settings movie in a second player) was a fixed-position box over the page at the
canvas's place: it did not move or scroll with the element and left the movie as it was. FP35 (dbg_a64.s):
SettingsManager::CanDisplay centres the 215 x 138 panel (times the scaling factor) in the View's client rect, the whole
player area, not the stage rect, and returns false when that area is smaller than the panel; DoLayout gives the
settings layer the inverse camera matrix, so the panel is 1:1 whatever the movie's scale mode. No dimming and no
freeze in the native code (IsPlayerUIActive only lets the settings movie's actions run at once; IsSettingsUIUp is used
for full screen), and the settings SWF has no full-size shape: the dimming the user remembers is drawn by us
(wrong, see Session 82: Flash Player does dim the movie).
airsettings.js now puts `#flash-settings` inside the player (the canvas's parent: the element's shadow root, or the
test page's box, made position:relative), covering the canvas with rgba(0,0,0,.5), the panel centred at
floor((w - 215) / 2), floor((h - 138) / 2) and kept there by a ResizeObserver. Pointer, wheel and key events stop at
the overlay (a click on the dimmed movie gives the panel the focus back), the context menu is off there, and
airplayer.js's modal check looks for the panel in the canvas's root node (it was document-only, so it never saw a
panel inside a shadow root). A player area smaller than 215 x 138 opens no panel, and a storage request is answered
"deny", as CanDisplay makes Flash Player do. The movie keeps running behind the panel, as in Flash Player.
Checked at 550x400 showall, 800x300 noscale, 300x600 exactfit, 215x138 noborder (panel fills it), 200x150 (none).

**3D bitmaps (3d rainbow is so awesome 3.swf, 1080x1080, four fl.motion 3D planes).** 68% of a frame was
CRaster::Blt32Perspective, running the plain C path: about 2.9 million blitted pixels a frame (the planes' cached
bitmaps are 2115 px wide and about 70% transparent; Flash Player blits the same spans) at 11 ns a pixel.
- retarget.sh exported AIR_NEON=1 after the first opt run, where AsmFix reads it, so every retarget since Session 68
  pinned gUseNEON to 0 and no rasterizer NEON path ran. The export now comes first; raster, bmpfilters, geom,
  jdcolor, jidctint and mcbmpcache are the modules with gUseNEON (retargeted). That alone: 45-47 -> 27-30 ms a frame.
- airwasm/plat/raster3d.c replaces Blt32Perspective for the smooth, non-repeating case (irpatch renames raster.bc's
  to air_orig_Blt32Perspective, which still does the rest): four pixels at a time (one f32x4 divide, nearest, trunc,
  clamp, offsets), two pixels' 2 x 2 source blocks per bilinear step in i16x8 (top/bottom exact in 16 bits, the
  vertical mix in i32x4 extmul), and a pixel pair whose source pixels are all 0 gives 0 without the arithmetic. Against
  the C path (a side-by-side check over 377 million pixels): 0.1% of channels differ, by at most 8 of 255, from
  stepping x, y, w by 4 dx per lane instead of one add a pixel; the stored-back stepper matches. Microbenchmark:
  4.4-4.8 ns a pixel (1-wide SIMD 7.4); in the movie Blt32Perspective's share at 2x went from 65 to 49 ms a frame.

| rainbow, busy ms a frame (Chromium, SwiftShader) | devicePixelRatio 1 | 2 (2160 x 2160 drawing buffer) |
|---|---|---|
| before (C path) | 45-47 | (not measured; ~4x the pixels) |
| NEON paths on | 27-30 | 94 |
| + raster3d.c | 28-31 | 81-95 |

At devicePixelRatio 1 the movie now keeps its 24 fps; on a 2x screen the player draws four times the pixels (AIR's
high display resolution) and runs at 10-12 fps. Left: FillRect and BuildLinearGradientSlab (the planes' bitmaps are
redrawn every frame), Composite3dSlab, texSubImage2D.

**Loading another SWF.** site/index.html refused a second pick ("reload the page"). Now a pick (or drop) destroys the
running element and makes a new one; a movie replaced while it loads is destroyed when its load returns, and the
file input is cleared so the same file can be picked again. player.stop() now ends the instance for good: input
listeners, the host's AudioContext (closed, so queued sound stops at once; host.close()) and the WebGL context
(WEBGL_lose_context, so a page that loads many movies stays under the browser's live-context limit); the element's
destroy() also removes an open Settings panel. Checked: five picks in a row (dojo, rainbow, hover, st3dtri60 twice)
and three picks 400 ms apart: one player each time, the last one running.

Gates: corpus 45/45 (AS2 4/4) with the JIT, with jit=0 and on the no-tail-call player; st3dtri60 [64,65,127,255] and
eitest 14/14 on both; AVM1 smoke 7/7; element tests 24/24 (both players); lcpage 4/4.

## Session 77: bug compatibility by SWF version (algorithmcrew_109 #2109)

algorithmcrew_109.swf (SWF 10, Sploder's Algorithm Crew) threw an uncaught ArgumentError #2109 when a mission
started: its setter `state` calls gotoAndStop(_state) on a clip whose current frame label differs, here with an empty
label on a clip without scene data. MovieClipObject::gotoFrame (same code in FP35) then throws #2109 only when the
current BugCompatibility has its first PlayerBugCompatibility bit (SWF 11 and up); Flash Player ignores the goto for
SWF 9 and 10. AIR's Runtime::initCommon gives the main movie's ScriptPlayer InitBugCompatibility(34), the latest
(AIR application content); Flash Player derives it from the SWF version (ScriptPlayer::SwfBugCompatibility,
CalcBugCompatibilityVersion: SWF 9 -> 0, n -> n - 9). irpatch.txt points initCommon's two calls (call or invoke:
lowerinvoke runs first) at plat/system/sandbox.c's reflashed_init_bugcompat, which leaves it unset, so the lazy path uses the
SWF's version. The game now plays (Mission Alpha, No Locks).

Debugging: the throw trace (`&jittrace=4`) now also prints the ActionScript methods on the stack (MethodFrame chain,
innermost first); airtest.js CLICK takes several clicks, `x,y[,button][,waitms];...`. tools/abcd (not committed):
a small ABC disassembler was enough to read the obfuscated setter.

Gates: corpus 45/45 (AS2 4/4); st3dtri60 [64,65,127,255]; eitest 14/14.

## Session 78: input text fields (stick-rpg)

Clicking an input TextField (stick-rpg's name field) stopped the player: AIR's TextEditController
(CTTextEditController, the iOS soft-keyboard editor) puts a UITextField or UITextView over the field, and our UIKit
had neither (stubgen's placeholder answered alloc only). UIKitControls.m now has both (UITextView a subclass of UITextField)
as UIViews that keep text, selection, delegate, font and colour and accept the editor's settings. Nothing more is
needed: the browser's keys reach the Flash text field through reflashed_key (CTPlayer::PostKeyboardEvent), as on the
desktop player. airtest.js: TYPE=text types after the clicks. Gates: corpus 45/45.

## Session 79: user bug reports, checked against Adobe's projectors

Reference: Flash Player 32 projectors, the Linux one on Xvfb and the Windows one under Wine (HOWTO, Session 79).

**Text fields** (stick-rpg). AIR for iOS leaves the caret, the selection and the keys to UITextField.
reflashed/retarget/text_selection.py puts calls to plat/script/textdraw.c into RichEdit::Draw where FP35 draws them; the same file gives
HandleKeyPress the Windows player's keys and implements PlatformEClipboard over the page's clipboard. Held keys repeat.

**The Edit menu.** AIR's View::RightMouseDown still has the desktop rules: a right press on a selectable field without
the focus gives it the focus and the caret, and no menu shows; on the focused field Flash shows Cut, Copy, Paste,
Delete, Select All, Settings, Global Settings, About. Password: no Cut or Copy. Read-only: only Copy and Select All.
Non-selectable: the normal menu. A ContextMenu's own items show there on Linux but not on Windows; we follow Windows.
Paste stays enabled when the page may read the clipboard, as a page can't know beforehand that it is empty. The normal
menu gained 100% and Global Settings (opens the same panel). Missing: Print.

**Right-click.** The movie keeps running under the menu but gets no input (3d_rainbow). A movie with a rightClick
listener takes the click and no menu shows (Run 3).

**Cursors** (SonicSpindrift: uncaught error at start). Mouse.registerCursor and friends are stubs in AIR iOS;
plat/page/cursor.c keeps the registry and the page shows url() cursors. Mouse.hide() had never hidden the pointer.

**Memory** (sm64, isle). rt.c has a coalescing allocator for big blocks; JIT modules are merged in batches; SWFs over
1 MB stay outside wasm memory (plat/system/vfs.c "held" files). isle: 1467 -> 1047 MB at the peak.

**isle's level transitions** came out wrong because gles2.js refused ReadPixels in BGRA.

**penguins** froze on Next: two SParser fields were swapped in layout_fixes.tsv (0x16 and 0x17).

**zook's blur scenes.** Layers up to 8221x5259 at quality 3, mostly transparent. plat/graphics/blur.c is AIR's box blur four rows
at a time in SIMD, now skipping transparent spans; plat/graphics/blit.c is PixelBlit32Ato32 in SIMD. Both are byte-identical to
AIR's (blurcmp.sh, blitcmp.sh). In this container about 3.0-3.5 -> 4 fps in the scene; Adobe's Linux projector does
about 2 there. Filters run on the CPU in both. What is left: blur 46%, blits 18%, clearing and freeing the layers 20%;
Flash can split filters over threads, we have one.

**reflashed/build/all.sh** builds everything from nothing; run on a fresh clone and an empty work directory.
fp35tables.py now reads `$W/syms.tsv` (was /tmp/sym/all.tsv).

Gates: corpus 45/45 (AS2 4/4) with the JIT and with jit=0, st3dtri60 [64,65,127,255], eitest 14/14.

## Session 80: video

Before this session no video played. References: Adobe's 32.0.0.465 projectors (Linux on Xvfb, Windows under Wine) for
pixels, events and sound, and Flash Player 35's arm64 code where a number had to be known.

**What was already there.** AIR's iOS library has the whole of NetStream (FLV and MP4 parsers, buffering, events), the
Sorenson, VP6 and Screen Video decoders, and ADPCM, PCM, Nelly, Speex and G.711. It leaves H.264 and AAC to the phone.
Those two and MP3 are FFmpeg n7.1.1 (`airwasm/ff/`, built by `airwasm/player/build_ff.sh`, LGPL 2.1 configuration), put
behind AIR's own decoder classes. `ff/ffmpeg.patch` gives them the deviations of Flash's decoders.
VP6 on armv7 is assembly; `tools/air/vp6c.sh` takes the C routines from the arm64 slice (module 1134).

**Threads.** AIR decodes on threads of its own. We have one, so four modules (filestream, NetStream, AsyncAVDecoder,
VP6Codec) are compiled with their thread functions as coroutines (ThreadCoro), which plat/system/threads.c resumes.

**Picture, identical to the projector's for the clips compared:**
- Quality: the desktop starts at "high" (4x4 samples), AIR iOS at medium; patched.
- YUV to RGB: `(l + 2*coef*(chroma-128)) >> 7`. 709: `l=(Y-16)*149`, R +230V, G -28U -68V, B +270U; 601: 204, -50, -104,
  258; FCC: 204, -48, -104, 260; SMPTE 240M: 230, -34, -70, 266. Full range luma: 129/128. The table based version is
  only used for the last column of embedded video. H.264's matrix comes from the SPS (5, 6: 601; 4: FCC; 7: 240M; all
  else, and none given: 709).
- H.264 deblocking: Flash's decoder (MainConcept) leaves the standard inside partitioned inter macroblocks, for intra
  macroblocks in P and B slices, and for streams that may hold fields; see the comments in ffmpeg.patch. 10 bit chroma
  is kept to 9 bits. PTS is the tag's time plus the signed 24 bit offset, held to +-8000 ms.
- H.263 deblocking (plat/media/h263post.c), scaled software video (plat/media/bltcodec.c, with the desktop SIMD code's signed 16 bit
  fraction), Video.smoothing and smoothed bitmaps (plat/media/video.c, for AS3 and AS2, plat/graphics/smooth.c).

**StageVideo** (plat/media/stagevideo.c). In a window the desktop player has no GPU planes: it composites up to eight in
software (CPUVideoPlane), also for old SWF versions. AIR iOS has one GPU plane. Its View was compiled with a
ColorConverter_t 16 bytes longer than the converter's own, so it compared the wrong fields (irpatch.txt, View). Two
planes match the projector to the pixel. On the desktop GPU planes appear only in fullscreen; we stay in software there.

**Sound:**
- The AudioQueue (objc/fw/Audio.m) calls back when a buffer has been heard, not when it was handed over: 8 buffers
  (186 ms) in flight, opened with one full and seven 32-frame silent ones. NetStream.time follows from this.
- AAC: the first frame is silent but counts; more than two channels are folded down by position in the stream, whatever
  layout is declared. What still differs is AAC's noise substitution and Nelly's noise fill, random in both players.
- MP3 (ff/mp3.c): Flash's framing rules (8 KB window, `CMpegBitStream::DoSync`): the first sync needs two matching
  headers a frame apart, a frame whose bit reservoir is missing is silent as a whole, the last frame is played.
  Seeking matches the Windows projector (within 2 of 32768); the Linux projector differs from both.
- Resampling (plat/graphics/resample.c): 32-tap Kaiser windowed sinc; iOS has an empty filter there. CSoundDecomp has 4-aligned
  doubles (armv7 iOS), as every C mirror of an AIR object must.

**NetStream.** 100 ms default buffer and 30 s behind the playhead, as on the desktop (iOS: 3 s). Event order and API
results match (videoapi.hx, videoev.hx, AS2: avm1/videoev.as) up to timing: the order of Play.Start and Buffer.Full at
the start and `time` within 0.1-0.3 s vary on the projector from run to run too. The projector must have a sound device
for this (a PulseAudio null sink will do): without one `audioCodec` is 128 and it sends extra Buffer.Full events.

**Known differences.** Fullscreen StageVideo has not been compared. The Linux projector ignores a StageVideo's zoom while paused; ours changes it, as on Windows. Video to a Stage3D
VideoTexture draws, but the projectors here refuse it on their software driver (#3684), so its colours are unchecked.
Still missing: camera, microphone, RTMP (sockets), DRM.

## Session 81: H.264 in hardware, faster video drawing

**Hardware decoding** (ff/h264aac.c `h264_hw*`, airhost.js `host_vdec_*`). Where the browser decodes H.264 on the GPU
(WebCodecs, `hardwareAcceleration: 'prefer-hardware'`), the stream goes there, as with Flash Player's "Enable hardware
acceleration" (on by default) and while `NetStream.useHardwareDecoder` is true. FFmpeg does the rest:
- 8 bit 4:2:0 progressive streams only (`ff_h264_stream_info`, ffmpeg.patch): Flash shows the others in its own way.
- AIR's decode thread fits an asynchronous decoder: ConsumeData may answer false ("not now", it keeps the payload and asks
  again in 5 ms), GetFrame may have nothing, and a finished picture ends the thread's sleep (`reflashed_coro_wake`).
  EOF can come while a payload is still refused, so the end is only sent after it (`held`, `eofWanted`).
- Pictures are copied out (I420 or NV12) as they arrive, since a decoder has few. The colours stay Flash's: the matrix
  and range come from the SPS, not from the browser.
- When the browser fails, at any point (unsupported, an error, no pictures for 2 s, a stream that doesn't start with a
  key frame), FFmpeg replays what was kept since the last key frame and drops what was shown already. Injected failures at
  packets 1, 7, 60 and 200 lose no picture.
- The pictures are the standard's. Adobe's software decoder deviates a little from it, and FFmpeg here copies that, so
  the two paths differ: by up to 10 levels in some 5% of the samples of a normal 360p clip, more in extreme streams (the
  same as native FFmpeg with and without ffmpeg.patch).
- Firefox 140 (Linux) gives only RGB pictures, converted with its own colours: it stays with FFmpeg (`noPlanes`).
- StageVideo's renderState still says "software".

The machines here have no GPU, so real hardware is untested; `?hwvideo=any` (also `hwVideo: 'any'` in the config) takes
the browser's software decoder and runs the same code, `?hwvideo=0` never uses it.

**Drawing.** The YUV to RGB conversion (plat/graphics/yuv.c) and AIR's MipMapHelper (32 bit) are SIMD now: the first about 3.5 times
faster, both byte-identical to the old loops on random data and in 164 clips.

Page thread busy, 30 fps clips shown at 550 x 309, 4 cores without a GPU:

| clip | before | FFmpeg | browser's decoder |
|---|---|---|---|
| 720p | 62% | 54% | 32% |
| 1080p | 100%, 325 of 358 frames | 99%, 357 | 38%, 358 |

## Session 82: AIR against Flash Player

What AIR for iOS does otherwise than the desktop browser plug-in, found by comparing the built-in ActionScript of both
(apidiff.py, bodydiff.py), by our own movies in Adobe's projectors (airdiff, clip, hit) and by Ruffle's 4,700 SWF tests
(ruffle.js; their output.txt is Adobe's). AIR's side of each is replaced through weaken.txt, irpatch.txt, airwasm/plat and
airstubs.py.

**API** (desktop.c, airstubs.py). AIR leaves desktop classes out or stubs them: Capabilities, printing (a refused job as
without a printer), System, User-Agent, cursors, no microphone, full `toString()` of every event. Clipboard has its AS3 bodies
here: formats in the order they were set, deferred handlers, object references. The browser's rule for it is kept: writing
needs a user action (#2191), reading only in a paste (#2179); Adobe's projector lets a movie write at any time.

**A native class has no room for new slots**: the VM allocates sizeofInstance bytes. Clipboard's added slots first overlapped
its C++ fields, then lay past its end. Its `avmglue_classEntries` entry and `createInstanceProc` had to grow (irpatch.txt, 60/48).

**Settings panel** (airsettings.js): one record as SettingsManager keeps it, per-site limits, "Remember", the storage request,
the tab last shown; Flash Player does dim the movie behind it. **Links and page security** (navigate.c, sandbox): #2051,
#2060, #2137, #2146, #2149 by allowScriptAccess, allowNetworking and the sites of page and movie.

**Keyboard and focus.** A touch device has no key state and is always active. Key.isDown, isToggled, activate/deactivate,
keyLocation and the layout's key codes come from the page (keystate.c, keyevent.py). View::HandleKeyPress sends copy, cut,
paste and selectAll to a focused object that is not a text field, never without a focus.
- Text without a key (mode bit 16, Windows' WM_CHAR): input methods, characters outside the BMP one UTF-16 unit at a time.
- A dead key (bit 17) has a keyDown and no text. The page is not told its character: the US layout's is used.
- A browser only offers input methods and phone keyboards on an editable element. An invisible textarea has the page's focus
  while a Flash text field has the movie's (UITextField becomeFirstResponder, airplayer.js `textInput`). Only on Android are
  words shown while being composed. Tested with Chromium's composition events, not on a phone or a Mac.

**Mouse.** AIR for phones takes a press near an object for one on it (ProximalHitInfo in DisplayList::HitButton, 40 times the
display scale). Flash Player has no such thing: the radius is 0 now (irpatch.txt). A click where the mouse already is sends no
mouseMove.

**Buttons and Tab.** DisplayList::ButtonFocusSet skips the events of four button types on iOS; irpatch.txt puts them back.

**File dialogs** (plat/page/filechooser.c, vfs.c). iOS has none. FileReference's browse, load, save, download and upload use the
page's: `fileDialog` in airplayer.js opens a file input or saves a download, and AIR's file threads run once it answers.
Test: filetest.js. As with links, a movie from another site than its page needs `allowscriptaccess=always`.

**Projector mode.** Ruffle's outputs come from the standalone player, which differs from a page in security and in what needs
a user's click. `projector: true` (airplayer.js, `reflashed_player_cmd(14)`) switches that; ruffle.html uses it, pages must not.
It has to be set before the first frame (`reflashed_init_bugcompat`).

**Pixel Bender** (plat/mmgc/pixelbender.cpp). AIR for iOS keeps the shader interpreter (ssmir) and leaves the bytecode loader
out, so Shader, ShaderFilter, ShaderJob, beginShaderFill and blendShader did nothing. The loader turns the bytecode into
ssmir's opcodes and fills in ShaderData.
- Words are big-endian; the 16 bit register and integer fields inside them are swapped.
- Flash's own bugs are kept: `equal` on vectors compares with the first source component, `notEqual` on matrices has no result.
- ShaderJob works on threads: ShaderJobManager::Thread is a coroutine now, or no job would ever run.
- AIR scrambles ByteArray's buffer pointer, so avmplus's inline accessors to it (GetLength, get_length, GetReadableBuffer) crash.
  Use the virtual reads and `Available()`. Also check with `nm` that such an object defines no weak copies of them: the linker
  could take those for the whole player.

**Tests that are not bugs here.** Ruffle's focus tests repeat a MouseMove at the same place, which the player ignores (ruffle.html
moves one pixel on). edittext_hscroll runs on past the frame its output stops at.
add, asnative, as_set_prop_flags, closure_scope, allow_networking_import_assets and edittext_restrict_events behave as in
Adobe's Windows projector.

### Session 82, continued: Ruffle's suite against Adobe's own projector

`tools/tests/adobe/` holds small movies with Adobe's trace output beside them (`run.js` compares, `build.sh` rebuilds them).
A Ruffle test that fails is worth comparing with Adobe's 32-bit Windows debug projector in Wine first: about a quarter of them
print there exactly what we print (outputs recorded on another player version or a Mac, a missing server, `file://` rules).

**Geometry** (plat/graphics/geom.c). Off-stage objects in SWF 9 and hit tests of objects with no parent use AIR's shortcuts; replaced.
MatrixConcat, MatrixInvertTest, MatrixTransformPoint and MatrixDeltaTransformPoint are in C with Adobe's x87 rounding: wide
sums, the determinant and the last sum rounded to float, then twips.

**Numbers.** Out-of-range double to int gives 0x80000000 as on x86 (wasm's saturating conversions do not). `Math` is Windows'
x87 code (plat/system/x87.c, table from reflashed/analysis/x87_tables.py): results differ from a C library's in the last digits. AVM1's `+` and `*`
convert the left operand first (plat/script/avm1order.c); the lifted Mac code starts with the right one.

**Dates** (plat/system/timezone.c, `host_tz_rule` in airhost.js). AIR's localtime_r is UTC here, so AS3 dates ignored the visitor's
time zone. Flash on Windows applies this year's daylight saving rule to every year; so does this.

**System and Stage in AS2.** `_highquality = 1` is high quality; System.useCodepage (non-Latin code pages of SWF 5 and
`useCodepage`), exactSettings and showSettings; Stage properties in SWF 5/6; PrintJob and StageCapture functions
(plat/page/printjob.c); the focus handlers of a destroyed object (plat/mmgc/focus.cpp).

**Crashes.** AVM1's string comparison wrote past a buffer. A heap growth close to 4 GB wrapped (plat/system/heap.c). Endless
recursion ends in #1023 at the wasm stack's limit. Long trace lines are no longer cut.

**AS3 loaded over AS2's level 0** (plat/script/stageroot.c). Flash throws the VM away and builds a new Stage; AIR's belongs to the
window and stays, tied to the old root. `stage` was null and the movie never started. The new root now takes the Stage.

**Stage3D "software"** (plat/graphics/stage3d.c) gets the WebGL context instead of #3702.

**Which texts differ on purpose:** http URLs for `file://` ones, HTTP status, device font sizes. `Error.getStackTrace()` is
null below SWF 13 or so, as in release players; Ruffle's outputs are a debug player's.

## Session 83: exact pixels, sockets, Workers, four Stage3Ds

Ruffle's suite (4,707 tests): 3,988 pass, 372 more differ only in float digits, order of warnings or the like (LOOSE), 310 fail,
35 need more ticks, 2 stop. 84 of the failures print exactly what Adobe's Windows projector prints over HTTP; most others need a debug
player's error texts. HTTP comparisons matter: over `file://` the projector's sandbox answers differ.

**Pixels** (252 pictures compared with Adobe's Windows projector, all equal). Colour matrix and colour transform round as the
x86 SIMD code does (Intel's packed multiply keeps the high half without the half bit). Bitmap smoothing has four modes by
quality and SWF version. AVM1's Add2 calls valueOf in Windows' order. Object bounds depend on the SWF version *of the object's
own movie* (> 10), not the root's. JPEG: Adobe's inverse DCT and colour conversion rounding, so pictures match bit for bit.

**Loading.** .sol files are read before the first frame (a movie may read a SharedObject in frame 1). Signed Flex libraries
(.swz) load with their digest and signature check (plat/system/swz.c).

**Full screen** (plat/page/fullscreen.c). `allowfullscreen`/`allowfullscreeninteractive`, a user's click or key within Flash's time,
fullScreenSourceRect, Escape. fscommand goes to the page (`onFSCommand`, `<id>_DoFSCommand`). The user-action rule holds for
clipboard writes and pop-ups as well.

**Focus.** The window of the first frames is focused as in the projector. Off-stage display objects have a display (geometry,
text measurement and hit tests work before addChild).

**Sockets** (plat/system/sock.c, airhost.js). Socket, SecureSocket, XMLSocket and RTMP(S) go through a WebSocket proxy
(`scripts/socket-proxy.ts` or websockify); TLS is the proxy's work, its certificate result is passed on. Policy files are asked for
on port 843 and the socket's own port as in Flash. RTMPT and RTMPS over HTTPS use fetch and need CORS. AIR's RTMP code waits
in blocking loops: they are coroutines (ThreadCoro.cpp). iOS asks SCNetworkReachability first; that answers "reachable".

**Workers** (plat/system/green.c). AIR has the isolates and starts a pthread for each. Here each worker isolate is a green thread:
its own shadow stack and its own wasm stack through JSPI (WebAssembly.promising/Suspending), all on the page's thread. No
SharedArrayBuffer and no special headers are needed; two workers do not run at once, they take turns at safepoints
(5 ms slices), so the page stays alive while one spins.
- Needs JSPI: Chrome/Edge 137, Firefox 153. Without it `Worker.isSupported` is false, as in players that lack workers.
- A promising export costs a little per frame. Movies that contain no `createWorker` name in their ABCs lose it after 60
  frames (`reflashed_decode_abc`, `waitable` in airhost.js).
- The safepoint flag shares a word with the stack overflow check: the overflow handler took a poll for "no overflow" and
  returned, so recursion ran into the browser's own limit (irpatch.txt, handleStackOverflowToplevel).
- CF run loop sources, observers and timers must be real Objective-C objects: ~CTIsolateRunLoop releases them.
- A worker's timers run off a 4 Hz run loop timer on iOS; 60 Hz here.
- Tests: tools/tests/workers.

**Four Stage3Ds** (plat/graphics/stage3ds.c). AIR's loops over them are unrolled for a count of one. Entry 0 alone still draws straight
into the window's framebuffer. The first context for another entry switches all of them to textures, put in the window in
order under the display list; entry 0's back buffer is configured again for that. Test: tools/tests/stage3ds (8 modes, equal to
Adobe's projector but for one level where a translucent shape is blended by the GPU). StageVideo is offered for every SWF version.

## Session 84: faster effects, page API

**Effects.** Blend modes and filters have SIMD rows (plat/graphics/rasterrow.c and the filter code): most bitmap blends and filters take
as long as in Adobe's Windows projector or less. Vector shapes are still about 1.5 times slower (60 shapes: 16 ms against 10.8 ms),
colour transform, glow, colour matrix and smooth rotation 1.2 to 1.4 times. Radial gradients and convolution follow Windows' code:
79 of 80 pictures equal, the other differs in one pixel by one level.

**HTML parameters** (plat/page/pageapi.c, `reflashed_page_look`): scale, salign, bgcolor, menu, wmode, quality, base, play and loop are set
before the movie's first frame. A page's bgcolor has a higher priority than the movie's (DisplayList::SetBackgroundColor).
- wmode=transparent: DisplayList byte 4 makes the rasterizer leave the background out, but the GL framebuffer is still cleared
  with the movie's colour unless the view's render mode is 5 (a transparent window). `reflashed_view_mode` answers 5 to the rasterizer
  and to clearFrameBuffer only: Stage3D asks as well and must not see it.
- Relative addresses are resolved against the page, as the browser plug-in did, not the movie; `base` changes that. NetStream
  stays relative to the movie. The iOS code resolves through vtable slot 98 (ResolveURL); slot 100 (ResolveURL2) is the page's.
  This follows the documented behaviour and Ruffle's; no browser with the plug-in was at hand to compare.

**The plug-in's JavaScript methods** (GetVariable, SetVariable, TGotoLabel, ...) go through `reflashed_page_call`. Volume was never
connected: it is a master gain now. docs/API.md describes the configuration. Test: `PAGE=api` with web/eltest.js.

## Session 85: browser extension

`extension/` is an MV3 extension for Chromium and Firefox around the same `src/element/` (its `host` glue replaces fetching and compiling).
- A page's Content-Security-Policy that lacks `wasm-unsafe-eval` forbids `new WebAssembly.Module` in the page's world. In Chromium the
  isolated world may compile, and a synchronous CustomEvent's detail carries the module over, so the JIT works at full speed.
  Firefox refuses to clone a module across principals (cloneInto throws, postMessage gives `messageerror`): a frame of `player.html` there.
- `player.html` is an extension page: a plain fetch there has the extension's host permissions and the visitor's cookies. Movies in it
  load through policy.js with the rights of their own address, and allowScriptAccess is never.
- `RufflePlayer` is a fixed accessor whose `invoked` is true: a copy of Ruffle that loads later leaves the page's movies alone.
- Tests with Ruffle 0.8.0 on the page, in Chromium and Firefox 162 (WebDriver BiDi over Node's WebSocket, no geckodriver).

## Session 86: camera and microphone

`airwasm/plat/capture.c` (player side) and `airwasm/web/aircapture.js` (getUserMedia). AIR has Flash Player's own Camera, Microphone, codecs
and publishing; what was missing is the privacy part, which AIR leaves empty, and the devices.
- `SettingsManager::IsMuted(object, ask)` asks the host. Two questions: Flash Player's (the settings movie's Mode 2, `requestPrivacy` in
  airsettings.js, answered 1 or 0), then the browser's, once, for all the kinds asked for meanwhile. Movies ask in every frame, so a
  question that could not be shown (a player under 215 x 138) counts as refused until the panel is used.
- `DoPrivacyStatus` sends `Camera.Muted`, `Microphone.Unmuted`, ... to the AS3 object or to `onStatus`. AS3 listeners are found by the
  *interned* type string: `PlayerAvmCore::constant(109)` is "status"; a new string with the same text finds nobody.
- PlatformCamera's modes, start, stop and frames are replaced. Any size works: the page covers the wanted size and crops. Frames are BGRA,
  the bottom row first. A picture is pulled when the browser has a new one (requestVideoFrameCallback).
- The microphone is an Audio Queue input (objc/fw/Audio.m). `Microphone::ThreadBody` is a coroutine: irpatch.txt puts a DoSleep(0) before
  each provider read, since the provider itself sleeps too deep for one. An AudioWorklet from a blob records; ScriptProcessor where
  the page's CSP forbids blob scripts.
- `getEnhancedMicrophone()` takes the sound from the other Microphone objects, which hear `Microphone.Unavailable`: documented behaviour.
- Published to an RTMP server through scripts/socket-proxy.ts and read back with ffmpeg: Sorenson H.263, Nellymoser and Speex are right.
  `H264VideoStreamSettings`: Session 88.
- A C declaration with another return type links with a warning and *traps when called*. There were three (SetVariable, SetStage3DPlane,
  SBitmapCore::PICreate); player/build.sh fails on them now.

Test: `node airwasm/web/capturetest.js` (50 checks with Chromium's fake devices).

## Session 87: memory and CPU

**After `destroy()` nothing may point at the player**, or its whole wasm memory stays (72 MB per restart in a small game). What did:
an open MessagePort with a handler (the threads' `chan`), the cursor timer, a function put over `gl.getError` (the element keeps its
canvas, the canvas its context, the context our closure), `PermissionStatus.onchange`, and the ExternalInterface callbacks, which are
methods on the element: they go away with the movie now. Test: `node tools/tests/leak.js [movies]` (WeakRefs after a forced collection).
With a big canvas the process still grows for about a dozen restarts and then stays level (measured over 18): every player is
collected by then, so it is probably Chromium keeping the buffers of recent WebGL contexts.

**The movie's file** is not kept twice: the player has it in its own memory, so the element and `host_file_read` drop theirs (over 1 MB) and
fetch it again (from the browser's cache) if the movie is started again.

**Blur** (`plat/graphics/blur.c`): AIR turns the picture, blurs the rows, and turns it back, with a second full-size buffer. Large pictures go in bands
of columns instead, the same pixels (`tools/tests/blurcmp.sh`, "bands"). wasm memory never shrinks, so the peak is what counts: 701 -> 626 MB
in a game that blurs a 165 MB picture.

**Blocks of 1 MB and more** come straight from malloc now and go back when they are freed (MMgc's `LargeAlloc`, as on Windows; it was off
because wasm has no virtual memory, see rt/port.cpp and irpatch.txt). In the heap's own regions a growing ByteArray left every earlier size
behind, and small blocks in a region's tail kept it from being released. isle: 1065 -> 862 MB (528 of them are the unpacked SWF).
Checked against Adobe's player: lengths over the limit (Error #1000), growing, shrinking, zeroed memory, compress, Vectors,
domainMemory resized while in use, large BitmapData. A 512 MB string or `new Vector.<Number>(0x1fffffff)` stops both players.

**GPU stalls**: resolving a multisampled picture asked WebGL for the renderbuffer's size (getRenderbufferParameter and
getFramebufferAttachmentParameter wait for the GPU process). gles.js notes sizes and attachments as they are set: script time of
a small game halved (8.5 -> 4.3% of a core). The rest of the glGet calls are answered by the browser without a round trip.

## Session 88: hostile movies, cross-site loads

**Movies written to break the player**, compared with Adobe's: `tools/tests/adobe/as2stress` (25 AS2 frame scripts: circular prototypes,
clips removed inside their own events, watch/addProperty loops, ...) and `stress.swf` (about 90 AS3 cases: display list cycles, NaN and huge
sizes, malformed ByteArrays, AMF, JSON, regular expressions, an exception in every frame). All print what Adobe's prints; two empty traces are
right (Adobe's stops the script as well). `run.js` leaves out the error texts and stacks that only the debug player has.
- An AS2 object that is its own prototype made `ScriptObject::SetSlot` walk for ever. FP35 has the same loop, Windows' Flash 32 has not:
  the walk ends after 256 now, as other lookups do (`plat/script/protochain.c`, irpatch.txt, module splay).
- Where Adobe's player crashes, ours stops too: `new Vector.<int>(-1)`, AMF nested over 3000 deep, `(a|b)*c` over 6000+ letters.
- Recursion ends (#1023) at about 50-65% of Adobe's depth: 338 nested `dispatchEvent` against 740, 3408 plain calls against 5174. The
  browser's stack is fixed (984 KB in Chromium; the deepest of these cases needs more than 500 KB of it), and running out of that would be fatal,
  so the limit stays. JSON or XML nested over about 1500 (XML) to 3500 (arrays) deep gives #1023 as well (Adobe's: over 10000 for JSON). It stopped the movie
  before: they check the memory stack, where their levels are cheap, and the browser's own stack ended first; irpatch.txt makes a level cost more there.

**Cross-site loads**: AIR adds `x-flash-version` and its own `User-Agent`. To another site the first makes the browser ask before the
request (a CORS preflight), which servers that merely send `Access-Control-Allow-Origin: *` do not answer, so such files never loaded.
airhost.js leaves the User-Agent to the browser and sends `x-flash-version` to the page's own site only. With that, missing, empty and broken
pictures, movies, sounds and texts on another site give the events and status codes of Adobe's player, in the same order.

**build_all.sh** redoes finished steps whose sources changed since (`redo`), so `git pull` and running it again is enough.
**The Ruffle page** (`ruffle.html`) did not wait for a frame during simulated input since Workers came in (frames may be promises).

**Scripts that never end** stop after 15 seconds as in Flash Player. AIR has this limit switched off and partly compiled out:
- `CorePlayer`'s constructor sets "no limit" (byte 936), and `EnterScriptTimeout`'s constructor does not start the clock; irpatch.txt puts
  both back (`reflashed_enter_timeout` in `plat/system/stuck.c`). The end of the scope, the deadline and the errors were still there.
- AS3: error #1502, which a script can catch, then #1503, which it cannot. The JIT counts loop turns down (`reflashed_poll_left`), and looks
  at the clock at 0 (`reflashed_slice_poll`, `reflashed_script_timeout`); the interpreter polls likewise. Cost: nothing measurable in most loops, about 10% in the
  tightest vector loop. Recursion without a loop is not stopped, and is not in Adobe's player either. `tools/tests/adobe/endless.swf` prints what Adobe's prints.
- AS2: the question "A script in this movie is causing Adobe Flash Player to run slowly" (`confirm`; the host option `scriptStuck` replaces it).
  A frame that may not show dialogs gets the answer "yes".

**Out of memory**: AIR shuts the player down from inside itself and waits for its own thread, so the page hung. The movie stops now
(`CorePlayer::OutOfMemoryShutdown`, plat/system/stuck.c). Adobe's process ends there.

**Damaged movies** (`tools/tests/fuzz.js`): copies of 772 movies with 1 to 12 random changes each. The first 1600 or so found the two hangs above
(endless script, out of memory) and no traps; 1200 more with both fixed found nothing.

**Damaged files that movies load** (`DATA=1 node tools/tests/fuzz.js`, through `tools/tests/fuzzdata/fuzzdata.swf`): PNG, JPEG, GIF, SWF, MP3, FLV,
MP4 and plain data for zlib, AMF, XML, JSON, CSS, regular expressions and shaders. A PNG whose data is cut or wrong stopped the movie:
`SObject::BuildEdges` asks the fill's bitmap whether its edges snap to pixels, but a bitmap that does not decode has turned the fill into a
plain colour by then, and the pointer was colour bytes. The answer was not used (Session 75 switched the snapping off, as on Windows), so
irpatch.txt takes the question out. ruffle.html's harness prints the stack of a trap with `STACK=30`.

**H.264 publishing** (`plat/media/h264pub.c`, `host_venc_*` in airhost.js). AIR's phones have `NetStream.videoStreamSettings` without code behind it.
- The settings live in `GC::AllocRCRoot` memory, one per NetStream, dropped by its destructor. An RCObject held from a plain GCRoot would be
  freed by the reference counter.
- `SorensonVideoCompressor::CreateVideoMessage` is asked for a message per picture. With H.264 settings on its NetStream the picture goes to WebCodecs'
  `VideoEncoder`, and what the encoder has finished comes back: the AVC sequence header first, then pictures, each with the time it was taken. `HaveMessage`
  (false in AIR) makes the camera ask until the queue is empty, so a message is usually one picture late.
- Profile and level are the movie's; a level too low for the picture is raised, an encoder that refuses is tried with 3.1 and 5.1. Odd sizes lose
  a row or column. Bandwidth 0 means "whatever the quality takes": 0.12 bits a pixel at quality 80, doubling every 20.
- Without an encoder Sorenson goes out as before.
- Read back from an RTMP server with ffmpeg: baseline and main are right, 15 pictures a second, a key frame every 15.

**The mouse wheel in AS2**: text fields did not scroll at all, since they have no DisplayObject and the wheel stopped there; now it goes to the field's
RichEdit in both languages. `Mouse` listeners get the clip under the mouse as second argument (`SObject::GetOwnerThread` of `DisplayList::HitTest`).

**Random input** (`tools/tests/monkey.js`): mouse, wheel, keyboard, text, resizing, focus, pause and volume at random, 120 to 250 inputs a movie. Nothing
stopped or hung in the first 150 corpus movies with input or text or in 50 rounds over eight full games.

**The extension in Firefox 115 to 127**: the build without wasm tail calls goes into the Firefox package, and `legacy.js` stands in for content scripts in the
page's world (new in 128): `window.eval` in the page at document_start, or a `<script>` of the extension's where the page's policy forbids eval (Firefox lets
it through). The player's scripts come the same way from bridge.js. `sender.origin` came in 126, so the bridge says when its page has none. Firefox
before 127 leaves "access your data for all websites" of a new extension to the visitor: the options page asks at the installation.

**The context menu and the page's styles**: the checked items and "Quality" inherited the page's centred text. The menu starts from `all: initial` now, and
has its own values for what a page may say about `ul` and `li` and so do the dialogs of `airsettings.js` (`tools/tests/menustyle.js` compares pictures).

**The microphone and camera tabs of the Settings panel** follow what a browser allows:
- A browser names its devices only after a permission. Until then the lists hold a placeholder; `fwDevices` (`fp35settings.py`) rebuilds the open tab's menu
  once the names are known. Chrome's "(vvvv:pppp)" is cut off, equal names are numbered.
- Opening the microphone tab asks nothing: a note in its empty corner says "Click here to test the microphone.", and a click asks. The camera tab has Adobe's
  own click on the preview. The note also says when the browser waits for an answer, blocks the device, finds none, or the device is in use.
- Chrome ignores `deviceId: { ideal }` (it opened the default device every time), so a chosen device is asked for with `exact`, and any other if it is gone.
- A choice made earlier was never used: Flash looks for `defaultcamera` in lower case and capture.c compared with `Camera`. A choice now reaches a running
  movie too (`CameraInstanceManager::DefaultChanged`, `MicrophoneInstanceManager::DefaultChanged` and `SettingChanged` for volume and echo).
- Panel and movies share one permission and one open device (`clone()` of the track): cameras in Firefox and on Windows often open only once.
- Everything the panel opened stops when its tab or the panel closes.
- Tests: `capturetest.js` (Chromium), `captureff.js` (Firefox).

**Hidden helper movies**: sploder.net's physics creator keeps a 1x1 transparent movie outside the page that paints textures for the HTML5 test through
ExternalInterface. With `autoplay: 'auto'` it waited for a click nobody could make. A movie that cannot be clicked (under 16 pixels, transparent,
`pointer-events: none`, left of or above the page) starts at once now; its sound still waits for a gesture. The creator's own bug, the same in Adobe's
player: after "Test Flash" `BackgroundEffect.skip` is 2 and a still effect (stars) in the background dialog is drawn only every second time.

## Session 89: vector shapes, a slow game scene

**Antialiased shapes** (`plat/graphics/rasterrun.c`): the span routines of AIR's rasteriser in SIMD, the same pixels (`tools/tests/rasterfuzz`: random vector
scenes, a checksum each, two builds compared; 9,000 scenes, none different). `BitmapData.draw` of 60 stacked shapes 16 -> 15.3 ms, in a layer
23 -> 18, multiply 24 -> 19.7, add 23.5 -> 19.7, overlay 25 -> 21.5; ordinary art (`Tiles.hx`) 9.33 -> 9.17. Adobe's projector is still faster on the
stacked shapes: 10.75, 14.66, 12.75, 17, 17. Dropped: edges in arrays from one arena; faster on stacked shapes, slower in the game below.

**The one-channel box blur** (alpha of drop shadows, glows, bevels; `run1` in `plat/graphics/blur.c`) handles 16 rows at a time: 300x200 0.103 -> 0.027 ms,
60x60 0.004 -> 0.001. 12,000 random cases give AIR's bytes (`tools/tests/blurcmp.sh`).

**A game that slows down in one place** (a Sploder platformer, its level edited so that the player starts there):
- No leak while playing: over 120 seconds of walking the wasm memory stayed the same, the JS heap at 5-7 MB and the time per picture level.
- The cost belongs to the place. The game redraws backdrop, tiles and filtered characters with `BitmapData.draw` each frame: 15-16 ms a picture beside
  the sign, 24-26 ms at the worst spot, of the 33 ms that 30 fps allow. A CPU slowed by 1.25 gives 24 fps there, by 1.5 20, by 2 14.
- The collector (MMgc, incremental) runs about every 5 seconds for 0.7 seconds, 100 ms in all, up to 19 ms in one frame; those are the longest frames
  (37-41 ms, the middle one 20). That is AIR's own pacing, left alone.
- About 5 ms a picture under "(program)" in headless Chromium is its software compositor reading pixels back, which a machine with a GPU does not do.

**Replaying after a death** (the same game, and a lighter one of the same engine):
- The game froze for about a second. 638 of the 996 ms of tearing the level down was `SObject::CreateChildArrayCache`: a container's array of children
  was thrown away at every removal and built again by the next `numChildren`/`removeChildAt`, quadratic in the children. Now only the leaving child's
  entry goes (`plat/script/children.c`, called from `DisplayList::RemoveParent` through `irpatch.txt`). Removing 6000 children from the end: 1001 -> 41 ms;
  the first 220: 5 ms. The order after 16,000 random changes is the same (`tools/tests/kids`). The teardown in the game: ~1000 -> 384 ms.
- What is left is the game building its level (its own scripts, XML, `BitmapData.draw`; about 1.1 + 0.9 s under the profiler), nothing standing out.
- Memory grows by about 13 MB at each replay of the lighter game: it loads its library SWFs with `loadBytes` again and keeps the old ones. Adobe's
  projector grows too, about 20 MB at each (104 -> 262 MB in 8 replays), so it is the game's doing. Embedded movies that are let go of are freed
  here (12 loads: 1-2 left, as many as with 5). In Wine the game needs its music taken out: without a sound device its replay throws.

## Session 90: the menu and the About window as on Windows

Measured from a recording of the Windows 7 projector (Flash Player 13) and from Adobe's 32 projector under Wine.

- **Zoom commands.** 100% and Show All both ran AIR's `Zoom100`. That one is 100% (scale mode noScale); Show All is `DisplayList::Home`. Command 14
  is now Show All. `state` also says whether the picture is zoomed (camera rectangle set) or at 100%, and the menu's ticks come from it: at the start Show
  All is ticked and Zoom Out grey; after 100% that one is ticked; zoomed in, neither, and Zoom Out works. Same as Adobe's at each step.
- **Drawing** (`web/ctxmenu.css`): Windows' thin dark blue tick as an SVG path instead of the "✔" character, also in Quality (no radio dots); 8 px
  separators, the arrow centred, room to the right of the text; menus fade in and the chosen item fades out alone.
- **Print...** prints the picture on the stage. The canvas can only be read in the frame that drew it, so the frame loop takes it after a redraw.
- **About** has the layout of Adobe's dialog template (500 x 117, MS Sans Serif 8, classic OK button). Its icon is drawn here, not Adobe's; the first line
  adds "(Reflashed)", and its tooltip has the JIT state and the licences.
- **The dialogs are windows** (`airsettings.js` `dialog`): the title bar drags them (left button; Escape puts them back; part of the title bar always stays
  on the page), Tab stays inside, the focus returns to the movie.
  Modal to the player only, as Adobe's: the movie is covered and a click on it makes the frame blink. The rest of the page is like another
  program: it gets its clicks and keys and the frame turns inactive, as when the browser loses the focus (`blur`, `document.hasFocus`). The
  window stays in the middle of the player until it is dragged; a smaller page pushes it in, a larger one gives it its place back.
- **Selecting text**: none in the menu and the dialogs, except in fields; dragging or double-clicking in the movie selects nothing of the page; the text
  of the player's error message can be selected. Test: `tools/tests/menuwin.js`.
- **Windows' opening and closing** (`OPEN` and `CLOSE` in `airsettings.js`): a perspective, scale and opacity fitted to each frame of the recording.
  Opening: 265 ms from 0.925 of the size, tilted, fading in quickly; closing: 250 ms to 0.948, tilted the other way, fading late. No animation
  with prefers-reduced-motion. The page behind is not darkened.
- **Glass**: Windows 7 mixes the blurred background (49%), its brightness in the window colour (43%) and the colour (8%). For the default colour
  #74b8fc a `backdrop-filter` and one tint give the same within 4/255 on average; the reflections keep their place on the screen. The filter is on
  the animated element itself: on a child, an opacity below 1 above it would hide the page from it. Without `backdrop-filter`: the opaque frame.
- **The slow Sploder scene again**, before Session 89's shape and blur work against now, two alternating runs of 20 s each while walking: 23.7 -> 23.1 ms of
  script a picture, 29.5 -> 29.8 pictures a second. The faster routines are a small part of that scene; its cost is the full redraws.

## Session 91: Reflashed

The project's name is Reflashed. The page script is `src/element/`, the element `<reflashed-player>`, the API `window.Reflashed`, the
messages and events `reflashed-*`, the storage keys `reflashed:...` and `reflashed.settings:...`, the Firefox id `reflashed@reflashed`, the zips
`reflashed-site.zip`, `reflashed-chrome.zip` and `reflashed-firefox.zip`. There are no aliases for the names before it, and saves or
settings kept under the old keys are not read. These notes use the new names for earlier sessions too; commits before this one have
`flashwasm.js`, `FlashWasm` and `<flash-wasm-player>`. The settings movie calls the page at `reflashed-settings.invalid`, so a
`settings.swf` from before has to be made again (`reflashed/fp35/settings_movie.py`; build_all.sh does it by itself).

The icon is `extension/icons/reflashed.svg`; `scripts/icons.ts` draws the extension's PNGs from it. The site pages, the README and the
About box use it as well. The extension's pages follow the user's design (pictures in `extension/ui`, colours in `extension/src/ui.css`):
green when the browser is light, black when it is dark.
The switches there stretch between their two sides (the knob's edges have transitions of their own; none with prefers-reduced-motion). The
menu says "About Reflashed...", and the About and Settings windows are titled Reflashed (the titles inside the settings movie too, by fp35settings.py); the About box keeps Adobe's copyright and trademark
lines. What movies and pages can ask for is unchanged: version strings, the "Shockwave Flash" plug-in, ExternalInterface, SharedObject paths.

## Session 92: Global Settings, and when the menu's windows open

- **Global Settings** used to open macromedia.com's `player_settings_<lang>` (a 404 now). With the extension it opens the extension's options page:
  `options.globalSettings` -> page.js `host.settings` -> bridge.js -> background.js `openOptionsPage`. The bridge does it only within 5 seconds of a
  trusted click or key, once each, since `Security.showSettings` lets a movie ask for it. The extension's own player page calls it directly.
- Without the extension: a window of the player (`openGlobal` in airsettings.js). The site-wide choices are `opts` in the
  `reflashed.settings:<origin>` record; `option()` of reflashed.js reads them where it reads the extension's settings (`user()`), so both work alike:
  the visitor's before the element's before the page's. Nothing chosen, nothing changes. Stored Data is Adobe's Website Storage and Website Privacy:
  hosts from the stored `.sol` keys and the `domains` record; Delete needs a second click.
- **The "?" of the Settings panel** never worked: `getHelpURL` is `ASNative(2107, 99)`, which AIR does not have. fp35settings.py gives the button
  `fwHelpPage` (same length), which reports `help` to the page, and that opens Global Settings.
- **The About window came too early.** Its animation is Windows' own 265 ms, but it began in the frame of the click. In the recording (30 pictures a
  second) the menu is gone at picture 2891, its chosen item fades until 2898 and the window's first trace is at 2901. The menu now waits 320 ms before
  it opens About or Global Settings. The Settings panel, 13 to 18 pictures there, takes its time to load here anyway.

## Session 93: the start and loading screens

- **One screen** (`SCREEN` and `_overlay` in src/element/) for the play button, loading and errors: a round button whose ring fills. It used to be
  a 72-pixel circle that a small movie's box squeezed to an oval, and a bar with fixed values. All sizes are now container units (`cqmin`), so the
  button is whole from 16 x 16 on; the text is beside it in banners, below it in larger movies (the button stays in the middle), and only a tooltip where there is no room.
- **The numbers are real**: bytes of the movie (30%), bytes of the player (55%), then its start (15%, no finer steps: a browser does not say
  how far it is with compiling). Name, size, speed; "Waiting for another movie" when players start one after another. The turning light is a CSS
  transform, which goes on while the start blocks the page. The player's bytes are counted on `response.clone()`: Chrome still fills its cache of
  compiled code then (6.9 MB, as without). A compressed answer does not tell its real length; make_site.sh writes it into `WASM_BYTES`.
- The screen goes without a fade, once the movie has drawn its first frame. A fade begun when the movie starts is cut by that first frame, which can
  block the page for a second (sploder.net/make/plat.php): the screen could show again after it.
- A movie that starts by itself now loads the player beside the movie, not after it. Event `reflashed-progress` for pages with their own screen.
- About's last line breaks after "and/or" and ends left of the button's edge, as in the recording.
- **Firefox 115**: 115.15 refuses an extension whose manifest has `data_collection_permissions` (115.47 only warns); `AMO=1 scripts/extension.ts` adds it
  for addons.mozilla.org. Turn updates off for a test copy (`distribution/policies.json`, `DisableAppUpdate`): ours had become 153. Its automation sends no
  pointer events, so the menu's test there uses xdotool.
- Test: `tools/tests/startscreen.js` (12 sizes from a slow server).

## Session 94: our windows apart from the page

- **A shadow tree for each** (`layer` in src/windows/context-menu.ts): the menu, its fading item, the dialogs and the Settings panel are each in a `<reflashed-window>`
  whose shadow tree has 7.css and ctxmenu.css as one shared style sheet object. `:host { all: initial !important }` beats the page's own `!important`,
  and the host is a popover, so the browser's top layer keeps it clear of transforms, filters, clipping and z-index around it (browsers without
  popovers: `display: contents` on the root element). Page rules such as `body p { text-align: justify }` (sploder.net) reached About before.
- The movie's element, SetVariable and the like, ExternalInterface and LocalConnection do not go through these trees (tests: eltest, api, lcpage).
- Outside the trees events have the host as their target and `document.activeElement` is the host: use `composedPath()` and the root's `activeElement`.
  Ids inside are as before; the host has the id with `-host`.
- **Content-Security-Policy**: the extension brings the sheets as a script (`winstyle.js`, made by make_extension.sh), no longer by `insertCSS`, which
  does not reach shadow trees; inline styles in markup are set by script (`el`); where `data:` pictures are forbidden the tick, the X and the lists'
  arrow are drawn with gradients and clip paths (class `drawn`).
- **About's OK button** was Windows' classic one under 7.css's blue glow, and had no pressed state. In the recording (pictures 3018-3027) it has no glow
  and is 71 pixels wide (ours had become 75); pressed, its edges are flat and its text is a pixel right and down.
- Tests: `menustyle.js` compares the menu and the windows on a bare page with pages that have hostile rules, inherited styles, a transformed and blurred
  body and a strict policy; `menuwin.js` presses the button.

## Session 95: garbled VP6, sound that stops, Windows' ding

- **Garbled VP6 video** (Newgrounds 500616). `Copy12x12_C` came from the arm64 slice, whose rows are 16 bytes apart; the armv7 predictor and loop filter
  around it use 12, so blocks with fractional motion across an old block edge were sheared. It is now in `airwasm/plat/codec.c`.
  `tools/tests/vp6cmp.js` compares the decoder alone with FFmpeg: that movie's 119 frames, and 73 with their masks, are identical.
- **Sound in a hidden tab.** The movie, and so its sound, was driven by animation frames, which a hidden tab does not get: 3.3 of 8 s were lost.
  After 60 ms without one, the sound's own `onended` events run the timers and the sound, and after 100 ms a whole frame (about 10 a second); a 500 ms
  interval does it for silent movies.
- **Sound that the browser blocks.** The context stayed suspended when it was made after the page loaded and the click came later (Sploder's own "Click to play").
  Now any press, key or return to the page resumes it, and it is tried again every 250 ms once the page has had a gesture (also in another frame).
  Until then the page's clock stands in for the context's, so the sound goes on unheard and the movie does not wait. The same if a "running" context's clock stands still for 500 ms.
- `tools/tests/soundtest.js` tests this in Chromium and in a real Firefox (which needs a sound device; a PulseAudio null sink will do).
- **About's sound.** Adobe's projector imports no `MessageBeep` or `PlaySound` and About is a plain `DialogBoxParamW`, so opening and closing are silent. The one
  sound is Windows' Default Beep for a click on the window that the dialog blocks: `Windows Ding.wav` of Windows 7's default scheme, from its start for each click.
  The user's recording has a silent sound track, so this is from the imports and Windows' rules, not heard. The file is Microsoft's: `reflashed/build/windows-ding.sh` fetches it
  (hash checked), it is not committed, and without it there is no sound.
- capturetest's 8 kHz check measured from 500 ms after the request; with a real sound device the microphone starts later, so it waits for the first samples.

## Session 96: which browsers run it, and a drag that leaves the player

- **Tested** with the released site (`tools/tests/browsers.js`: 41 API checks, Stage3D, a tone, Sorenson and H.264 video, About, the menu):
  Chromium 90 and 94 fail (no wasm exceptions; 90 no SIMD either), 95, 97, 102, 109, 111, 112 and 159 pass. Firefox 99 fails (no exceptions), 100, 113, 115, 120, 121
  and 140 pass; 88 and 89 did not start here. WebKit (Playwright's Linux builds, not Safari itself): 15.4 and 16.0 fail (no SIMD); 17.4, 18.0, 18.2, 26 and a later one run.
  The 16.4 build ran the wasm but had no WebGL2 here, so Safari 16.4 is from its engine's features, not seen.
- **WebKit crashes in its own compiler.** Builds 2083 (18.0), 2123 (18.2) and 2215 lost the page now and then with the tail-call player (3 of 5, 2 of 7, 2 of 2 runs), always at the
  same place in JavaScriptCore. The build without tail calls: none of 4, 2 of 10 (and one failed start), none of 3. With `JSC_useOMGJIT=0` 18.2 had no crash in 6 runs, so it is its
  optimising compiler. 2248 ran both builds without one (2 runs each). Safari therefore always gets `reflashed_nt.wasm`; 18.2 may still crash.
- **Firefox 100** has no `new CSSStyleSheet()`: the menu and the dialogs did not load. They fall back to a `<style>` in each shadow tree.
- **Too old a browser** is told so in words ("Reflashed needs a newer browser: ..."), not with the compiler's error.
- Firefox warns that wasm's `try` is deprecated. It is harmless; `try_table` would need Chrome 137, Firefox 131, Safari 18.4. Binaryen 134 converts the player
  (`wasm-opt --translate-to-exnref --emit-exnref`, 8 s, the result validates); the JIT's own `try` (wasmback.cpp) would have to change too.
- **The mouse leaves.** Nothing told the movie: no `Event.MOUSE_LEAVE`, `mouseOut` or `onRollOut`, and hover states stayed. It is `View::CancelCapture(true)` (reflashed_mouse type 8),
  sent once on leaving, also in the middle of a drag, as Adobe's Flash Player 32 does (then an AS2 button gets `onReleaseOutside` at once). Not for a lifted finger.
  `dragtest.js` compares every event of a drag with that player's trace: AS2 is identical; in AS3 one `mouseMove` names the stage where Flash names the root, when the
  dragged object arrives under the pointer in that same move.
- A dragged object waits at the edge while the pointer is outside, and after a release outside `startDrag` goes on when the pointer comes back, if the movie stops it only in a
  button's own mouseUp. sploder.net's 3D creator does that; the same drag in Adobe's player gives the same pictures.

## Session 97: the extension in Chrome 95 to 111, smaller downloads

- **Two Chrome packages.** Chrome 95 and 97 refuse a manifest with `'wasm-unsafe-eval'`, and a version 3 extension can't run wasm without it, so `chrome95` has a version 2 manifest
  and `oldchrome.js` stands in for `chrome.scripting`, `storage.session` and the promises. 95, 97, 102 and 111 pass all 18 checks of `oldchrome.js` in tools/tests/extension.
  The page's own scripts are asked for by a synchronous request before the page's first script, so sites that look for Flash find it.
- **Two Firefox packages.** One held both builds of the player (11.2 MB); now each holds one (6.9 MB).
- **Smaller player, same speed**: 14.33 -> 13.76 MB, with brotli 3.05 -> 3.01 MB. Only code that never ran went: H.264 of 12 and 14 bits, FFmpeg's transforms for
  doubles and integers (AAC asks for floats), and names and producers in the wasm. Nothing is compiled for size (`-Os`).
- **What Flash does with those streams** (an 8-bit clip with its SPS relabelled, in Adobe's Flash Player 32): 9 and 10 bits in High 10 play; profile 244 shows nothing at any depth,
  8 bits 4:2:0 included. Ours showed 244; now it does not. (12 bits in High 10, which the standard does not have, is solid green there and black here.)
- Checked old against new: six AAC and MP3 clips sample for sample, twelve clips and movies pixel for pixel. Busy time a picture: 720p H.264 12.1 -> 11.7 ms, Stick RPG 4.7 -> 4.3 ms,
  compiling 65 -> 60 ms: the same within the noise.
- **The site** has `.br` copies of scripts and fonts (reflashed.js 45 -> 14 KB, a font 411 -> 169 KB), and `serve.py` answers a returning visitor with 304 instead of the player again.
- Not done: Binaryen 134 (0.1% more for four times the build time), fonts without their unused tables (the Liberation licence asks for another name then).

## Session 98: blending in older Firefox, everything Ruffle's API offers

- **White shapes where a blend mode should be, only in Firefox 128 and older.** Their optimising wasm compiler swaps the two sides of `v128.bitselect` when the mask is a constant made of whole
  lanes (fuzzed: 280 of 2,835 such forms wrong in 115, 122, 124 and 128, none in 140; the baseline compiler is right, so it began after a while). `withAlpha` in blendrgb.c, the one user, is a shuffle now:
  same pixels, same cost. The player's other 1,475 forms of shuffles and constant operands are right in 100, 115, 121 and 140. `release.sh` stops if such a bitselect comes back.
  To see it at once: `javascript.options.wasm_baselinejit=false`. Checked with the reported movie in Firefox 100, 115, 121, 128 and 140.
- **The extension on sites written for Ruffle.** ooooooooo.ooo keeps its movies in archives and answers `window.fetch` itself: the extension used its own fetch and got a 404. Movies are now asked for through the
  page's fetch when it has replaced it, with a `Request` as Ruffle does. The whole API of Ruffle 0.8 is there (`load` settles once the movie is on its way, `metadata` with every field,
  `traceObserver`, `onFSCommand`, `sources.extension`, ...) and where a page uses Ruffle the elements carry its names (`ruffle-player`, `ruffle-embed`, `ruffle-object`), with the attributes copied.
- Also as in Ruffle: a new `src`/`data`/`movie` loads another movie, an element taken out of the page stops, `.spl`, YouTube's `/v/` embeds and Flash inside `<video>`/`<audio>` are left to the browser.
- **Open**: a movie whose camera zoom needs filtered bitmaps of 320 MB each (vfxtest.swf) runs out of memory at frame ~244. Adobe's 32-bit Flash Player 32 does too, in the same scene.
  About 1 GB is needed there and 2 GB is the limit, so free memory in pieces is the likely reason (not confirmed).
  Firefox before 113 has no `DecompressionStream`: a compressed movie without a size of its own in the page is shown at 320x240.

## Session 99: the reduced context menu, movies from the computer, Ruffle's options

- **Which menu a right-click opens** now follows Flash Player 32 (`CorePlayer::DoContextMenu`, `FindCustomContextMenu`, `AddCustomMenuItemsAS2`; plat/page/ctxmenu.c). We never looked at `Stage.showMenu`,
  `stage.showDefaultContextMenu`, an ActionScript 1 or 2 `menu` (AIR has no code for it) or the main movie's own menu when nothing is under the mouse, so such movies got the full menu. The nearest object with a menu, up through its parents,
  then the main movie's (version 7: only when nothing is under the mouse). `showMenu = false` hides the built-in items and keeps the movie's.
- **No menu at all over an ActionScript 1 or 2 button**, or a clip with `onRelease`: AIR sends the event to the ActionScript 3 object under the mouse and these have none. It goes to the nearest parent that has one.
- **Captions** as Flash's: `&` marks a letter (`&&` is one), names that belong to the player are refused (Settings, Print, Zoom, ...), at least 2 characters, at most 100, at most 15 items, a separator can come first in the menu.
  `tools/tests/menus.js` has 50 right-clicks on 26 small movies; the items were compared by eye with the menus of Adobe's projector. Not there: `ContextMenu.link` and `clipboardMenu` (ActionScript 3).
- **"Open a file"**: SonicSpindrift.swf asks where it runs and stops when it is neither its site nor a local file. It had the page's address; now `file:///<name>` and the sandbox `localTrusted`,
  as in Adobe's projector (plat/system/sandbox.c). The extension still refuses such a movie files of the computer and the local network (policy.js).
- **A tiny movie on Newgrounds** (Super Mario 63): its page asks Ruffle for `forceScale`, which we dropped, so the movie's own `noScale` held. Flash has no such parameter: Adobe's plug-in would show it just as small.
- **The other half of it: the page's size.** Newgrounds adds the player, calls `load()` and sets width and height after that. We had written a placeholder size on the element and, when the header came, the movie's own size over the page's.
  Our size is a `:host` rule now, which anything the page says beats, at any time (test `latesize`). With Newgrounds' own loader page, AS2 movies that set `noScale`, `exactFit` or `align` look as in Ruffle.
- **Ruffle's other options**, from its 0.8 sources: `letterbox`, `frameRate`, `playerVersion`, `maxExecutionDuration`, `scrollingBehavior`, `gamepadButtonMapping`, `urlRewriteRules` with exact addresses, `fontSources`, `defaultFonts`,
  `backgroundExecutionMode`, `fullScreenAspectRatio`, defaults in `loadedConfig`, and keys that a page makes itself (on-screen buttons). The new ones are options of our own player too (docs/API.md).
  Without a meaning here: `preferredRenderer`, `deviceFontRenderer`, `logLevel`, `publicPath`, `warnOnUnsupportedContent`, `unmuteOverlay`, `compatibilityRules`, `playerRuntime`. `window.RufflePlayer` is the extension's: a site that hosts Reflashed itself uses docs/API.md.
- **No loading screen** (`showLoading: false`, Ruffle's `splashScreen: false`, "Loading screen" in the extension's settings) left a black box. As in Ruffle there is nothing now, the page shows through until the first frame; a click-to-play button
  and errors still show. The About box has the credits in place of the "Compatible with" line, above Adobe's text, and a link to reflashed.pages.dev (a new tab).
- Open: twice in one day the test Chromium itself crashed (a segfault at the same place, reading past the end of a stack) during a corpus run, `loader_img` the one time it was named. Not seen again in 160 runs of that movie and 6 whole corpora.
- **shooter.php** (sploder.net): the obstacle's flash and the X laser compared with Adobe's projector. Both flash the same pictures; with X held for 25 seconds the ray flickers alike and the strength drains alike. No difference found, nothing changed.
- Not a bug: `getStackTrace()` is null for movies below SWF 18, as in the release Flash Player. The debug projector, our reference, always has one, and Haxe's own library fails without it.

## Session 100: the code made maintainable

No change in what the player does: up to the renaming at the end, the native side built to the same file, byte for byte, also
from scratch.

- **TypeScript.** Everything in the page is TypeScript modules now (`src/`), in strict mode, bundled by esbuild; so are the extension, the build scripts for the web part and
  the tests. What had grown to files of thousands of lines is split by subject.
- **Packages in place of our own code**: Playwright Test and Selenium for the tests, `ws` in the socket proxy, `fflate`, `fast-png` and `pngjs`, `smol-toml` for Ruffle's test
  descriptions, 7.css for the windows, `acorn` in the test movies' ActionScript compiler, node-media-server for the RTMP test. Prettier, clang-format and Ruff format the code;
  ESLint, Ruff, ShellCheck and clang-tidy look for mistakes in it (`npm run lint`), on GitHub too.
- **The native side** is in folders by subject (`build/`, `retarget/`, `fp35/`, `abc/`, `analysis/`, `plat/*/`), the scripts share `build/common.sh`, and names say what a thing does.
- **The test movies** are built by `npm run movies`: the Haxe ones say in their first line how, the ActionScript 1 and 2 ones are written by TypeScript (`tests/lib/swf`) instead of Python scripts.
- **Names**: `airwasm`, `air_player.wasm`, `window.AIRPlayer` and the `air_*` and `airjit_*` functions of ours are `reflashed`,
  `reflashed.wasm`, `ReflashedEngine`, `reflashed_*` and `reflashed_jit_*`. `air` is left where Adobe's AIR is meant: `air_orig_*` are
  AIR's own functions that ours replace, `air-names.h` its mangled names.
- **A bug found on the way**: the options `fetch`, `scriptStuck`, `scriptSeconds` and `compile` were read but had stopped reaching the player some sessions ago. They work again and have tests.
- **Test Chromium crashes** now and then (Session 99), always at the same instruction. By its machine code that is Chromium's own stack walker for sampled allocations
  (`base::debug::TraceStackFramePointers`: it gives up at frames over 100,000 bytes), which runs past the end of a stack that V8 made for JSPI. Every movie is on one in its first 60 frames, in case
  its first code starts a Worker (`TRIAL_FRAMES`). The tests' `--stack-size` flag had nothing to do with it (one crash in 377 runs without) and is gone. Playwright repeats a failed test once and calls it flaky;
  look closer only if the same test does it again.
- **The userscript** (`userscript/`) is the extension's page code with another answering side. Its page part is called with the page's window as `window`, `self` and `globalThis`, since managers give scripts
  one of their own; Greasemonkey's scripts are in another world, so there it goes in as text. Files come from the site and not as `@resource`, which Violentmonkey would copy into every page.
  In Firefox, Violentmonkey 2.50 and Greasemonkey 4.14 pass all the tests but the strict policy's page, where nothing showed (skipped there; not looked into). **Open, Tampermonkey 5.5.1:** a movie of another site
  brings up its question, and after "Always allow all domains" the test still timed out; the page with its own Ruffle timed out twice and played once. No manager was tried in Chromium.
- An error in the extension's frame for such pages left the player without a word; it shows now.
- `all.sh` fetches Flash Player 35 itself, from archive.org, and checks it; ActionScript 1 and 2 are always built.
- Traces recorded from Adobe's player no longer have Haxe's `Main.hx:<line>:` in front, so that sources can be reformatted.

Where things went, for the older sections:

| Before | Now |
|---|---|
| `airwasm/` | `reflashed/` |
| `airwasm/plat/<file>.c` | `reflashed/plat/<subject>/<file>.c` |
| `air_player.wasm`, `air_player_nt.wasm` | `reflashed.wasm`, `reflashed_nt.wasm` |
| `ff/airff.c`, `ff/airmp3.c`, `jit/airjit.cpp`, `web/airgl.js` | `ff/h264aac.c`, `ff/mp3.c`, `jit/jit.cpp`, `src/gl/gles.ts` |
| `tools/air/` | `reflashed/{retarget,fp35,abc,analysis}/` |
| `reflashed/player/{build,release,variant,build_ff}.sh` | `reflashed/build/{player,release,no-tail-calls,ffmpeg}.sh` |
| `tools/build_all.sh`, `tools/make_site.sh`, `tools/make_extension.sh` | `reflashed/build/all.sh`, `npm run build:site`, `npm run build:extension` |
| `reflashed/web/air*.js`, `web/*.js` | `src/` |
| `airtest.js`, `airfps.js` | `npm run play` |
| `aircorpus.js` | `tests/player/corpus.spec.ts` |
| `eltest.js` | `tests/element/` |
| `ruffle.js` | `npm run test:ruffle` |
| `keytest`, `pagetest`, `filetest`, `capturetest`, `settingstest`, `menus`, `soundtest`, `dragtest`, `startscreen`, ... | a file of that subject in `tests/{player,element,windows}/` |
| `fuzz.js`, `monkey.js` | `npm run fuzz:files`, `npm run fuzz:input` |
| `tools/tests/` | `tests/movies`, `tests/corpus`, `tests/adobe`, `tests/avm1` |
| `tools/mkhx.sh`, `tools/mkcorpus.sh` | `npm run movies` |
