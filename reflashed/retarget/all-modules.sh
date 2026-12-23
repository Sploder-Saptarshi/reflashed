#!/bin/bash
# Retargets those of AIR's modules (<work folder>/bc7) that have no current object: all of them take about 10 minutes
# on four cores.
#   bash reflashed/retarget/all-modules.sh <work folder> [<folder for the objects, default <work folder>/wa>]

W=$1
source "$(dirname "$0")/../build/common.sh"
objects=${2:-$W/wa}
mkdir -p "$objects"

shared=("$RETARGET"/{retarget.sh,wasm32.sed,assembly-only.txt,no-spill.txt} "$RETARGET"/*.py
  "$PASSES"/{FreezeLayout,AsmFix,ObjcLower,GcSpill,ThreadCoro}.so)
lists=("$RETARGET"/{ir-patches,weak-symbols}.txt)
listed=" $(awk '!/^#/ { print $1 }' "${lists[@]}" | sort -u | tr '\n' ' ') "

outdated() {
  local bitcode module inputs
  for bitcode in "$W"/bc7/*.bc; do
    module=$(basename "$bitcode" .bc)
    inputs=("$bitcode" "${shared[@]}")
    [[ $listed != *" $module "* ]] || inputs+=("${lists[@]}")
    if [ -f "$objects/$module.fail" ] || older "$objects/$module.o" "${inputs[@]}"; then
      echo "$bitcode"
    fi
  done
}
outdated | in_parallel bash "$RETARGET/retarget.sh" {} "$objects"

# The player does without SQLite, which wasm32 has no way to compile
failed=$(find "$objects" -name '*.fail' ! -name sqlite3_all.fail)
[ -z "$failed" ] || fail "modules that failed: $failed"
[ "$(ls "$objects"/*.o | wc -l)" = $(($(ls "$W"/bc7/*.bc | wc -l) - 1)) ] || fail "objects are missing"
