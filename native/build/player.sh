#!/bin/bash
# Links the player: AIR's retargeted modules (<work folder>/objects) with what stands in for iOS and what replaces or
# adds to AIR's own code.
#   bash native/build/player.sh [work folder, default $W]     -> <work folder>/player/reflashed.wasm
# LINK_MAP=1 also writes player/reflashed.map.

W=${1:-$W}
source "$(dirname "$0")/common.sh"
out=$W/player
mkdir -p "$out"/{apple,c-library,platform,placeholders,keyboard,as3-api,avm1,mmgc,shaders}

build_framework() { # <source>
  local source=$1 name
  name=$(basename "$source" .m)
  if older "$out/apple/$name.o" "$source" "$NATIVE"/apple/{,*/}*.h; then
    compile_objc "$source" "$out/apple/$name.bc"
    retarget_without_gc_spill "$out/apple/$name.bc" "$out/apple"
  fi
}

# Apple's frameworks and the Objective-C runtime (apple/)
build_frameworks() {
  mkdir -p "$out/objc-runtime"
  printf '%s\n' "$NATIVE"/apple/objc-runtime/*.c | compile_all "$out/objc-runtime"
  remove_stale_objects "$out/apple" "$NATIVE"/apple/*/*.m
  each build_framework "$NATIVE"/apple/*/*.m
}

# compile_all <folder>: the C files that stdin lists
compile_all() {
  in_parallel sh -c 'folder=$0; clang "$@" -c {} -o "$folder/$(basename {} .c).o"' "$1" "${WASM_FLAGS[@]}"
}

# What iOS's libSystem and libc++ would answer (c-library/)
build_c_library() {
  rm -f "${out:?}"/c-library/*.o
  printf '%s\n' "$NATIVE"/c-library/*.c | compile_all "$out/c-library"
}

build_platform_cpp() { # <source>
  local name
  name=$(basename "$1" .cpp)
  compile_ios_cpp "$1" "$out/platform/$name.bc"
  retarget_without_gc_spill "$out/platform/$name.bc" "$out/platform"
}

# The connection to the page, and the parts of the player that AIR leaves out or that are faster here (platform/)
build_platform_layer() {
  rm -f "${out:?}"/platform/*.o
  python3 -I "$NATIVE/build/gl_entry_points.py" "$NATIVE/../src/gl/gles2_sigs.json" \
    "$NATIVE/platform/graphics/gl_extra.json" "$out/platform/gl.c"
  printf '%s\n' "$out/platform/gl.c" "$NATIVE"/platform/*/*.c | compile_all "$out/platform"
  each build_platform_cpp $(ls "$NATIVE"/platform/*/*.cpp | grep -Ev '/(mmgc|shaders)/')
  clang++ "${WASM_FLAGS[@]}" -fno-exceptions -fno-rtti -c "$NATIVE/platform/mmgc/mmgc_port.cpp" -o "$out/mmgc/mmgc_port.o"
}

# Like Apple's linker with -ObjC: modules with Objective-C are linked whole, the rest come from an archive when used
archive_air() {
  local modules module
  if [ -f "$out/objc-modules.txt" ] && ! older "$out/libair.a" "$W/objects" "$W"/objects/*.o; then
    return
  fi
  modules=$(ls "$W"/objects/*.o | grep -v sqlite3_all)
  for module in $modules; do
    if llvm-nm-18 "$module" 2> /dev/null | grep -E ' (U|D|d) _?(objc_msg_lookup|OBJC_CLASS_)' > /dev/null; then
      echo "$module"
    fi
  done > "$out/objc-modules.txt"
  rm -f "$out/libair.a"
  # mmgc_port.cpp takes the place of these two
  llvm-ar-18 rcs "$out/libair.a" $(grep -v '/MMgcPortMac.o\|/MacPortUtils.o' <<< "$modules")
}

# A copy of CTPlayer::PostKeyboardEvent that can send a key's down and up separately
build_keyboard_events() {
  python3 -I "$RETARGET/keyboard_events.py" "$W/bitcode/armv7/CTPlayer.bc" "$out/keyboard/keyboard_events.ll"
  llvm-as-18 "$out/keyboard/keyboard_events.ll" -o "$out/keyboard/keyboard_events.bc"
  retarget "$out/keyboard/keyboard_events.bc" "$out/keyboard"
}

# AIR's built-in ActionScript classes, changed to be Flash Player's (as3-api/)
build_avmglue() {
  llvm-dis-18 "$W/bitcode/armv7/PlayerAvmCore.bc" -o "$out/as3-api/pac.ll"
  python3 -I "$NATIVE/as3-api/patch_avmglue.py" "$out/as3-api/pac.ll" "$out/as3-api/avmglue_abc.c"
  compile_wasm "$out/as3-api/avmglue_abc.c" "$out/as3-api/avmglue_abc.o"
  rm "$out/as3-api/pac.ll"
}

rename_symbols() { # <in.bc> <out.bc> <sed expression>
  llvm-dis-18 "$1" -o - | sed -E "$3" | llvm-as-18 -o "$2"
}

# ActionScript 1 and 2, lifted from Flash Player 35 (avm1/): CorePlayer::HandleDoActions and what it calls, in place of
# AIR's stub. Its calls into MMgc's inline functions go to avm1_gc.cpp.
build_avm1() {
  local avm1=$out/avm1
  llvm-dis-18 "$W/avm1/fp35.bc" -o "$avm1/fp35.ll"
  python3 -I "$RETARGET/forward_frame.py" "$avm1/fp35.ll" "$avm1/fp35.forward.ll"
  opt-18 -O2 "$avm1/fp35.forward.ll" -o "$avm1/fp35.opt.bc"
  opt-18 -load-pass-plugin="$PASSES/DeadFrame.so" -passes=dead-frame "$avm1/fp35.opt.bc" -o "$avm1/fp35.o2.bc"
  rm "$avm1"/fp35{,.forward}.ll "$avm1/fp35.opt.bc"
  rename_symbols "$avm1/fp35.o2.bc" "$avm1/fp35lifted.bc" \
    's/@fp35__ZN10CorePlayer15HandleDoActionsEb\b/@_ZN10CorePlayer15HandleDoActionsEb/g'
  retarget "$avm1/fp35lifted.bc" "$avm1"
  compile_avmplus "$NATIVE/platform/mmgc/avm1_gc.cpp" "$avm1/avm1_gc.raw.bc"
  rename_symbols "$avm1/avm1_gc.raw.bc" "$avm1/avm1_gc.bc" 's/@fp35mm__/@/g'
  retarget "$avm1/avm1_gc.bc" "$avm1"

  # the movie that defines ActionScript's own classes, which platform/script/avm1.c plays
  python3 -I "$NATIVE/build/embed.py" fp35_global_swf "$W/avm1/global.swf" "$avm1/globalswf.c"
  compile_wasm "$avm1/globalswf.c" "$avm1/globalswf.o"
}

# A file of platform/ that includes avmplus's headers
build_avmplus_part() { # <folder>/<name>
  local folder=$out/${1%/*} name=${1#*/}
  compile_avmplus "$NATIVE/platform/$1.cpp" "$folder/$name.bc" -Xclang -fno-access-control
  retarget "$folder/$name.bc" "$folder"
}

