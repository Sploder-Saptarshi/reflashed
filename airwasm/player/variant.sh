#!/bin/bash
# variant.sh <workdir> nt: the player without wasm tail calls (return_call), for Firefox 115-120 (115 is the ESR) and
# Safari 16.4-18.1, which have SIMD and wasm exceptions but not tail calls. web/flashwasm.js loads it when
# WebAssembly.validate says the browser has no tail calls. Costs about 6-10% on the render benchmark.
# Builds in <workdir>/v_nt: wa/ wj/ pl/ of its own, everything else linked to <workdir>'s.
# Output: <workdir>/v_nt/pl/air_player.opt.wasm (tools/make_site.sh: AIR_WASM_NT -> assets/air_player_nt.wasm).
set -e
W=$(cd "$1" && pwd); V=${2:-nt}; D=$(cd "$(dirname "$0")/.." && pwd); T=$D/../tools/air
[ "$V" = nt ] || { echo "unknown variant $V"; exit 1; }
export AIR_TAILCALL=0
VW=$W/v_$V; mkdir -p $VW/wa $VW/wj $VW/pl
for e in $W/*; do b=$(basename $e); case $b in wa|wj|pl|v_*) ;; *) [ -e $VW/$b ] || ln -s $e $VW/$b ;; esac; done
# AIR modules: retarget the ones that are older than their bitcode or missing (all of them the first time, ~3-10 min)
ls $W/bc7/*.bc | while read f; do b=$(basename $f .bc); [ -f $VW/wa/$b.o ] && [ $VW/wa/$b.o -nt $f ] && [ $VW/wa/$b.o -nt $T/retarget.sh ] || echo $f; done |
  GCSPILL_SAFE=$W/nogc_full.txt xargs -r -P$(nproc) -I{} bash $T/retarget.sh {} $VW/wa
bash $D/jit/build_jit.sh $VW
REARCHIVE=1 bash $D/player/build.sh $VW
bash $D/player/release.sh $VW
