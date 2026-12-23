#!/bin/bash
# Builds the player without tail calls (return_call), for browsers that have SIMD and wasm exceptions but not those:
# Chrome 95-111, Firefox 100-120 and Safari (docs/NOTES.md, Session 96). It is 6 to 10% slower in the render benchmark;
# src/element/runtime.ts loads it when it is needed.
#   bash reflashed/build/no-tail-calls.sh [work folder, default $W]     -> <work folder>/v_nt/pl/air_player.opt.wasm

W=${1:-$W}
source "$(dirname "$0")/common.sh"
export AIR_TAILCALL=0

# A work folder of its own for the objects; everything else is the first one's
variant=$W/v_nt
mkdir -p "$variant"/{wa,wj,pl}
for entry in "$W"/*; do
  name=$(basename "$entry")
  [ "$name" = v_nt ] || [ -e "$variant/$name" ] || ln -s "$entry" "$variant/$name"
done

bash "$RETARGET/all-modules.sh" "$variant"
for script in jit player release; do
  bash "$NATIVE/build/$script.sh" "$variant"
done
