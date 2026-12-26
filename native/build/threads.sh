#!/bin/bash
# Builds the player with helper threads, which paint and filter bands of the picture (platform/threads/helpers.h), for
# pages that may share memory with their workers: those that are "cross-origin isolated".
# src/element/runtime.ts loads it there.
#   bash native/build/threads.sh [work folder, default $W]     -> <work folder>/threads/player/reflashed.opt.wasm

W=${1:-$W}
source "$(dirname "$0")/common.sh"
main=$W

# A work folder of its own for what differs; everything else is the first one's
variant=$W/threads
mkdir -p "$variant"/{objects,jit/bc,player}
for entry in "$W"/*; do
  name=$(basename "$entry")
  [[ $name = no-tail-calls || $name = threads || -e $variant/$name ]] || ln -s "$entry" "$variant/$name"
done

mapfile -t patched < <(awk '!/^#/ { print $1 }' "$RETARGET/threads.txt" | sort -u)

# link_objects <folder> <module>...: links to the first one's objects, but for those modules, which are built here
link_objects() {
  local folder=$1 object module
  shift
  for object in "$main/$folder"/*.o; do
    module=$(basename "$object" .o)
    [[ " $* " == *" $module "* || -e $variant/$folder/$module.o ]] || ln -sf "$object" "$variant/$folder/"
  done
  for object in "$variant/$folder"/*.o; do
    module=$(basename "$object" .o)
    # one that is gone there, or that has been patched since
    if [ ! -e "$object" ] || { [ -L "$object" ] && [[ " $* " == *" $module "* ]]; }; then
      rm "$object"
    fi
  done
}
link_objects objects "${patched[@]}"
link_objects jit wasm-backend

export AIR_THREADS=1
W=$variant
source "$(dirname "$0")/common.sh"

build_patched() { # <module>
  local bitcode=$W/bitcode/armv7/$1.bc
  if older "$W/objects/$1.o" "$bitcode" "$main/objects/$1.o" "$RETARGET"/{threads,ir-patches}.txt "$RETARGET/retarget.sh"; then
    retarget "$bitcode" "$W/objects"
  fi
}
each build_patched "${patched[@]}"

# A patch that no longer matches says nothing: the objects have to call what the patches name
grep -v '^#' "$RETARGET/threads.txt" | grep -oE '^[a-z]+ |@reflashed_[a-z_]+' | while read -r word; do
  case $word in
    @*) [[ $(llvm-nm-18 "$W/objects/$module.o")$'\n' == *" U ${word#@}"$'\n'* ]] || fail "threads.txt: $module does not call $word" ;;
    *) module=$word ;;
  esac
done
for script in jit player release; do
  bash "$NATIVE/build/$script.sh" "$W"
done
