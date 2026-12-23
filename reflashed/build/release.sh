#!/bin/bash
# Optimises the linked player for release: about a quarter smaller, without the names of its functions.
#   bash reflashed/build/release.sh [work folder, default $W]     -> <work folder>/pl/air_player.opt.wasm

W=${1:-$W}
source "$(dirname "$0")/common.sh"
player=$W/pl/air_player.wasm
optimised=$W/pl/air_player.opt.wasm

features=(--enable-simd --enable-bulk-memory --enable-exception-handling --enable-nontrapping-float-to-int
  --enable-sign-ext --enable-mutable-globals)
[ "$AIR_TAILCALL" = 0 ] || features+=(--enable-tail-call)
wasm-opt -O3 --strip-debug --strip-producers "${features[@]}" "$player" -o "$optimised"

# Firefox 100 to 121 (at least) swap the sides of a bitselect whose mask is a constant (docs/NOTES.md, Session 98):
# there must be none. In wasm-dis's text the mask is the third expression one deeper than the bitselect.
wasm-dis --all-features "$optimised" -o - | awk '
  /^ \(func / { name = $2 }
  { match($0, /^ */); depth = RLENGTH }
  operand[depth] && /^ *\(/ {
    if (operand[depth]++ == 3) {
      operand[depth] = 0
      if (/\(v128\.const/) { print "bitselect with a constant mask in function " name; found = 1 }
    }
  }
  /^ *\(v128\.bitselect/ { operand[depth + 1] = 1 }
  END { exit found }' || fail "use a shuffle there"

ls -l "$player" "$optimised"
