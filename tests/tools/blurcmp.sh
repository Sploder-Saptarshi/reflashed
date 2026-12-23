#!/bin/bash
# blurcmp.sh <workdir>: reflashed/plat/blur.c against AIR's own BoxBlurPass (both in the player's build of bmpfilters):
# random images (and single channels), sizes, radii, qualities and strides must give the same bytes; then the time of a 720x1280 blur in each.
# Needs <workdir>/wa/bmpfilters.o (tools/air/retarget.sh).
set -e
W=$1; D=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
CF="--target=wasm32 -O2 -mbulk-memory -msimd128 -mnontrapping-fptoint -msign-ext -ffreestanding -fno-builtin-malloc -nostdlib"
clang $CF -c "$D/reflashed/plat/blur.c" -o "$T/blur.o"
wasm-ld --no-entry --allow-undefined --export=air_orig_BoxBlurPass --export=_ZL11BoxBlurPassPhiS_ijjdi --export=air_orig_BoxBlurPassByte --export=_ZL15BoxBlurPassBytePhiS_ijjdi --export=air_blur_temp --export=air_blur_pass --export=__heap_base \
  --initial-memory=$((64*1024*1024)) "$T/blur.o" "$W/wa/bmpfilters.o" -o "$T/cmp.wasm"
node "$D/tools/tests/blurcmp.js" "$T/cmp.wasm"
