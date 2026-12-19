#!/bin/sh
# usage: link_threads.sh [gen_dir=/home/user/work/gen_ppt]  -- relinks the EXISTING objects (compiled without atomics) with a shared memory (no JSPI variant, NOTES Session 29).
# --no-check-features: the objects lack the 'atomics'/'bulk-memory' target-feature markers; wasm-ld then still emits passive data segments + __wasm_init_memory.
set -e
G=${1:-/home/user/work/gen_ppt}; cd $G
wasm-ld --no-entry --growable-table --export-all --export=__stack_pointer --allow-undefined --shared-memory --no-check-features --import-memory=env,memory --initial-memory=${INITMEM:-133169152} --max-memory=${MAXMEM:-1073741824} \
  chunk_*.o dispatch.o runtime.o libc_shim.o gtk_shim.o np_shim.o ppb_shim.o cxx_pp.o gdk_draw.o cxx_shim.o alsa_shim.o sjlj.o import_stubs.o -L/usr/lib/wasm32-wasi -lc -lm \
  /usr/lib/llvm-18/lib/clang/18/lib/wasi/libclang_rt.builtins-wasm32.a -o flash.wasm
ls -l flash.wasm
