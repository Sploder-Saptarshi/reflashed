# shellcheck shell=bash
# Shared by the build scripts, which source it after setting W, the work folder: everything downloaded or built is
# there.

set -eo pipefail

NATIVE=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
RETARGET=$NATIVE/retarget
W=$(cd "${W:?set W to the work folder, or give it as the argument}" && pwd)
export W

# The LLVM passes (retarget/passes), and avmplus with avmplus/air32.patch
export PASSES=${PASSES:-$W/passes}
export AVMPLUS=${AVMPLUS:-$(dirname "$W")/avmplus}

# Code that is written for the browser: straight to wasm32
WASM_FLAGS=(--target=wasm32 -O2 -mbulk-memory -msimd128 -msign-ext -mexception-handling -mllvm -wasm-enable-sjlj
  -ffreestanding -fno-builtin-malloc -nostdlib)

# reflashed_mt.wasm (build/threads.sh): helper threads on shared memory
THREADS=
if [ "$AIR_THREADS" = 1 ]; then
  THREADS=-DREFLASHED_THREADS
  WASM_FLAGS+=(-matomics "$THREADS")
fi

# Code that AIR's own C++ and Objective-C calls: with AIR's ABI, as bitcode that is then retargeted like AIR's
IOS_FLAGS=(-target armv7-apple-ios8.0.0 -mfloat-abi=soft -nostdinc -O2 -emit-llvm -c)

fail() {
  echo "$*" >&2
  exit 1
}

# older <file> <input>...: the file is missing, or older than one of the inputs
older() {
  local file=$1 input
  shift
  [ -f "$file" ] || return 0
  for input in "$@"; do
    [ "$input" -nt "$file" ] && return 0
  done
  return 1
}

# remove_stale_objects <folder> <source>...: the objects in the folder that are of none of the sources, which are gone
remove_stale_objects() {
  local folder=$1 object source names=' '
  shift
  for source in "$@"; do
    source=$(basename "$source")
    names+="${source%.*} "
  done
  for object in "$folder"/*.o; do
    [[ ! -f $object || $names == *" $(basename "$object" .o) "* ]] || rm "$object"
  done
}

# each <function> <item>...: calls the function for each item, as many at a time as there are processors
each() {
  local action=$1 item running=0 processors
  processors=$(nproc)
  shift
  for item in "$@"; do
    if ((running == processors)); then
      wait -n
      running=$((running - 1))
    fi
    "$action" "$item" &
    running=$((running + 1))
  done
  # one at a time: a plain "wait" forgets failures
  while ((running > 0)); do
    wait -n
    running=$((running - 1))
  done
}

# in_parallel <command>...: runs the command for each line of stdin, which takes the place of {}
in_parallel() {
  xargs -r -P"$(nproc)" -I{} "$@"
}

# retarget <module.bc> <folder>
retarget() {
  bash "$RETARGET/retarget.sh" "$@"
}

# The same for code that keeps no garbage-collected object in its variables
retarget_without_gc_spill() {
  NO_GC_SPILL=1 retarget "$@"
}

compile_wasm() { # <source> <object>
  clang "${WASM_FLAGS[@]}" -c "$1" -o "$2"
}

compile_objc() { # <source.m> <bitcode>: manual retain and release, as AIR was built
  clang "${IOS_FLAGS[@]}" -std=gnu11 -fobjc-runtime=ios-8.0 -fno-objc-arc \
    -fno-objc-convert-messages-to-runtime-calls -isystem "$(clang -print-resource-dir)/include" \
    -I"$NATIVE/apple" -Wno-objc-root-class -Wno-incomplete-implementation -Wno-deprecated-objc-isa-usage \
    -Wno-objc-missing-super-calls -Werror=objc-method-access "$1" -o "$2"
}

compile_ios_cpp() { # <source.cpp> <bitcode>
  clang++ "${IOS_FLAGS[@]}" -std=gnu++11 -fno-rtti -fno-exceptions -nostdinc++ \
    -isystem "$(clang -print-resource-dir)/include" "$1" -o "$2"
}

compile_avmplus() { # <source.cpp> <bitcode> [flags]: C++ that includes avmplus's headers
  local source=$1 bitcode=$2
  shift 2
  bash "$NATIVE/build/compile-avmplus.sh" "$source" -O2 -emit-llvm $THREADS -c -o "$bitcode" "$@"
}
