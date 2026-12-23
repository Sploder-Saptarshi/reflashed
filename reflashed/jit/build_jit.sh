#!/bin/bash
# build_jit.sh <workdir>: compile the JIT front end (avmplus CodegenLIR, its verifier, nanojit's LIR
# library) and our glue/back end against AIR's layouts, prepare them to sit beside AIR's modules
# (tools/air/jitprep.py) and retarget them to wasm objects in <workdir>/wj.
set -e
W=$1; D=$(cd "$(dirname "$0")/.." && pwd); T=$D/../tools/air; A=${AVMPLUS:-/home/user/airsrc/avmplus}
mkdir -p $W/wj/bc
# what AIR defines: every retargeted module
[ -f $W/wj/airdefs.txt ] || for f in $W/wa/*.o; do llvm-nm-18 --defined-only $f 2>/dev/null; done | awk '{print $2, $3}' | sort -u > $W/wj/airdefs.txt
SRCS=${JIT_SRCS:-"$A/core/CodegenLIR.cpp $A/core/LirHelper.cpp $A/core/InvokerCompiler.cpp $A/core/Verifier.cpp $A/core/FrameState.cpp $A/core/Coder.cpp
 $A/core/MethodEnv.cpp $A/nanojit/LIR.cpp $A/nanojit/Allocator.cpp $A/nanojit/Containers.cpp $A/nanojit/njconfig.cpp
 $A/nanojit/CodeAlloc.cpp $D/jit/airjit.cpp $D/jit/wasmback.cpp $D/jit/jitstubs.cpp $A/MMgc/GCGlobalNew.cpp $A/nanojit/Fragmento.cpp"}
# a header that changed since the last build changes every object
NEWEST_HEADER=$(ls -t $A/core/*.h $A/nanojit/*.h $A/MMgc/*.h $D/avmcfg/* $D/jit/*.h 2>/dev/null | head -1)
for s in $SRCS; do
  b=$(basename $s .cpp)
  if [ ! -f $W/wj/$b.o ] || [ $s -nt $W/wj/$b.o ] || [ $NEWEST_HEADER -nt $W/wj/$b.o ] || [ -n "$FORCE" ]; then
    FEAT=air-features-jit.h $D/hcc.sh $s -Xclang -fno-access-control -O2 -emit-llvm -c -o $W/wj/bc/$b.raw.bc
    python3 -I $T/jitprep.py $W/wj/bc/$b.raw.bc $W/wj/airdefs.txt $W/wj/bc/$b.bc
    rm -f $W/wj/$b.fail; AIRTOOLS=$T bash $T/retarget.sh $W/wj/bc/$b.bc $W/wj
    [ -f $W/wj/$b.fail ] && { echo "$b failed:"; cat $W/wj/$b.log; exit 1; }
  fi
done
ls $W/wj/*.o | wc -l
