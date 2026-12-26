#!/bin/bash
# Builds the ActionScript 3 JIT: avmplus's front end (CodegenLIR, its verifier, nanojit's LIR library) with our glue and
# WebAssembly back end (jit/), against AIR's layouts, as objects that link beside AIR's own modules.
#   bash native/build/jit.sh [work folder, default $W]     -> <work folder>/jit/*.o
# Rebuilds what changed.

W=${1:-$W}
source "$(dirname "$0")/common.sh"
out=$W/jit
mkdir -p "$out/bc"

# The symbols AIR defines
air_symbols=$out/airdefs.txt
if older "$air_symbols" "$W/objects"; then
  for object in "$W"/objects/*.o; do
    llvm-nm-18 --defined-only "$object" 2> /dev/null || true
  done | awk '{ print $2, $3 }' | sort -u > "$air_symbols"
fi

sources=("$AVMPLUS"/core/{CodegenLIR,LirHelper,InvokerCompiler,Verifier,FrameState,Coder,MethodEnv}.cpp
  "$AVMPLUS"/nanojit/{LIR,Allocator,Containers,njconfig,CodeAlloc,Fragmento}.cpp
  "$AVMPLUS/MMgc/GCGlobalNew.cpp"
  "$NATIVE"/jit/*.cpp)
shared=("$AVMPLUS"/{core,nanojit,MMgc}/*.h "$NATIVE"/jit/*.h "$NATIVE"/avmplus/config/* "$NATIVE/avmplus/air32.patch"
  "$RETARGET/prepare_jit.py" "$PASSES/GcSpill.so" "$NATIVE/build/jit.sh")

remove_stale_objects "$out" "${sources[@]}"

build() { # <source>
  local source=$1 name
  name=$(basename "$source" .cpp)
  if older "$out/$name.o" "$source" "${shared[@]}"; then
    FEATURES=air-features-jit.h compile_avmplus "$source" "$out/bc/$name.raw.bc" -Xclang -fno-access-control
    python3 -I "$RETARGET/prepare_jit.py" "$out/bc/$name.raw.bc" "$air_symbols" "$out/bc/$name.bc"
    retarget "$out/bc/$name.bc" "$out"
  fi
}
each build "${sources[@]}"
