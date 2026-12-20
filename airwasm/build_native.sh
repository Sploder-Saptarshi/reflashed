#!/bin/bash
# build_native.sh <workdir>: i386 Linux static reference build from the same frozen AIR IR (<workdir>/ni/*.o,
# made with tools/air/retarget_native.sh) plus the same host and runtime. Output <workdir>/air_native.
set -e
W=$1; D=$(cd "$(dirname "$0")" && pwd); T=$D/../tools/air
mkdir -p $W/nhost
$D/hcc.sh $D/host/host.cpp -emit-llvm -c -O2 -o $W/nhost/host.bc
AIRTOOLS=$T bash $T/retarget_native.sh $W/nhost/host.bc $W/nhost
CF="--target=i686-linux-gnu -O2 -msse4.1 -mfpmath=sse -fno-math-errno -ffreestanding -fno-builtin-malloc -fno-stack-protector -nostdlib -fno-pic"
clang $CF -c $D/rt/rt.c -o $W/nhost/rt.o
clang $CF -c $D/rt/rt_native.c -o $W/nhost/rtn.o
clang++ $CF -fno-exceptions -fno-rtti -c $D/rt/port.cpp -o $W/nhost/port.o
objs=$(ls $W/ni/*.o | grep -v -E "/(MMgcPortMac|MacPortUtils)\.o$")
ld.lld -m elf_i386 -static -o $W/air_native $objs $W/nhost/host.o $W/nhost/rt.o $W/nhost/rtn.o $W/nhost/port.o
ls -la $W/air_native
