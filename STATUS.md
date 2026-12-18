# Status

Target #1: Flash Player 11.2.202.236 Linux i386 standalone (shockpkg `flash-player-11.2.202.236-linux-i386-sa`).

Working
- Lifter covers all 297 mnemonics in .text except 8 rare ones (enter/in/out/aam/sti, a few segment-reg moves).
- 26,785 functions lifted to C, compiled to a 50 MB wasm32 module (SIMD128) that V8 accepts.
- Node host loads the ELF image and runs `_start` -> constructors -> `main`; libc is backed by wasi-libc plus cdecl shims
  (`runtime/libc_shim.c`), GLib basics in `runtime/gtk_shim.c`, GUI imports are traced no-ops.
- Currently stops at `__xstat64` (file access shims next), after X11 init calls.
- Debug aid: `gen.py --trace` records basic-block ring buffer to find spin loops.

Not done (the real remaining work)
- Shims for the 708 imports (GTK 143, GDK 82, GLib, pthread, NSS, X11, FreeType...). Plan: stub GTK/GDK to a canvas
  backend; X11 drawing via an offscreen buffer blitted to a WebGL texture (GPU path).
- Correctness testing of the lifter (planned: differential tests against unicorn).
- Speed: registers are globals; plan is wasm locals + register-passing signatures, wasm-opt -O3.
- Other Flash versions/platforms (only this one binary has been attempted).


## Update: startup, arg parsing and GTK loop

- The player (FP 11.2.202.236 linux-i386) now runs its whole startup under wasm: C++ init, `main`, argument parsing, creation of the window/menu object graph (fake GTK objects) and a minimal `gtk_main` that fires realize/map/configure/expose signals and runs g_timeout/g_idle sources.
- WASI preopen registration fixed: `stat()` of the .swf now succeeds, so "Invalid SWF file name" is gone.
- `pthread_create` runs the thread function synchronously (cooperative approximation).
- NOT working yet: the movie is never actually loaded or rendered. After the expose handler validates the file name, the open-file path (`0x84e0d10` family) does not reach a file `open`. Next: trace why (likely a missing player-object field / X window state), then real X11 drawing -> canvas, WebGL (glX via dlopen shim) and performance work.
- Debug aids: `RT_DBG=1` (stat/path logging), `RT_RING=1` (function-entry ring, needs a `--trace-funcs` build).

## Update 2: threads and main loop

- Threads: `pthread_create` runs each thread on its own x86 stack. When a thread would block (cond wait, sleep) the shim traps and the host (`host_try` in `run.js`) catches the trap and restores `__stack_pointer`. Threads are restarted from their entry point when the main thread blocks or sits in the GTK loop. Flash's worker loops keep state in memory, so restarting resumes at the loop head. 6 worker threads start and run.
- `gtk_main` loop: fires only the main window's signals (realize/map/configure/expose/focus), also calls the GDK raw-event filter, then runs sources and threads for up to 30 s. It now idles instead of quitting at once.
- Still missing: the player never opens the SWF. After argument parsing it validates the path, builds the window and enters `gtk_main`, and then does nothing. No `open` of the SWF, no draw calls (gdk_draw/cairo/XPutImage).
- Findings for the next session: main at `0x84da0a0..0x84da4a0` runs the arg loop, creates the window with `0x84e3090`, then calls `0x84e05e0` (set title) and `gtk_main`. The load trigger is not in these paths. It may be a window or X event the shim does not generate, or state that a stubbed GTK/GDK call returns wrongly. Ghidra on the binary is the next step.
- Build variants: `/home/user/work/gen11` (normal) and `gen11t` (`--trace-funcs`, 64K-entry ring). `RT_RING=1` writes `/tmp/ring.txt`.

## Update: target switched to Flash Player 32.0.0.142 (Linux i386 NPAPI)

FP 11.2 was too old. FP 25+ standalone on Linux exists only as x86-64, so the 32-bit toolchain
targets the i386 NPAPI plugin `libflashplayer.so` (32.0.0.142, the last release) instead.

* `tools/rebase.py` rebases the PIC shared object to 0x8000000, pre-applies all relocations
  (RELATIVE, R_386_32, text PC32 against undefined symbols -> fake import addresses) and writes a
  sidecar `.json` (import name -> fake address, exports, init/init_array). The rest of the toolchain
  then treats it like a fixed-address executable.
* `tools/simd.py` gained the scalar SSE/SSE2 float set (FP32 is built with SSE math), compares, cvt*, movmsk.
* `runtime/np_shim.c` is the browser side (NPN_* table at fake addresses 0xf1000000+16k).
* `host/run.js` plugin mode: runs constructors, NP_Initialize, NPP_New, NPP_SetWindow, streams the SWF in.
* Status: lifts 43k functions; the full compile is ~90 min. Nothing has executed yet.
