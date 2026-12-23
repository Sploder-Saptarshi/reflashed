#!/bin/bash
# Retargets those of AIR's modules (<work folder>/bc7) that have no current object: a minute or two for all
# of them, on four cores.
#   bash reflashed/retarget/all-modules.sh <work folder> [<folder for the objects, default <work folder>/wa>]

W=$1
source "$(dirname "$0")/../build/common.sh"
objects=${2:-$W/wa}
mkdir -p "$objects"

shared=("$RETARGET"/{retarget.sh,wasm32.sed,assembly-only.txt,no-spill.txt} "$RETARGET"/*.py
  "$PASSES"/{FreezeLayout,AsmFix,ObjcLower,GcSpill,ThreadCoro}.so)
lists=("$RETARGET"/{ir-patches,weak-symbols}.txt)
listed=" $(awk '!/^#/ { print $1 }' "${lists[@]}" | sort -u | tr '\n' ' ') "

# The player does without SQLite, and llc crashes on it
unused=sqlite3_all

outdated() {
  local bitcode module inputs
  for bitcode in "$W"/bc7/*.bc; do
    module=$(basename "$bitcode" .bc)
    [ "$module" != "$unused" ] || continue
    inputs=("$bitcode" "${shared[@]}")
    [[ $listed != *" $module "* ]] || inputs+=("${lists[@]}")
    if [ -f "$objects/$module.fail" ] || older "$objects/$module.o" "${inputs[@]}"; then
      echo "$bitcode"
    fi
  done
}
outdated | in_parallel bash "$RETARGET/retarget.sh" {} "$objects"

failed=$(find "$objects" -name '*.fail' ! -name "$unused.fail")
[ -z "$failed" ] || fail "modules that failed: $failed"
[ "$(ls "$objects"/*.o | wc -l)" = $(($(ls "$W"/bc7/*.bc | wc -l) - 1)) ] || fail "objects are missing"
