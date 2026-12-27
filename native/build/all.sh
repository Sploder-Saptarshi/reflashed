#!/bin/bash
# Builds the whole player and the site from nothing: tools, AIR SDK, avmplus, FFmpeg's decoders, the retargeting, Flash
# Player 35's ActionScript 1 and 2, and the page's code. It downloads what it needs. Made for Ubuntu 24.04 (LLVM 18);
# four cores need 10 to 20 minutes.
#
#   bash native/build/all.sh [options]
#
#   --work <folder>      where everything downloaded or built goes (default ~/reflashed-build; about 6 GB)
#   --no-old-browsers    don't build the second player, for browsers without wasm tail calls (Chrome 95-111,
#                        Firefox 100-120, Safari)
#   --no-threads         don't build the player that paints with several threads, for pages that are cross-origin
#                        isolated
#   --no-site            stop at the player: don't build the page's code and the site
#   --no-apt             don't install packages
#
# Run it again to go on after a failure, or after a git pull: it redoes the steps whose sources changed. Finished steps
# are remembered in <folder>/finished; delete a step's file there to redo it.

set -eo pipefail
repository=$(cd "$(dirname "$0")/../.." && pwd)
build=$HOME/reflashed-build
old_browsers=1
threads=1
install_packages=1
build_site=1

usage() {
  sed -n '2,/^$/s/^# \{0,1\}//p' "$0"
  exit 1
}

while [ $# -gt 0 ]; do
  case $1 in
    --work) build=$2 && shift ;;
    --no-old-browsers) old_browsers= ;;
    --no-threads) threads= ;;
    --no-site) build_site= ;;
    --no-apt) install_packages= ;;
    *) usage ;;
  esac
  shift
done

mkdir -p "$build"/{work,finished,logs,flash-player-35}
build=$(cd "$build" && pwd)
fp35=$build/flash-player-35
finished=$build/finished

W=$build/work
source "$repository/native/build/common.sh"
TABLES=$NATIVE/avm1/tables

