#!/bin/sh
# usage: build.sh <gen_dir> ; compiles chunks (parallel), runtime, shims and links flash.wasm
set -e
G=${1:?gen dir}; R=$(cd "$(dirname "$0")" && pwd)/runtime
for f in rt.h memofs.h hand_raster.c runtime.c libc_shim.c gtk_shim.c np_shim.c ppb_shim.c ppb_names.h cxx_pp.c gdk_draw.c cxx_shim.c alsa_shim.c sjlj.cpp; do cmp -s $R/$f $G/$f || cp $R/$f $G/$f; done
python3 $R/../tools/gen_stubs.py $G
python3 $R/../tools/got.py ${ELF:-/home/user/work/fp11/install_flash_player_linux_sa/flashplayer} $G/got.json
cd $G
CF="--target=wasm32 -${OPT:-O1} -fno-strict-aliasing -msimd128 -mtail-call -fno-delete-null-pointer-checks -w -I."   # -fno-strict-aliasing (Session 56): lifted code reads the same bytes as u32/u64/double; with type-based alias analysis clang reordered them
rm -f import_stubs.o; HAND=; [ -f hand.on ] && HAND=hand_raster.c   # tools/handpatch.py (Session 57 pilot, off by default)
ls chunk_*.c dispatch.c runtime.c $HAND import_stubs.c | while read f; do [ ! -f ${f%.c}.o ] || [ $f -nt ${f%.c}.o ] || [ rt.h -nt ${f%.c}.o ] && echo $f; done | xargs -P${JOBS:-$(nproc)} -I{} sh -c "clang $CF -c {} -o \$(echo {} | sed 's/\.c$/.o/')"
for s in libc_shim gtk_shim np_shim ppb_shim cxx_pp gdk_draw cxx_shim alsa_shim; do clang --target=wasm32-wasi -O1 -msimd128 -fno-delete-null-pointer-checks -w -I. -isystem /usr/include/wasm32-wasi -c $s.c -o $s.o; done
clang++ --target=wasm32-wasi -fwasm-exceptions -fno-rtti -O1 -w -c sjlj.cpp -o sjlj.o
if [ "${EXPORTS:-all}" = min ]; then
  EXP="--export-table --export=__wasm_call_ctors --export=__stack_pointer --export=call_ind"
  for n in eax ecx edx ebx esp ebp esi edi fs_base gs_base df rt_cov_at rt_cov_count rt_gtk_activate rt_gtk_expose rt_gtk_input rt_libc_init rt_np_fill_netscape rt_np_nreq rt_np_inval rt_wake_ms rt_np_req_clear rt_np_req_notify rt_np_req_url rt_np_set_wl rt_present rt_pump rt_ring rt_ring_n rt_stderr_ptr rt_stdin_ptr rt_stdout_ptr rt_thread_entry $EXTRA_EXPORTS; do EXP="$EXP --export-if-defined=$n"; done
else EXP="--export-all --export=__stack_pointer"; fi
# initial memory 127 MB (0x7f00000): wasi-libc malloc seeds its heap with [__heap_base, __heap_end = initial memory); above 0x8000000 lie the x86 image, GOT cells (0xd000000) and stacks (0xe800000), so the heap must end there. JS creates 256 MB and later sbrk growth lands above it.
wasm-ld --no-entry --growable-table $EXP --allow-undefined --import-memory=env,memory --initial-memory=${INITMEM:-133169152} \
  chunk_*.o dispatch.o runtime.o ${HAND%.c}${HAND:+.o} libc_shim.o gtk_shim.o np_shim.o ppb_shim.o cxx_pp.o gdk_draw.o cxx_shim.o alsa_shim.o sjlj.o import_stubs.o -L/usr/lib/wasm32-wasi -lc -lm \
  /usr/lib/llvm-18/lib/clang/18/lib/wasi/libclang_rt.builtins-wasm32.a -o flash.wasm
if [ -n "$RELEASE" ]; then llvm-strip --strip-all flash.wasm 2>/dev/null || llvm-strip --strip-debug flash.wasm; fi
ls -l flash.wasm
