# flash-wasm-recomp

Static recompilation of Adobe Flash Player (x86-32 binaries from shockpkg/packages) to WebAssembly.

- `tools/lifter.py`, `tools/simd.py`: x86 -> C lifter (integer, x87, MMX/SSE)
- `tools/gen.py`: function discovery and chunked C emission
- `runtime/rt.h`: CPU state, lazy flags, SIMD and FPU helpers