[[ $build$repository != *" "* ]] || fail "paths with spaces do not work here: $build $repository"
[[ $build/ != "$repository"/* ]] || fail "--work must be outside the repository"

say() {
  echo "[$(date +%H:%M:%S)] $*"
}

# run <function> <description>: its output goes to logs/<function>.txt
run() {
  local name=$1 description=$2 status
  say "$description"
  # Not "if ! (...)", which would switch set -e off inside the step
  set +e
  (
    set -eo pipefail
    "$name"
  ) > "$build/logs/$name.txt" 2>&1
  status=$?
  set -e
  if [ $status != 0 ]; then
    tail -n 15 "$build/logs/$name.txt"
    fail "FAILED: $description. The full log is $build/logs/$name.txt"
  fi
}

# step <function> <description> [<file>...]: the same, unless it finished before and none of the files changed since.
# A step that has to follow another one's changes names $finished/<that step>.
step() {
  local name=$1 description=$2
  shift 2
  if older "$finished/$name" "$@"; then
    run "$name" "$description"
    touch "$finished/$name"
  fi
}

packages() {
  local sudo=
  [ "$(id -u)" = 0 ] || sudo=sudo
  $sudo apt-get update
  $sudo apt-get install -y git curl unzip make g++ binaryen python3 python3-pip wasi-libc \
    clang clang-18 lld llvm-18 llvm-18-dev llvm-14 libclang-rt-18-dev-wasm32
  command -v npm || $sudo apt-get install -y nodejs npm
}

check_tools() {
  local tool missing=
  for tool in git curl unzip make clang clang++ wasm-ld opt-18 llc-18 llvm-config-18 llvm-lipo-18 llvm-dis-14 wasm-opt \
    node npm python3; do
    command -v $tool > /dev/null || missing+=" $tool"
  done
  [ -z "$missing" ] || fail "missing tools:$missing"
  [[ $(clang --version) == *"version 18"* ]] || fail "clang must be version 18, as the bitcode tools are"
}

# download <address> <file> <SHA-256>
download() {
  local attempt
  for attempt in 1 2 3 4 5 6; do
    echo "$3  $2" | sha256sum -c --status 2> /dev/null && return
    # -C - goes on where the last attempt stopped. HTTP/1.1, because Adobe's server has broken HTTP/2 streams half way,
    # which curl's --retry does not take for a reason to try again.
    if curl -fSL --http1.1 -C - -o "$2" "$1"; then
      echo "$3  $2" | sha256sum -c && return
      rm -f "$2" # all of it came and it is wrong: from the start next time
      return 1
    fi
    sleep $((attempt * 5))
  done
  echo "$3  $2" | sha256sum -c
}

air_sdk() {
  local archive=$build/AIRSDK_Compiler.zip
  download https://airdownload.adobe.com/air/win/download/32.0/AIRSDK_Compiler.zip "$archive" \
    0a1fc18ea9930e0d2e5931727012f64110b5630faa5d78f8572400cef5b8d28c
  unzip -q -o "$archive" lib/aot/lib/libRuntimeInterpreter.arm-air.a -d "$build/sdk"
}

avmplus() {
  [ -d "$AVMPLUS/.git" ] || git clone https://github.com/adobe/avmplus "$AVMPLUS"
  cd "$AVMPLUS"
  git checkout -q -f 858d034
  git clean -fdq
  git apply "$NATIVE/avmplus/air32.patch"
}

llvm_passes() {
  mkdir -p "$PASSES"
  export RETARGET
  # each is a file or a folder of files
  printf '%s\n' AsmFix FreezeLayout ObjcLower DeadFrame GcSpill ThreadCoro TraceFn LayoutDump FieldUse | in_parallel sh -c '
    clang++ -shared -fPIC -O1 $(llvm-config-18 --cxxflags) $(find "$RETARGET/passes" -path "*/{}*.cpp") \
      -o "$PASSES/{}.so"'
}

# The bitcode of AIR's armv7 and arm64 builds
air_bitcode() {
  local library=$build/sdk/lib/aot/lib/libRuntimeInterpreter.arm-air.a
  extract_bitcode "$library" armv7 "$W/bitcode/armv7"
  extract_bitcode "$library" arm64 "$W/bitcode/arm64"
  [ "$(ls "$W"/bitcode/armv7/*.bc | grep -vc '/vp6c.bc$')" = 1133 ]

  # The C code of VP6's decoder that the armv7 build has in assembly, as a module of its own. Not Copy12x12: arm64's
  # writes another layout than armv7 reads (platform/media/codec_routines.c has it).
  local parts
  parts=$(mktemp -d)
  llvm-extract-18 --func=_Z5IDct1PsS_S_ --func=_Z6IDct10PsS_S_ --func=_Z8IDctSlowPsS_S_ \
    "$W/bitcode/arm64/idctpart.bc" -o "$parts/idct.bc"
  llvm-extract-18 --func=_Z12ReconBlock_CPhPsS_j \
    "$W/bitcode/arm64/reconstruct-8B93F206F33747A0.bc" -o "$parts/reconstruct.bc"
  llvm-link-18 "$parts/idct.bc" "$parts/reconstruct.bc" -o "$W/bitcode/armv7/vp6c.bc"
}

extract_bitcode() { # <library> <architecture> <folder>
  local objects object
  objects=$(mktemp -d)
  mkdir -p "$3"
  llvm-lipo-18 "$1" -thin "$2" -output "$objects/library.a"
  (cd "$objects" && llvm-ar-18 x library.a)
  for object in "$objects"/*.o; do
    llvm-objcopy-18 --dump-section __LLVM,__bitcode="$3/$(basename "$object" .o).bc" "$object" ||
      echo "no bitcode in $object"
  done
  rm -r "${objects:?}"
}

ffmpeg() {
  [ -d "$build/ffmpeg/.git" ] || git clone -q --depth 1 -b n7.1.1 https://github.com/FFmpeg/FFmpeg "$build/ffmpeg"
  git -C "$build/ffmpeg" checkout -q -f n7.1.1
  bash "$NATIVE/build/ffmpeg.sh" "$build/ffmpeg" "$W"
}

# The functions that cannot lead to a garbage collection (gc-free.txt): GcSpill leaves the calls of them alone
gc_free_functions() {
  local ir names
  ir=$(mktemp -d "$build/gc-ir.XXXX")
  names=$(mktemp -d "$build/gc-names.XXXX")
  export AIR_NEON=1 AIR_ASMONLY=$RETARGET/assembly-only.txt AIR_A64=$W/bitcode/arm64
  ls "$W"/bitcode/armv7/*.bc | in_parallel bash -c '
    module=$(basename {} .bc)
    opt-18 -load-pass-plugin="$PASSES/FreezeLayout.so" -load-pass-plugin="$PASSES/AsmFix.so" \
      -load-pass-plugin="$PASSES/ObjcLower.so" \
      -passes=arm-asm-fix,objc-lower,freeze-layout,lowerinvoke,simplifycfg {} -o "$0/$module.bc" 2> /dev/null ||
      { echo "opt failed: $module"; exit 1; }
    llvm-nm-18 "$0/$module.bc" > "$1/$module.txt" 2> /dev/null || true' "$ir" "$names"

  # Of the functions outside AIR, those that may call back into it count as collecting: Apple's frameworks, the C++ and
  # Objective-C runtimes, callbacks and threads. Plain libc, libm and data helpers do not.
  local callers='^(_ZN|_ZTh|_ZTv|_ZSt|__cxa_|__gxx|objc_|_objc|OBJC|dispatch_|_dispatch|_Block'
  callers+='|Audio|AV|UI|NS|SSL|SC[A-Z]|Sec|CV|CM)'
  callers+='|^(CFRunLoop|CFRelease|CFDictionaryApply|CFReadStream|CFWriteStream|CFStream|CFNotification|CFHTTP'
  callers+='|CGDataProvider|CGPDF)'
  callers+='|^(qsort|bsearch|atexit|exit|abort|raise|signal|sem_wait|sched_yield|setjmp|_setjmp|longjmp|_longjmp|air_orig_|reflashed_'
  callers+='|pthread_(create|exit|join|kill|key_delete|cond_.*|yield.*))'
  cat "$names"/*.txt | awk '
    $(NF - 1) == "U" { used[$NF] = 1; next }
    { defined[$NF] = 1 }
    END { for (name in used) if (!(name in defined)) print name }' |
    sed 's/^_//' | sort | grep -vE "$callers" > "$W/gc-safe-externals.txt"

  python3 -I "$RETARGET/gc_graph.py" "$W/gc-free.txt" "$ir" --safe-ext "$W/gc-safe-externals.txt"
  [ -s "$W/gc-free.txt" ]
  rm -r "${ir:?}" "${names:?}"
}

retarget_air() {
  [ -z "$old_browsers" ] || export WITHOUT_TAIL_CALLS=$W/no-tail-calls/objects
  bash "$RETARGET/all-modules.sh" "$W"
}

# The macOS standalone debugger, 35.0.0.60: its arm64 code has names and is not optimised
fp35_binary() {
  local archive=$build/FlashPlayerDebugger.zip
  local checksum=c4612d9cc7d2ed921ef8323d2c86e4ae7d83651292206a2f15d91f7ad0b9d98e
  local item=https://archive.org/download/flash-player-35.0.0.60-20241223
  download "$item/$checksum/Flash%20Player%20Debugger.zip" "$archive" $checksum
  unzip -q -o "$archive" -d "$fp35"
  llvm-lipo-18 "$fp35/Flash Player Debugger.app/Contents/MacOS/Flash Player Debugger" -thin arm64 \
    -output "$fp35/fp35dbg_arm64"
}

# AIR's structures, uses of fields, types, tables of virtual functions and symbols, which Flash Player 35's are matched
# to
air_facts() {
  local symbols list
  symbols=$(mktemp -d)
  mkdir -p "$W"/facts/{layouts/armv7,layouts/arm64,field-uses,types,vtables}
  ls "$W"/bitcode/armv7/*.bc | in_parallel bash -c '
    module=$(basename {} .bc)
    dump() { opt-18 -load-pass-plugin="$PASSES/$1.so" -passes="$2" -disable-output "$3" 2> /dev/null; }
    dump LayoutDump layout-dump {} > "$W/facts/layouts/armv7/$module.txt"
    dump LayoutDump layout-dump "$W/bitcode/arm64/$module.bc" > "$W/facts/layouts/arm64/$module.txt"
    dump FieldUse field-use {} > "$W/facts/field-uses/$module.txt"
    llvm-dis-14 {} -o - 2> /dev/null | awk -v types="$W/facts/types/$module.txt" -v vtables="$W/facts/vtables/$module.txt" "
      BEGIN { printf \"\" > types; printf \"\" > vtables }
      /^(define|declare) |^%[^ ]+ = type / { print > types }
      /^@_ZTV/ { print > vtables }"
    llvm-nm-18 {} > "$0/$module.txt" 2> /dev/null || true' "$symbols"

  # module, U (used), W (weak) or D (defined), symbol
  for list in "$symbols"/*.txt; do
    awk -v module="$(basename "$list" .txt)" '{
      name = $NF; sub(/^_/, "", name)
      kind = $(NF - 1)
      print module "\t" (kind == "U" ? "U" : toupper(kind) == "W" ? "W" : "D") "\t" name
    }' "$list"
  done > "$W/facts/symbols.tsv"
  rm -r "${symbols:?}"
}

fp35_fields() {
  llvm-objdump-18 --arch=arm64 -d --no-show-raw-insn --section=__text "$fp35/fp35dbg_arm64" | awk -F'\t' '
    /^[0-9a-f]+ <.*>:$/ {
      name = $0; sub(/^[0-9a-f]+ </, "", name); sub(/>:$/, "", name)
      print name ":"
      next
    }
    /^[0-9a-f]+:/ {
      address = $1; gsub(/ /, "", address)
      operands = $3
      if ($2 == "bl" && match(operands, /<.*>$/)) {
        callee = substr(operands, RSTART + 1, RLENGTH - 2)
        if (callee !~ /\+0x[0-9a-f]+$/) operands = callee
      }
      print address "\t" $2 "\t" operands
    }' > "$fp35/disassembly.txt"
  python3 -I "$TABLES/map_layouts.py" "$W/facts/layouts" "$W/facts/layouts/map.json"
  python3 -I "$TABLES/match_fields.py" "$fp35/disassembly.txt" "$fp35/field-map.json"
}

compile_lifter() { # <source>
  clang++ -O1 -std=c++17 $(llvm-config-18 --cxxflags) -c "$1" -o "$fp35/lifter/$(basename "$1" .cpp).o"
}

fp35_lift() {
  mkdir -p "$fp35/lifter" "$W/avm1"
  rm -f "${fp35:?}"/lifter/*.o
  each compile_lifter "$NATIVE"/avm1/fp35lift/*.cpp
  clang++ "$fp35"/lifter/*.o -o "$fp35/fp35lift" $(llvm-config-18 --ldflags --libs all --system-libs)
  rm -f "${fp35:?}/fp35.bc"
  python3 -I "$TABLES/lift_tables.py" "$fp35/fp35lift" "$fp35/fp35dbg_arm64" "$fp35"
  cp "$fp35/fp35.bc" "$W/avm1/"
}

fp35_movies() {
  mkdir -p "$W/avm1"
  python3 -I "$NATIVE/avm1/movies/copy_movies.py" "$fp35/fp35dbg_arm64" "$W/avm1"
}

jit() {
  bash "$NATIVE/build/jit.sh" "$W"
}

player() {
  bash "$NATIVE/build/player.sh" "$W"
  bash "$NATIVE/build/release.sh" "$W"
}

player_without_tail_calls() {
  bash "$NATIVE/build/no-tail-calls.sh" "$W"
}

player_with_threads() {
  bash "$NATIVE/build/threads.sh" "$W"
}

site() {
  cd "$repository"
  npm ci --no-audit --no-fund
  npm run build:site
}

[ -z "$install_packages" ] || step packages "installing packages"
check_tools
# The two chains below need nothing of each other. The one for Flash Player 35 has long steps that use one processor.
air_steps() {
  step ffmpeg "building FFmpeg's H.264, AAC and MP3 decoders" "$NATIVE/codecs/ffmpeg.patch" "$NATIVE/build/ffmpeg.sh"
  step gc_free_functions "finding the functions that never collect garbage" "$RETARGET/gc_graph.py"
  step retarget_air "retargeting AIR's 1134 modules to wasm (the long step)" \
    "$finished/llvm_passes" "$finished/gc_free_functions" "$RETARGET"/*.*
}

fp35_steps() {
  step fp35_binary "downloading Flash Player 35 and checking it"
  step air_facts "collecting AIR's layouts and types"
  step fp35_fields "matching Flash Player 35's fields to AIR's" "$TABLES"/*.py
  step fp35_lift "lifting ActionScript 1 and 2" \
    "$finished/fp35_fields" "$NATIVE"/avm1/{tables,fp35lift}/*
  step fp35_movies "copying ActionScript 2's globals and the Settings window" "$NATIVE"/avm1/movies/*.py
}

call() {
  "$1"
}

step air_sdk "downloading the AIR SDK (Adobe) and checking it"
step avmplus "getting avmplus" "$NATIVE/avmplus/air32.patch"
step llvm_passes "building the LLVM passes" "$RETARGET"/passes/{,*/}*.*
step air_bitcode "unpacking AIR's bitcode"
each call air_steps fp35_steps

# These find out themselves what changed
run jit "building the ActionScript 3 JIT"
run player "linking and optimising the player"
[ -z "$old_browsers" ] || run player_without_tail_calls "building the player for older browsers"
[ -z "$threads" ] || run player_with_threads "building the player with threads"
bash "$NATIVE/build/windows-ding.sh" "$W/windows/ding.wav" > "$build/logs/ding.txt" 2>&1 ||
  say "note: Windows 7's ding could not be fetched, so About makes no sound"
if [ -z "$build_site" ]; then
  say "done: the player"
else
  run site "bundling the page's code and packing the site"
  grep note: "$build/logs/site.txt" || true
  say "done: $repository/build/reflashed-site.zip (unzip it and serve the folder over HTTP; demo.html is the test page)"
fi
echo "For the other commands: export W=$W"
