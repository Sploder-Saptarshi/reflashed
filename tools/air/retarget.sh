#!/bin/bash
# retarget.sh <in.bc> <outdir> : armv7 iOS bitcode -> wasm32 object; writes <b>.o or <b>.fail
in=$1; out=$2; b=$(basename "$in" .bc); T=${AIRTOOLS:-$(dirname "$0")}
opt-18 -load-pass-plugin=$T/FreezeLayout.so -passes='freeze-layout,lowerinvoke,simplifycfg' "$in" -S -o "$out/$b.f.ll" 2>"$out/$b.log" || { echo opt > "$out/$b.fail"; exit; }
sed -i -E 's/^target triple = .*/target triple = "wasm32-unknown-unknown"/; /^target datalayout/d; s/"target-(cpu|features)"="[^"]*"//g; s/"frame-pointer"="[^"]*"//g; s/\bssp(strong|req)?\b//g' "$out/$b.f.ll"
llc-18 -O2 -mattr=+simd128,+bulk-memory,+tail-call -enable-emscripten-sjlj -filetype=obj "$out/$b.f.ll" -o "$out/$b.o" 2>>"$out/$b.log" || { echo llc > "$out/$b.fail"; }
grep -v 'not a recognized feature' "$out/$b.log" > "$out/$b.log2"; mv "$out/$b.log2" "$out/$b.log"; rm -f "$out/$b.f.ll"
