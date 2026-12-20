#!/bin/bash
# build_fw.sh <outdir>: framework Objective-C (fw/*.m) -> armv7 bitcode -> wasm objects (retarget.sh), runtime -> objc.o
set -e
D=$(cd "$(dirname "$0")" && pwd); T=$D/../../tools/air; O=$1; mkdir -p $O
CF="--target=wasm32 -O2 -mbulk-memory -msimd128 -mexception-handling -mllvm -wasm-enable-sjlj -mnontrapping-fptoint -msign-ext -ffreestanding -fno-builtin-malloc -nostdlib"
clang $CF -c $D/objc.c -o $O/objc.o
for m in $D/fw/*.m ${EXTRA_M:-}; do
  b=$(basename $m .m)
  if [ ! -f $O/$b.o ] || [ $m -nt $O/$b.o ] || [ $D/fw/fw.h -nt $O/$b.o ]; then
    $D/occ.sh $m $O/$b.bc -I$D/fw
    NOGCSPILL=1 AIRTOOLS=$T bash $T/retarget.sh $O/$b.bc $O
    [ -f $O/$b.fail ] && { cat $O/$b.log; exit 1; }
  fi
done
ls $O/*.o | wc -l
