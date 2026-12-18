#!/bin/sh
# usage: build.sh <gen_dir> ; compiles chunks (parallel), runtime, shims and links flash.wasm
set -e
G=${1:?gen dir}; R=$(cd "$(dirname "$0")" && pwd)/runtime
for f in rt.h runtime.c libc_shim.c gtk_shim.c np_shim.c gdk_draw.c cxx_shim.c sjlj.cpp; do cmp -s $R/$f $G/$f || cp $R/$f $G/$f; done
python3 $R/../tools/gen_stubs.py $G
python3 $R/../tools/got.py ${ELF:-/home/user/work/fp11/install_flash_player_linux_sa/flashplayer} $G/got.json
cd $G
CF="--target=wasm32 -${OPT:-O1} -msimd128 -fno-delete-null-pointer-checks -w -I."
rm -f import_stubs.o; ls chunk_*.c dispatch.c runtime.c import_stubs.c | while read f; do [ ! -f ${f%.c}.o ] || [ $f -nt ${f%.c}.o ] || [ rt.h -nt ${f%.c}.o ] && echo $f; done | xargs -P${JOBS:-$(nproc)} -I{} sh -c "clang $CF -c {} -o \$(echo {} | sed 's/\.c$/.o/')"
for s in libc_shim gtk_shim np_shim gdk_draw cxx_shim; do clang --target=wasm32-wasi -O1 -msimd128 -fno-delete-null-pointer-checks -w -I. -isystem /usr/include/wasm32-wasi -c $s.c -o $s.o; done
clang++ --target=wasm32-wasi -fwasm-exceptions -fno-rtti -O1 -w -c sjlj.cpp -o sjlj.o
wasm-ld --no-entry --export-all --export=__stack_pointer --allow-undefined --import-memory=env,memory --initial-memory=268435456 \
  chunk_*.o dispatch.o runtime.o libc_shim.o gtk_shim.o np_shim.o gdk_draw.o cxx_shim.o sjlj.o import_stubs.o -L/usr/lib/wasm32-wasi -lc -lm \
  /usr/lib/llvm-18/lib/clang/18/lib/wasi/libclang_rt.builtins-wasm32.a -o flash.wasm
ls -l flash.wasm
