#!/bin/bash
# Turns a module of armv7 iOS bitcode, AIR's or our own with its ABI, into a wasm32 object.
#   W=<work folder> bash native/retarget/retarget.sh <module.bc> <folder>
# Writes <folder>/<module>.o and <module>.log. When a step fails, it prints the log and there is no object.
#
# KEEP_IR=1        keeps the final IR, <module>.ll, as text
# NO_GC_SPILL=1    leaves GcSpill out, for code that holds nothing the garbage collector must see
# AIR_TAILCALL=0   no tail calls (return_call): see build/no-tail-calls.sh
# WITHOUT_TAIL_CALLS=<folder>   writes the object without tail calls too, there: only the last step differs
# AIR_THREADS=1    also changes what threads.txt says: see build/threads.sh
# AIR_TRACE=<re>   logs each call of the functions the expression matches (passes/TraceFn.cpp)

here=$(cd "$(dirname "$0")" && pwd)
passes=${PASSES:-${W:?set W to the work folder}/passes}
input=$1
module=$(basename "$input" .bc)
output=$2/$module
ir=$output.ll

rm -f "$output.o"
: > "$output.log"

give_up() { # <step>
  echo "$module: $1 failed: $(cat "$output.log")" >&2
  rm -f "$output.o"
  exit 1
}

# Runs a command that reads the IR and writes its new version to the file after it
change_ir() { # <step> <command>...
  local step=$1
  shift
  "$@" >> "$output.log" 2>&1 || give_up "$step"
  mv "$output.next.ll" "$ir" || give_up "$step"
}

# The NEON code AsmFix can lower runs as SIMD128. Functions whose assembly it has no port of come from the arm64 build
export AIR_NEON=1
export AIR_ASMONLY=$here/assembly-only.txt
arm64=$(dirname "$input")/../arm64
if [ -d "$arm64" ]; then # one of AIR's modules
  export AIR_A64=${AIR_A64:-$(cd "$arm64" && pwd)}
  export GCSPILL_SAFE=${GCSPILL_SAFE:-$W/gc-free.txt}
fi

# 1. Assembly, Objective-C messages, and the armv7 layout of structures, while this is still iOS code
opt-18 -load-pass-plugin="$passes/FreezeLayout.so" -load-pass-plugin="$passes/AsmFix.so" \
  -load-pass-plugin="$passes/ObjcLower.so" ${AIR_TRACE:+-load-pass-plugin="$passes/TraceFn.so"} \
  -passes="${AIR_TRACE:+trace-fn,}arm-asm-fix,objc-lower,freeze-layout,lowerinvoke,simplifycfg" \
  "$input" -S -o "$ir" 2>> "$output.log" || give_up opt

# 2. The module becomes wasm32's, and gets what is replaced or changed in it
sed -i -E -f "$here/wasm32.sed" "$ir"

# weak-symbols.txt: "<module> <start of the name>"
grep -E "^$module " "$here/weak-symbols.txt" | while read -r _ name; do
  sed -i -E "s/^define (dso_local )?([^@]*)@(${name}[^(]*)\(/define weak \2@\3(/
    s/^@(${name}[^ ]*) = (internal |private )?/@\1 = weak /" "$ir"
done

# ir-patches.txt: "<module> <sed expression>"
patches=("$here/ir-patches.txt")
[ "$AIR_THREADS" != 1 ] || patches+=("$here/threads.txt")
grep -hE "^$module " "${patches[@]}" | while read -r _ expression; do
  sed -i -E "$expression" "$ir"
done

case $module in
  Interpreter)
    change_ir interpreter python3 -I "$here/split_interpreter.py" "$ir" "$output.next.ll"
    change_ir interpreter opt-18 -passes=simplifycfg "$ir" -S -o "$output.next.ll"
    ;;
  edittext)
    change_ir text-selection python3 -I "$here/text_selection.py" "$ir" "$output.next.ll"
    ;;
  filestream | NetStream | AsyncAVDecoder | VP6Codec | FileReference | ShaderJobGlue | messagestream | microphone)
    # their background threads become coroutines, which LLVM splits below
    change_ir threads opt-18 -load-pass-plugin="$passes/ThreadCoro.so" -passes=thread-coro "$ir" -S \
      -o "$output.next.ll"
    ;;
esac

# 3. Apple optimised for armv7 and size. Again for wasm32 and speed: loops become SIMD128, inlining follows wasm's costs
sed -i -E '/^attributes #/ { s/ (optsize|minsize)\b//g; s/= \{ +\}/= { "air-none" }/ }' "$ir"
#    MMgc looks for pointers on the stack, which it cannot do in wasm's locals: GcSpill keeps them in memory across
#    calls
pipeline='default<O2>'
if [ -z "$NO_GC_SPILL" ]; then
  export GCSPILL_SKIP=$here/no-spill.txt
  pipeline+=,gc-spill
fi
# Bitcode, unless somebody wants to read it: printing and parsing text takes time
change_ir optimise opt-18 -load-pass-plugin="$passes/GcSpill.so" -passes="$pipeline" \
  -mtriple=wasm32-unknown-unknown -mattr=+simd128,+bulk-memory,+sign-ext \
  --data-layout="e-m:e-p:32:32-p10:8:8-p20:8:8-i64:64-n32:64-S128-ni:1:10:20" \
  "$ir" ${KEEP_IR:+-S} -o "$output.next.ll"

# 4. Machine code. setjmp and longjmp (avmplus's TRY and CATCH) use wasm's exceptions.
# No nontrapping-fptoint here: see wasm32.sed
features=+simd128,+bulk-memory,+exception-handling,+sign-ext
machine_code() { # <object> <features>
  llc-18 -O2 -mattr="$2" -exception-model=wasm -wasm-enable-sjlj -filetype=obj "$ir" -o "$1" 2>> "$output.log" ||
    give_up llc
}
if [ "$AIR_TAILCALL" = 0 ]; then
  machine_code "$output.o" $features
else
  machine_code "$output.o" $features,+tail-call
fi
[ -z "$WITHOUT_TAIL_CALLS" ] || machine_code "$WITHOUT_TAIL_CALLS/$module.o" $features

sed -i '/not a recognized feature/d' "$output.log"
[ -n "$KEEP_IR" ] || rm -f "$ir"
