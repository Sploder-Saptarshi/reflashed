#!/bin/bash
# rebuild_all.sh <workdir>: retarget every AIR module (wi/), the JIT modules (wj/) and link air.wasm and airj.wasm.
# Uses <workdir>/vmset_i.txt, <workdir>/bc7 and the GC-safety list <workdir>/nogc.txt (tools/air/gcgraph.py).
set -e
W=$1; D=$(cd "$(dirname "$0")" && pwd); T=$D/../tools/air
[ -f $W/nogc.txt ] || python3 -I $T/gcgraph.py $W/nogc.txt $W/ill
export GCSPILL_SAFE=$W/nogc.txt
mkdir -p $W/wi; rm -f $W/wi/*.o $W/wi/*.fail
cat $W/vmset_i.txt | xargs -P${JOBS:-4} -I{} bash $T/retarget.sh $W/bc7/{}.bc $W/wi
ls $W/wi/*.fail 2>/dev/null && { echo retarget failures; exit 1; }
FORCE=1 $D/jit/build_jit.sh $W | tail -1
$D/build.sh $W | tail -1
JIT=1 OUT=$W/airj.wasm $D/build.sh $W | tail -1
