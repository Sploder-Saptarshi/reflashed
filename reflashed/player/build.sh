#!/bin/bash
# build.sh <workdir>: link AIR's player (all retargeted modules in <workdir>/wa) with the Objective-C runtime,
# the browser framework (objc/fw), the platform layer (plat/) and libc (rt/) into <workdir>/pl/air_player.wasm.
# Like Apple's linker with -ObjC: modules with Objective-C are linked whole, the rest come from an archive when used.
# Symbols nothing defines yet get generated stand-ins (stubgen.py): empty classes, zero data; functions are imports
# that the host reports by name when called.
set -e
W=$1; D=$(cd "$(dirname "$0")/.." && pwd); T=$D/../tools/air; P=$W/pl; mkdir -p $P/fw $P/plat $P/gen
CF="--target=wasm32 -O2 -mbulk-memory -msimd128 -mexception-handling -mllvm -wasm-enable-sjlj -msign-ext -ffreestanding -fno-builtin-malloc -nostdlib"
bash $D/objc/build_fw.sh $P/fw > /dev/null
python3 -I $T/gen_gl.py $D/../src/gl/gles2_sigs.json $D/plat/gl_extra.json $P/plat/gl.c && clang $CF -c $P/plat/gl.c -o $P/plat/gl.o || exit 1
for c in $D/plat/*.c; do clang $CF -c $c -o $P/plat/$(basename $c .c).o || exit 1; done
for c in $D/plat/*.cpp; do b=$(basename $c .cpp); $D/pcc.sh $c $P/plat/$b.bc && NOGCSPILL=1 AIRTOOLS=$T bash $T/retarget.sh $P/plat/$b.bc $P/plat; [ -f $P/plat/$b.fail ] && { cat $P/plat/$b.log; exit 1; }; done
clang $CF -DAIR_PLAYER -c $D/rt/rt.c -o $P/rt.o
clang++ $CF -fno-exceptions -fno-rtti -c $D/rt/port.cpp -o $P/port.o
[ -f $P/libair.a ] && [ -z "$REARCHIVE" ] || { rm -f $P/libair.a; llvm-ar-18 rcs $P/libair.a $(ls $W/wa/*.o | grep -v "sqlite3_all\|/MMgcPortMac.o\|/MacPortUtils.o"); }
OBJC_MODS=$(for o in $W/wa/*.o; do llvm-nm-18 $o 2>/dev/null | grep -qE " (U|D|d) _?(objc_msg_lookup|OBJC_CLASS_)" && echo $o; done | grep -v "sqlite3_all")
# keyboard input: a copy of CTPlayer::PostKeyboardEvent that can send a key's down and up separately (tools/air/keyevent.py)
mkdir -p $P/key && python3 -I $T/keyevent.py $W/bc7/CTPlayer.bc $P/key/airkey.ll && llvm-as-18 $P/key/airkey.ll -o $P/key/airkey.bc && AIRTOOLS=$T bash $T/retarget.sh $P/key/airkey.bc $P/key
[ -f $P/key/airkey.fail ] && { cat $P/key/airkey.log; exit 1; }
# LocalConnection: avmglue's ABC with the stub class's methods made native (tools/air/lcabc.py, reflashed/plat/lconn.c)
mkdir -p $P/lc && llvm-dis-18 $W/bc7/PlayerAvmCore.bc -o $P/lc/pac.ll && python3 -I $T/lcabc.py $P/lc/pac.ll $P/lc/avmglue_abc.c && clang $CF -c $P/lc/avmglue_abc.c -o $P/lc/avmglue_abc.o && rm $P/lc/pac.ll
# AVM1: CorePlayer::HandleDoActions and what it calls, lifted from Flash Player 35 (tools/air/fp35tables.py and
# fp35lift write <workdir>/fp35/fp35.bc; it replaces AIR's stub, which weaken.txt makes weak). Optimized like AIR's own
# modules; its calls into MMgc's inline functions go to plat/mmgc/fp35gc.cpp (built against AIR's avmplus config).
FP35O=""
if [ -f $W/fp35/fp35.bc ]; then
  mkdir -p $P/fp35
  opt-18 -O2 $W/fp35/fp35.bc -o $P/fp35/fp35.o2.bc
  llvm-dis-18 $P/fp35/fp35.o2.bc -o - | sed -E 's/@fp35__ZN10CorePlayer15HandleDoActionsEb\b/@_ZN10CorePlayer15HandleDoActionsEb/g' | llvm-as-18 -o $P/fp35/fp35lifted.bc
  AIRTOOLS=$T bash $T/retarget.sh $P/fp35/fp35lifted.bc $P/fp35; [ -f $P/fp35/fp35lifted.fail ] && { cat $P/fp35/fp35lifted.log; exit 1; }
  $D/hcc.sh $D/plat/mmgc/fp35gc.cpp -O2 -emit-llvm -c -o $P/fp35/fp35gc.raw.bc
  llvm-dis-18 $P/fp35/fp35gc.raw.bc -o - | sed -E 's/@fp35mm__/@/g' | llvm-as-18 -o $P/fp35/fp35gc.bc
  AIRTOOLS=$T bash $T/retarget.sh $P/fp35/fp35gc.bc $P/fp35; [ -f $P/fp35/fp35gc.fail ] && { cat $P/fp35/fp35gc.log; exit 1; }
  FP35O="$P/fp35/fp35lifted.o $P/fp35/fp35gc.o"
  # FP35's built-in AS2 setup movie (tools/air/fp35global.py -> <workdir>/fp35/global.swf), played by plat/avm1.c
  if [ -f $W/fp35/global.swf ]; then
    python3 -I -c 'import sys; d=open(sys.argv[1],"rb").read(); open(sys.argv[2],"w").write("const unsigned char fp35_global_swf[] = {%s};\nconst int fp35_global_swf_len = %d;\n" % (",".join(map(str, d)), len(d)))' $W/fp35/global.swf $P/fp35/globalswf.c
    clang $CF -c $P/fp35/globalswf.c -o $P/fp35/globalswf.o && FP35O="$FP35O $P/fp35/globalswf.o"
  fi
fi
# Pixel Bender: the bytecode loader of the Shader classes, which AIR for iOS leaves out
mkdir -p $P/pb
for f in pixelbender focus; do
  $D/hcc.sh $D/plat/mmgc/$f.cpp -Xclang -fno-access-control -O2 -emit-llvm -c -o $P/pb/$f.bc && AIRTOOLS=$T bash $T/retarget.sh $P/pb/$f.bc $P/pb || exit 1
  [ -f $P/pb/$f.fail ] && { cat $P/pb/$f.log; exit 1; }
done
OBJS="$P/pb/pixelbender.o $P/pb/focus.o $P/fw/objc.o $(ls $P/fw/*.o | grep -v '/objc.o') $P/plat/*.o $P/rt.o $P/port.o $P/key/airkey.o $P/lc/avmglue_abc.o $FP35O $OBJC_MODS"
# the AS3 JIT (jit/build_jit.sh -> <workdir>/wj), always linked in: built here first when it is missing. NOJIT=1 leaves
# it out (AIR's interpreter runs everything); a player with the JIT can also turn it off per page with ?jit=0
JITO=""; if [ -z "$NOJIT" ]; then ls $W/wj/*.o > /dev/null 2>&1 || bash $D/jit/build_jit.sh $W; JITO="$(ls $W/wj/*.o)"; fi; OBJS="$OBJS $JITO"
# H.264, AAC (ff/airff.c) and MP3 (ff/airmp3.c) over FFmpeg's decoders (player/build_ff.sh -> <workdir>/ff)
FFA=""; [ -f $W/ff/libavcodec.a ] || { echo "no $W/ff/libavcodec.a: run reflashed/player/build_ff.sh <ffmpeg source> $W first"; exit 1; }
for c in $D/ff/*.c; do clang-18 --target=wasm32-wasi ${WASI_SYSROOT:+--sysroot=$WASI_SYSROOT} -O2 -msimd128 -mbulk-memory -mnontrapping-fptoint -msign-ext -I$W/ff/include -c $c -o $W/ff/$(basename $c .c).o || exit 1; done
FFA="$W/ff/libavcodec.a $W/ff/libavutil.a $W/ff/libffm.a $W/ff/libffrt.a"; for c in $D/ff/*.c; do OBJS="$OBJS $W/ff/$(basename $c .c).o"; done
EXP="$EXTRA_EXP ${JITO:+--export=airjit_stats --export=airjit_enabled --export=airjit_trace --export=airjit_wstats --export=__c_longjmp }--export=main --export=air_key --export=air_focus --export=air_mouse --export=fw_resize --export=fw_vfs_set_times --export=fw_vfs_mkdir --export=air_invalidate --export=air_ctxmenu_wanted --export=air_ctxmenu_edit --export=air_ctxmenu_items --export=air_player_cmd --export=air_ei_callin --export=air_storage_answer --export=__wasm_call_ctors --export=objc_run_loads --export=fw_tick --export=air_coro_wake --export=fw_display_tick --export=fw_vfs_add_file --export=fw_vfs_add_held --export=fw_vfs_data --export=fw_next_timer --export=malloc --export=free --export=__indirect_function_table --export=__stack_pointer --export=objc_debug_last --export=objc_trace --export=fw_vfs_trace --export=air_astrace"
# 1. what is still missing
rm -f $P/gen/*   # regenerated from what is missing now
GENO=""
wasm-ld -o $P/probe.wasm --no-entry --no-demangle $EXP --growable-table $OBJS $GENO $P/libair.a $FFA --error-limit=0 2> $P/undef.log || true
wasm-ld -o $P/probe.wasm --no-entry $EXP --allow-undefined --growable-table $OBJS $GENO $P/libair.a $FFA 2> $P/probe.log || { grep -v ">>>\|mismatch" $P/probe.log | head; exit 1; }
node -e "const m=new WebAssembly.Module(require('fs').readFileSync('$P/probe.wasm'));for(const i of WebAssembly.Module.imports(m))if(i.kind=='function')console.log(i.name)" > $P/funcs.txt
python3 -I $D/player/stubgen.py $P/undef.log $P/funcs.txt $P/gen
for m in $P/gen/*.m; do [ -f $m ] || continue; b=$(basename $m .m); $D/objc/occ.sh $m $P/gen/$b.bc && NOGCSPILL=1 AIRTOOLS=$T bash $T/retarget.sh $P/gen/$b.bc $P/gen; done
for c in $P/gen/*.c; do [ -f $c ] || continue; clang $CF -c $c -o $P/gen/$(basename $c .c).o; done
# 2. the player
wasm-ld -o $P/air_player.wasm ${LINKMAP:+-Map=$P/air_player.map} --no-entry $EXP --allow-undefined --growable-table -z stack-size=$((4*1024*1024)) \
  --initial-memory=$((128*1024*1024)) --max-memory=$((2048*1024*1024)) $OBJS $(ls $P/gen/*.o) $P/libair.a $FFA 2> $P/link.log || { grep -v ">>>\|mismatch" $P/link.log | head; rm -f $P/air_player.wasm; exit 1; }
# a call through a wrong declaration links, and traps when it is reached (mktime: a parser in FFmpeg that nothing calls)
if grep -A2 "signature mismatch" $P/link.log | grep -v "^--" | sed '/: mktime$/,+2d' | grep .; then rm -f $P/air_player.wasm; exit 1; fi
grep -v "signature mismatch\|>>> defined" $P/link.log | head -5
ls -la $P/air_player.wasm