# H.264, AAC and MP3 (codecs/), over FFmpeg's decoders
build_ffmpeg_glue() {
  local source
  [ -f "$W/codecs/libavcodec.a" ] || fail "no $W/codecs/libavcodec.a: run native/build/ffmpeg.sh first"
  ffmpeg_glue=()
  for source in "$NATIVE"/codecs/*.c; do
    ffmpeg_glue+=("$W/codecs/$(basename "$source" .c).o")
    clang-18 --target=wasm32-wasi ${WASI_SYSROOT:+--sysroot="$WASI_SYSROOT"} -O2 -msimd128 -mbulk-memory \
      -mnontrapping-fptoint -msign-ext -I"$W/codecs/include" -c "$source" -o "${ffmpeg_glue[-1]}"
  done
}

build_placeholder() { # <source>
  local name
  name=$(basename "$1" .m)
  compile_objc "$1" "$out/placeholders/$name.bc"
  retarget_without_gc_spill "$out/placeholders/$name.bc" "$out/placeholders"
}

# Stand-ins for what nothing defines yet: empty classes and zero data. Functions stay imports, which the page reports by
# name when they are called.
build_placeholders() {
  local missing
  rm -f "${out:?}"/placeholders/*
  wasm-ld -o "$out/probe.wasm" --no-demangle --error-limit=0 "${memory[@]}" "${link[@]}" 2> "$out/undef.log" || true
  wasm-ld -o "$out/probe.wasm" --allow-undefined "${memory[@]}" "${link[@]}" 2> "$out/probe.log" || link_failed "$out/probe.log"
  node -e "
    const module = new WebAssembly.Module(require('fs').readFileSync('$out/probe.wasm'));
    for (const { kind, name } of WebAssembly.Module.imports(module)) if (kind == 'function') console.log(name);
  " > "$out/funcs.txt"

  # A C++ method or a function of ours can't be the page's: its declaration lacks air-names.h, or its file is not linked
  missing=$(grep -E '^_Z|^[A-Z][A-Za-z0-9]*_|^(reflashed|air_orig|fw)_' "$out/funcs.txt" || true)
  [ -z "$missing" ] || fail "nothing defines $(tr '\n' ' ' <<< "$missing")"

  python3 -I "$NATIVE/build/placeholders.py" "$out/undef.log" "$out/funcs.txt" "$out/placeholders"
  each build_placeholder "$out"/placeholders/*.m
  compile_wasm "$out/placeholders/_data.c" "$out/placeholders/_data.o"
}

link_failed() { # <log>
  rm -f "$out/reflashed.wasm"
  grep -v '>>>\|signature mismatch' "$1" | head >&2
  exit 1
}

link_player() {
  local mismatches
  wasm-ld -o "$out/linked.wasm" ${LINK_MAP:+-Map="$out/reflashed.map"} --allow-undefined "${memory[@]}" \
    -z stack-size=$((4 << 20)) --initial-memory=$((128 << 20)) --max-memory=$((2048 << 20)) \
    "${options[@]}" "${objects[@]}" "$out"/placeholders/*.o "${archives[@]}" 2> "$out/link.log" || link_failed "$out/link.log"

  # A call through a wrong declaration links, and traps when it is reached
  mismatches=$(grep -A2 'signature mismatch' "$out/link.log" || true)
  if [ -n "$mismatches" ]; then
    rm "$out/linked.wasm"
    fail "$mismatches"
  fi

  # release.sh has nothing to do while the player is the same
  if cmp -s "$out/linked.wasm" "$out/reflashed.wasm"; then
    rm "$out/linked.wasm"
  else
    mv "$out/linked.wasm" "$out/reflashed.wasm"
  fi
  grep -v 'signature mismatch\|>>> defined' "$out/link.log" | head -n 5 || true
}

build_frameworks
build_c_library
build_platform_layer
archive_air
build_keyboard_events
build_avmglue
build_avm1
each build_avmplus_part mmgc/focus shaders/{program,shader_data,loader,instance}
[ -n "$(ls "$W"/jit/*.o 2> /dev/null)" ] || bash "$NATIVE/build/jit.sh" "$W"
build_ffmpeg_glue

options=(--no-entry --growable-table $(sed '/^#/d; s/^/--export=/' "$NATIVE/build/player-exports.txt"))
# The page and its workers share the memory. AIR's modules were not compiled for that (--no-check-features): what
# they share goes through threads/helpers.c, atomics.c and pthreads.c
memory=()
if [ -n "$THREADS" ]; then
  memory=(--shared-memory --import-memory --export-memory --no-check-features --max-memory=$((2048 << 20)))
  options+=(--export=reflashed_{expect_helpers,helper_main,helper_failed,helper_jobs})
fi
objects=("$out"/objc-runtime/*.o "$out"/mmgc/{mmgc_port,focus}.o "$out"/shaders/*.o "$out"/apple/*.o "$out"/platform/*.o "$out"/c-library/*.o
  "$out/keyboard/keyboard_events.o" "$out/as3-api/avmglue_abc.o"
  "$out"/avm1/{fp35lifted,avm1_gc,globalswf}.o
  $(cat "$out/objc-modules.txt") "$W"/jit/*.o "${ffmpeg_glue[@]}")
archives=("$out/libair.a" "$W"/codecs/lib{avcodec,avutil,ffm,ffrt}.a)
link=("${options[@]}" "${objects[@]}" "${archives[@]}")
build_placeholders
link_player
ls -l "$out/reflashed.wasm"
