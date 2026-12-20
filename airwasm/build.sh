#!/bin/bash
# build.sh <workdir>: link AIR's retargeted engine objects (<workdir>/wi/*.o) with the host and runtime.
# Env: AIR_EXCLUDE (modules replaced by rt/port.cpp), OUT (default <workdir>/air.wasm)
set -e
W=$1; D=$(cd "$(dirname "$0")" && pwd); T=$D/../tools/air
OUT=${OUT:-$W/air.wasm}; mkdir -p $W/host
EXCL=${AIR_EXCLUDE:-"MMgcPortMac MacPortUtils"}
$D/hcc.sh $D/host/host.cpp -emit-llvm -c -O2 -o $W/host/host.bc
AIRTOOLS=$T bash $T/retarget.sh $W/host/host.bc $W/host
[ -f $W/host/host.fail ] && { cat $W/host/host.log; exit 1; }
CF="--target=wasm32 -O2 -mbulk-memory -msimd128 -mexception-handling -mllvm -wasm-enable-sjlj -mnontrapping-fptoint -msign-ext -ffreestanding -fno-builtin-malloc -nostdlib"
clang $CF -c $D/rt/rt.c -o $W/host/rt.o
clang++ $CF -fno-exceptions -fno-rtti -c $D/rt/port.cpp -o $W/host/port.o
objs=""
for o in $W/wi/*.o; do b=$(basename $o .o); case " $EXCL " in *" $b "*) continue;; esac; objs="$objs $o"; done
wasm-ld -o $OUT --no-entry --export-dynamic --allow-undefined-file=$D/rt/imports.txt --growable-table \
  --export=air_init --export=air_run --export=air_alloc --export=__indirect_function_table \
  -z stack-size=$((4*1024*1024)) --initial-memory=$((64*1024*1024)) --max-memory=$((2048*1024*1024)) \
  $objs $W/host/host.o $W/host/rt.o $W/host/port.o 2> $W/link.log || { grep -c "undefined symbol" $W/link.log; head -40 $W/link.log; exit 1; }
ls -la $OUT
