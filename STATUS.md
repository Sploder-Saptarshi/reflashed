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
