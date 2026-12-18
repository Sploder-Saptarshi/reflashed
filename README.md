# flash-wasm-recomp

Static recompilation of Adobe Flash Player (x86-32 binaries from shockpkg/packages) to WebAssembly.

- `tools/lifter.py`, `tools/simd.py`: x86 -> C lifter (integer, x87, MMX/SSE)
- `tools/gen.py`: function discovery and chunked C emission
- `runtime/rt.h`: CPU state, lazy flags, SIMD and FPU helpers

## Extra entry points
`tools/extra_entries.txt` lists indirect-call targets found at run time (call_ind_miss). `gen.py` reads it as extra seeds on a full generation, and `gen.py --add ADDR` (used by `tools/iter.sh`) appends to it, so a regeneration reproduces the on-demand lifted set. Commit changes to it.
