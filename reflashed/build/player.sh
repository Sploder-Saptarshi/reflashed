#!/bin/bash
# Links the player: AIR's retargeted modules (<work folder>/wa) with what stands in for iOS and what replaces or adds to
# AIR's own code.
#   bash reflashed/build/player.sh [work folder, default $W]     -> <work folder>/pl/air_player.wasm
# LINK_MAP=1 also writes pl/air_player.map.

W=${1:-$W}
source "$(dirname "$0")/common.sh"
out=$W/pl
mkdir -p "$out"/{fw,plat,gen,key,lc,fp35,pb}

# Apple's frameworks and the Objective-C runtime (objc/)
build_frameworks() {
  local source object name
  compile_wasm "$NATIVE/objc/objc.c" "$out/fw/objc.o"
  for object in "$out"/fw/*.o; do # of sources that are gone
    name=$(basename "$object" .o)
    [ "$name" = objc ] || [ -f "$NATIVE/objc/fw/$name.m" ] || rm "$object"
  done
  for source in "$NATIVE"/objc/fw/*.m; do
    name=$(basename "$source" .m)
    if older "$out/fw/$name.o" "$source" "$NATIVE/objc/fw/fw.h"; then
      compile_objc "$source" "$out/fw/$name.bc"
      retarget_without_gc_spill "$out/fw/$name.bc" "$out/fw"
    fi
  done
}

# The connection to the page, and the parts of the player that AIR leaves out or that are faster here (plat/)
build_platform_layer() {
  local source name
  rm -f "${out:?}"/plat/*.o
  python3 -I "$NATIVE/build/gl_entry_points.py" "$NATIVE/../src/gl/gles2_sigs.json" \
    "$NATIVE/plat/graphics/gl_extra.json" "$out/plat/gl.c"
  printf '%s\n' "$out/plat/gl.c" "$NATIVE"/plat/*/*.c |
    in_parallel sh -c 'folder=$0; clang "$@" -c {} -o "$folder/$(basename {} .c).o"' "$out/plat" "${WASM_FLAGS[@]}"
  for source in "$NATIVE"/plat/*/*.cpp; do
    [[ $source != */mmgc/* ]] || continue
    name=$(basename "$source" .cpp)
    compile_ios_cpp "$source" "$out/plat/$name.bc"
    retarget_without_gc_spill "$out/plat/$name.bc" "$out/plat"
  done
  clang "${WASM_FLAGS[@]}" -DAIR_PLAYER -c "$NATIVE/rt/rt.c" -o "$out/rt.o"
  clang++ "${WASM_FLAGS[@]}" -fno-exceptions -fno-rtti -c "$NATIVE/rt/port.cpp" -o "$out/port.o"
}

# Like Apple's linker with -ObjC: modules with Objective-C are linked whole, the rest come from an archive when used
archive_air() {
  local modules module
  if [ -f "$out/objc-modules.txt" ] && ! older "$out/libair.a" "$W/wa" "$W"/wa/*.o; then
    return
  fi
  modules=$(ls "$W"/wa/*.o | grep -v sqlite3_all)
  for module in $modules; do
    if llvm-nm-18 "$module" 2> /dev/null | grep -E ' (U|D|d) _?(objc_msg_lookup|OBJC_CLASS_)' > /dev/null; then
      echo "$module"
    fi
  done > "$out/objc-modules.txt"
  rm -f "$out/libair.a"
  # port.cpp takes the place of these two
  llvm-ar-18 rcs "$out/libair.a" $(grep -v '/MMgcPortMac.o\|/MacPortUtils.o' <<< "$modules")
}

# A copy of CTPlayer::PostKeyboardEvent that can send a key's down and up separately
build_keyboard_events() {
  python3 -I "$RETARGET/keyboard_events.py" "$W/bc7/CTPlayer.bc" "$out/key/airkey.ll"
  llvm-as-18 "$out/key/airkey.ll" -o "$out/key/airkey.bc"
  retarget "$out/key/airkey.bc" "$out/key"
}

# AIR's built-in ActionScript classes, changed to be Flash Player's (abc/)
build_avmglue() {
  llvm-dis-18 "$W/bc7/PlayerAvmCore.bc" -o "$out/lc/pac.ll"
  python3 -I "$NATIVE/abc/patch_avmglue.py" "$out/lc/pac.ll" "$out/lc/avmglue_abc.c"
  compile_wasm "$out/lc/avmglue_abc.c" "$out/lc/avmglue_abc.o"
  rm "$out/lc/pac.ll"
}

rename_symbols() { # <in.bc> <out.bc> <sed expression>
  llvm-dis-18 "$1" -o - | sed -E "$3" | llvm-as-18 -o "$2"
}

# ActionScript 1 and 2, lifted from Flash Player 35 (fp35/): CorePlayer::HandleDoActions and what it calls, in place of
# AIR's stub. Its calls into MMgc's inline functions go to fp35gc.cpp.
build_avm1() {
  local fp35=$out/fp35
  opt-18 -O2 "$W/fp35/fp35.bc" -o "$fp35/fp35.o2.bc"
  rename_symbols "$fp35/fp35.o2.bc" "$fp35/fp35lifted.bc" \
    's/@fp35__ZN10CorePlayer15HandleDoActionsEb\b/@_ZN10CorePlayer15HandleDoActionsEb/g'
  retarget "$fp35/fp35lifted.bc" "$fp35"
  compile_avmplus "$NATIVE/plat/mmgc/fp35gc.cpp" "$fp35/fp35gc.raw.bc"
  rename_symbols "$fp35/fp35gc.raw.bc" "$fp35/fp35gc.bc" 's/@fp35mm__/@/g'
  retarget "$fp35/fp35gc.bc" "$fp35"
  avm1=("$fp35/fp35lifted.o" "$fp35/fp35gc.o")

  # the movie that defines ActionScript's own classes, which plat/script/avm1.c plays
  if [ -f "$W/fp35/global.swf" ]; then
    python3 -I "$NATIVE/build/embed.py" fp35_global_swf "$W/fp35/global.swf" "$fp35/globalswf.c"
    compile_wasm "$fp35/globalswf.c" "$fp35/globalswf.o"
    avm1+=("$fp35/globalswf.o")
  fi
}

# The byte code loader of Pixel Bender's Shader classes, and focus
build_mmgc_parts() {
  local name
  for name in pixelbender focus; do
    compile_avmplus "$NATIVE/plat/mmgc/$name.cpp" "$out/pb/$name.bc" -Xclang -fno-access-control
    retarget "$out/pb/$name.bc" "$out/pb"
  done
}

# H.264, AAC and MP3 (ff/), over FFmpeg's decoders
build_ffmpeg_glue() {
  local source
  [ -f "$W/ff/libavcodec.a" ] || fail "no $W/ff/libavcodec.a: run reflashed/build/ffmpeg.sh first"
  ffmpeg_glue=()
  for source in "$NATIVE"/ff/*.c; do
    ffmpeg_glue+=("$W/ff/$(basename "$source" .c).o")
    clang-18 --target=wasm32-wasi ${WASI_SYSROOT:+--sysroot="$WASI_SYSROOT"} -O2 -msimd128 -mbulk-memory \
      -mnontrapping-fptoint -msign-ext -I"$W/ff/include" -c "$source" -o "${ffmpeg_glue[-1]}"
  done
}

# Stand-ins for what nothing defines yet: empty classes and zero data. Functions stay imports, which the page reports by
# name when they are called.
build_placeholders() {
  local source name
  rm -f "${out:?}"/gen/*
  wasm-ld -o "$out/probe.wasm" --no-demangle --error-limit=0 "${link[@]}" 2> "$out/undef.log" || true
  wasm-ld -o "$out/probe.wasm" --allow-undefined "${link[@]}" 2> "$out/probe.log" || link_failed "$out/probe.log"
  node -e "
    const module = new WebAssembly.Module(require('fs').readFileSync('$out/probe.wasm'));
    for (const { kind, name } of WebAssembly.Module.imports(module)) if (kind == 'function') console.log(name);
  " > "$out/funcs.txt"
  python3 -I "$NATIVE/build/placeholders.py" "$out/undef.log" "$out/funcs.txt" "$out/gen"
  for source in "$out"/gen/*.m; do
    name=$(basename "$source" .m)
    compile_objc "$source" "$out/gen/$name.bc"
    retarget_without_gc_spill "$out/gen/$name.bc" "$out/gen"
  done
  compile_wasm "$out/gen/_data.c" "$out/gen/_data.o"
}

link_failed() { # <log>
  rm -f "$out/air_player.wasm"
  grep -v '>>>\|mismatch' "$1" | head >&2
  exit 1
}

link_player() {
  local mismatches
  wasm-ld -o "$out/air_player.wasm" ${LINK_MAP:+-Map="$out/air_player.map"} --allow-undefined \
    -z stack-size=$((4 << 20)) --initial-memory=$((128 << 20)) --max-memory=$((2048 << 20)) \
    "${options[@]}" "${objects[@]}" "$out"/gen/*.o "${archives[@]}" 2> "$out/link.log" || link_failed "$out/link.log"

  # A call through a wrong declaration links, and traps when it is reached. (mktime: a parser in FFmpeg nothing calls)
  mismatches=$(grep -A2 'signature mismatch' "$out/link.log" | sed '/^--/d; /: mktime$/,+2d')
  if [ -n "$mismatches" ]; then
    rm "$out/air_player.wasm"
    fail "$mismatches"
  fi
  grep -v 'signature mismatch\|>>> defined' "$out/link.log" | head -n 5 || true
}

build_frameworks
build_platform_layer
archive_air
build_keyboard_events
build_avmglue
avm1=()
[ ! -f "$W/fp35/fp35.bc" ] || build_avm1
build_mmgc_parts
[ -n "$(ls "$W"/wj/*.o 2> /dev/null)" ] || bash "$NATIVE/build/jit.sh" "$W"
build_ffmpeg_glue

options=(--no-entry --growable-table $(sed '/^#/d; s/^/--export=/' "$NATIVE/build/player-exports.txt"))
objects=("$out"/pb/{pixelbender,focus}.o "$out/fw/objc.o" $(ls "$out"/fw/*.o | grep -v '/objc.o')
  "$out"/plat/*.o "$out/rt.o" "$out/port.o" "$out/key/airkey.o" "$out/lc/avmglue_abc.o" "${avm1[@]}"
  $(cat "$out/objc-modules.txt") "$W"/wj/*.o "${ffmpeg_glue[@]}")
archives=("$out/libair.a" "$W"/ff/lib{avcodec,avutil,ffm,ffrt}.a)
link=("${options[@]}" "${objects[@]}" "${archives[@]}")
build_placeholders
link_player
ls -l "$out/air_player.wasm"
