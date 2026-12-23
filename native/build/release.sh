#!/bin/bash
# Optimises the linked player for release: about a quarter smaller, without the names of its functions.
#   bash native/build/release.sh [work folder, default $W]     -> <work folder>/player/reflashed.opt.wasm

W=${1:-$W}
source "$(dirname "$0")/common.sh"
player=$W/player/reflashed.wasm
optimised=$W/player/reflashed.opt.wasm

if ! older "$optimised" "$player" "$0"; then
  echo "$optimised is up to date"
  exit
fi

features=(--enable-simd --enable-bulk-memory --enable-exception-handling --enable-nontrapping-float-to-int
  --enable-sign-ext --enable-mutable-globals)
[ "$AIR_TAILCALL" = 0 ] || features+=(--enable-tail-call)
# Without the limit, functions with a single caller go into it whatever their size. Each level of a recursion (nested objects
# in a ByteArray) then takes so much stack in code that the browser has not optimised yet that it overflows.
wasm-opt -O3 --one-caller-inline-max-function-size 150 --strip-debug --strip-producers "${features[@]}" "$player" -o "$optimised.new"

# Firefox 100 to 121 (at least) swap the sides of a bitselect whose mask is a constant:
# there must be none. In wasm-dis's text the mask is the third expression one deeper than the bitselect.
wasm-dis --all-features "$optimised.new" -o - | awk '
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
mv "$optimised.new" "$optimised"

ls -l "$player" "$optimised"
