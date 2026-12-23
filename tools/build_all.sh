#!/bin/bash
# build_all.sh: the whole player from nothing: tools, AIR SDK, avmplus, FFmpeg's decoders, retarget, FP35 AVM1 lift, player, site zip.
#   bash tools/build_all.sh [--fp35 <Flash Player Debugger.app | its zip | the binary>] [--work <dir>] [--no-nt] [--no-apt]
# --fp35   your copy of Flash Player 35's macOS standalone Debugger. It holds the AVM1 (AS1/AS2) code; without it the
#          player is built with ActionScript 3 only. Only needed the first time (kept in <work>/fp35src).
# --work   where everything downloaded or built goes (default ~/air-build, about 6 GB). Never inside the repo.
# --no-nt  skip the second player for browsers without wasm tail calls (Chrome 95-111, Firefox 100-120) and Safari
# --no-apt don't install packages
# Finished steps are remembered in <work>/done; run the script again to go on after a failure, or delete a step's file
# there to redo it. After a git pull, run it again: steps whose sources changed are redone. Made for Ubuntu 24.04 (LLVM 18); four cores need 10 to 30 minutes.
set -eo pipefail
R=$(cd "$(dirname "$0")/.." && pwd); T=$R/tools/air; B=$HOME/air-build; FP35=; NT=1; APT=1
while [ $# -gt 0 ]; do case $1 in
  --fp35) FP35=$(realpath "$2"); shift 2 ;; --work) B=$2; shift 2 ;; --no-nt) NT=; shift ;; --no-apt) APT=; shift ;;
  *) sed -n '2,/^set/{/^set/d;s/^# \{0,1\}//;p}' "$0"; exit 1 ;; esac; done
mkdir -p "$B"; B=$(cd "$B" && pwd)
case "$B$R" in *" "*) echo "paths with spaces do not work here: $B $R"; exit 1 ;; esac
case "$B/" in "$R"/*) echo "--work must be outside the repo"; exit 1 ;; esac
export W=$B/w T AVMPLUS=$B/avmplus; F=$B/fp35src; J=$(nproc); mkdir -p $W $F $B/done $B/log
say() { echo "[$(date +%H:%M:%S)] $*"; }
step() { # step <name> <description>: runs the function <name> once; its output goes to log/<name>.txt
  [ -f $B/done/$1 ] && return; say "$2"
  # not "if ! (...)": that would switch set -e off inside the step
  set +e; ( set -eo pipefail; $1 ) > $B/log/$1.txt 2>&1; local rc=$?; set -e
  [ $rc = 0 ] || { echo "FAILED: $2"; tail -15 $B/log/$1.txt; echo "full log: $B/log/$1.txt"; exit 1; }
  touch $B/done/$1; }
redo() { # redo "<steps>" <files>: forget the steps when one of the files is newer than the first of them
  local f s=$1; shift; [ -f $B/done/${s%% *} ] || return 0
  for f in "$@"; do if [ "$f" -nt $B/done/${s%% *} ]; then for f in $s; do rm -f $B/done/$f; done; return 0; fi; done; }

SUDO=; [ "$(id -u)" = 0 ] || SUDO=sudo
apt_pkgs() {
  $SUDO apt-get update
  $SUDO apt-get install -y git curl unzip clang lld llvm-18 llvm-18-dev llvm-14 clang-18 g++ binaryen python3 python3-pip make wasi-libc libclang-rt-18-dev-wasm32
  command -v node || $SUDO apt-get install -y nodejs
  python3 -c 'import brotli' || $SUDO apt-get install -y python3-brotli
}
[ -z "$APT" ] || step apt_pkgs "installing packages"
miss=; for c in git curl unzip make clang clang++ wasm-ld opt-18 llc-18 llvm-config-18 llvm-lipo-18 llvm-dis-14 wasm-opt node python3; do command -v $c > /dev/null || miss="$miss $c"; done
[ -z "$miss" ] || { echo "missing tools:$miss"; exit 1; }
clang --version | grep -q 'version 18' || { echo "clang must be version 18 (the bitcode tools are LLVM 18)"; exit 1; }
python3 -I -c 'import brotli' || { echo "missing: python3 -m pip install brotli"; exit 1; }

SDKSUM=0a1fc18ea9930e0d2e5931727012f64110b5630faa5d78f8572400cef5b8d28c
sdk() {
  curl -fSL --retry 4 -C - -o $B/AIRSDK_Compiler.zip https://airdownload.adobe.com/air/win/download/32.0/AIRSDK_Compiler.zip || true
  echo "$SDKSUM  $B/AIRSDK_Compiler.zip" | sha256sum -c
  unzip -q -o $B/AIRSDK_Compiler.zip lib/aot/lib/libRuntimeInterpreter.arm-air.a -d $B/sdk
}
avmplus() {
  [ -d $AVMPLUS/.git ] || git clone https://github.com/adobe/avmplus $AVMPLUS
  cd $AVMPLUS; git checkout -q -f 858d034; git clean -fdq; git apply $R/airwasm/avmplus-air32.patch
}
plugins() {
  rm -rf $W/wa $W/v_nt/wa; cd $T; for p in FreezeLayout AsmFix ObjcLower GcSpill ThreadCoro TraceFn LayoutDump FieldUse; do echo $p; done |
    xargs -P$J -I{} sh -c 'clang++ -shared -fPIC -O1 $(llvm-config-18 --cxxflags) $T/{}.cpp -o $T/{}.so'
}
unpack() { # both slices' bitcode
  L=$B/sdk/lib/aot/lib/libRuntimeInterpreter.arm-air.a; mkdir -p $B/o7 $B/o64 $W/a64
  llvm-lipo-18 $L -thin armv7 -output $B/7.a; (cd $B/o7 && llvm-ar-18 x ../7.a); bash $T/extract.sh $B/o7 $W/bc7
  llvm-lipo-18 $L -thin arm64 -output $B/64.a; (cd $B/o64 && llvm-ar-18 x ../64.a); bash $T/extract.sh $B/o64 $W/a64/bc
  rm -rf $B/o7 $B/o64 $B/7.a $B/64.a
  [ $(ls $W/bc7/*.bc | grep -vc '/vp6c.bc$') = 1133 ]
}
vp6c() { bash $T/vp6c.sh $W; [ -s $W/bc7/vp6c.bc ]; }
ffmpeg() { # the H.264, AAC and MP3 decoders (LGPL)
  [ -d $B/ffmpeg/.git ] || git clone -q --depth 1 -b n7.1.1 https://github.com/FFmpeg/FFmpeg $B/ffmpeg
  git -C $B/ffmpeg checkout -q -f n7.1.1; bash $R/airwasm/player/build_ff.sh $B/ffmpeg $W
}
gcsafe() { # functions that can't reach a garbage collection (nogc_full.txt), so GcSpill can leave them alone
  mkdir -p $W/ill_full $W/nm
  export AIR_NEON=1 AIR_ASMONLY=$T/asmonly.txt AIR_A64=$W/a64/bc
  ls $W/bc7/*.bc | xargs -P$J -I{} sh -c 'b=$(basename {} .bc)
    opt-18 -load-pass-plugin=$T/FreezeLayout.so -load-pass-plugin=$T/AsmFix.so -load-pass-plugin=$T/ObjcLower.so -passes=arm-asm-fix,objc-lower,freeze-layout,lowerinvoke,simplifycfg {} -o $W/ill_full/$b.bc 2> /dev/null || { echo "opt failed: $b"; exit 1; }
    llvm-nm-18 $W/ill_full/$b.bc > $W/nm/$b.txt 2> /dev/null || true'
  cat $W/nm/*.txt | awk '$(NF-1)=="U"{u[$NF]=1;next}{d[$NF]=1}END{for(s in u)if(!(s in d))print s}' | sed 's/^_//' | sort > $W/ext_all.txt
  # outside functions that may call back into the engine count as collecting; plain libc, libm and data helpers do not
  grep -vE '^(_ZN|_ZTh|_ZTv|_ZSt|__cxa_|__gxx|objc_|_objc|OBJC|dispatch_|_dispatch|_Block|Audio|AV|UI|NS|SSL|SC[A-Z]|Sec|CV|CM)|^(CFRunLoop|CFRelease|CFDictionaryApply|CFReadStream|CFWriteStream|CFStream|CFNotification|CFHTTP|CGDataProvider|CGPDF)|^(qsort|bsearch|atexit|exit|abort|raise|signal|pthread_(create|exit|join|kill|key_delete|cond_.*|yield.*)|sem_wait|sched_yield|setjmp|_setjmp|longjmp|_longjmp|air_)' $W/ext_all.txt > $W/safeext.txt
  python3 -I $T/gcgraph.py $W/nogc_full.txt $W/ill_full --safe-ext $W/safeext.txt
  [ -s $W/nogc_full.txt ]; rm -rf $W/ill_full $W/nm
}
retarget() { # all modules, or after a change to irpatch.txt or weaken.txt the ones they name
  mkdir -p $W/wa
  named=" $(cat $T/irpatch.txt $T/weaken.txt | grep -v '^#' | awk '{print $1}' | sort -u | tr '\n' ' ') "
  for f in $W/bc7/*.bc; do b=$(basename $f .bc); o=$W/wa/$b.o
    if [ -f $o ] && [ ! -f $W/wa/$b.fail ]; then case "$named" in *" $b "*) [ $o -nt $T/irpatch.txt ] && [ $o -nt $T/weaken.txt ] && continue ;; *) continue ;; esac; fi; echo $f; done > $B/todo.txt
  cat $B/todo.txt | GCSPILL_SAFE=$W/nogc_full.txt xargs -r -P$J -I{} bash $T/retarget.sh {} $W/wa
  bad=$(cd $W/wa; ls *.fail 2> /dev/null | grep -v '^sqlite3_all.fail$' || true); [ -z "$bad" ] || { echo "modules that failed: $bad"; exit 1; }
  [ $(ls $W/wa/*.o | wc -l) = 1133 ]     # with vp6c, all but sqlite3_all, which the player does not use
}
fp35app() { # the arm64 slice of the Debugger's binary
  s=$FP35; if [ -f "$s" ] && unzip -tq "$s" > /dev/null 2>&1; then rm -rf $F/app; mkdir $F/app; unzip -q "$s" -d $F/app; s=$F/app; fi
  if [ -d "$s" ]; then s=$(find "$s" -path '*/MacOS/Flash Player Debugger' -type f | head -1); fi
  [ -f "$s" ] || { echo "no 'Contents/MacOS/Flash Player Debugger' in $FP35"; exit 1; }
  llvm-lipo-18 "$s" -thin arm64 -output $F/fp35dbg_arm64; rm -rf $F/app
}
airfacts() { # AIR's layouts, field uses, types, vtables and symbols, which the lift matches FP35's code to
  mkdir -p $W/layout/v7 $W/layout/a64 $W/fielduse $W/types $W/vtables $W/nm7
  ls $W/bc7/*.bc | xargs -P$J -I{} sh -c 'b=$(basename {} .bc)
    opt-18 -load-pass-plugin=$T/LayoutDump.so -passes=layout-dump -disable-output {} > $W/layout/v7/$b.txt 2> /dev/null
    opt-18 -load-pass-plugin=$T/LayoutDump.so -passes=layout-dump -disable-output $W/a64/bc/$b.bc > $W/layout/a64/$b.txt 2> /dev/null
    opt-18 -load-pass-plugin=$T/FieldUse.so -passes=field-use -disable-output {} > $W/fielduse/$b.txt 2> /dev/null
    llvm-dis-14 {} -o - 2> /dev/null | awk -v t=$W/types/$b.txt -v v=$W/vtables/$b.txt "BEGIN{printf \"\" > t; printf \"\" > v} /^(define|declare) |^%[^ ]+ = type /{print > t} /^@_ZTV/{print > v}"
    llvm-nm-18 {} > $W/nm7/$b.txt 2> /dev/null || true'
  for f in $W/nm7/*.txt; do awk -v m=$(basename $f .txt) '{s=$NF; sub(/^_/,"",s); k=$(NF-1); print m "\t" (k=="U"?"U":(k=="W"||k=="w"?"W":"D")) "\t" s}' $f; done > $W/syms.tsv
  rm -rf $W/nm7; python3 -I $T/layoutmap.py $W/layout $W/layout/map.json
}
fp35fields() {
  llvm-objdump-18 --arch=arm64 -d --no-show-raw-insn --section=__text $F/fp35dbg_arm64 |
    awk -F'\t' '/^[0-9a-f]+ <.*>:$/{s=$0; sub(/^[0-9a-f]+ </,"",s); sub(/>:$/,"",s); print s ":"; next}
      /^[0-9a-f]+:/{a=$1; gsub(/ /,"",a); r=$3; if($2=="bl" && match(r,/<.*>$/)){t=substr(r,RSTART+1,RLENGTH-2); if(t !~ /\+0x[0-9a-f]+$/) r=t} print a "\t" $2 "\t" r; next}' > $F/dbg_a64.s
  python3 -I $T/fp35fields.py $F/dbg_a64.s $W/layout $F/fp35fields.json
  python3 -I $T/fieldmatch.py $W/fielduse $F/fp35fields.json $F/fieldmap.json
  python3 -I $T/fp35fields.py $F/dbg_a64.s $W/layout $F/fp35fields2.json --types $W/types --fieldmap $F/fieldmap.json
  python3 -I $T/fieldmatch.py $W/fielduse $F/fp35fields2.json $F/fieldmap2.json
}
fp35lift() {
  clang++ -O1 -std=c++17 $(llvm-config-18 --cxxflags) $T/fp35lift.cpp -o $F/fp35lift $(llvm-config-18 --ldflags --libs all --system-libs)
  echo _ZN10CorePlayer15HandleDoActionsEb > $F/roots0.txt; rm -f $F/fp35.bc
  (cd $F && python3 -I $T/fp35tables.py ./fp35lift fp35dbg_arm64 $W/bc7 . roots0.txt 30)
  mkdir -p $W/fp35; cp $F/fp35.bc $W/fp35/
  python3 -I $T/fp35global.py $F/fp35dbg_arm64 $W/fp35/global.swf
  python3 -I $T/fp35settings.py $F/fp35dbg_arm64 $W/fp35/settings.swf
}
jit() { FORCE=1 bash $R/airwasm/jit/build_jit.sh $W; }
player() { REARCHIVE=1 bash $R/airwasm/player/build.sh $W; bash $R/airwasm/player/release.sh $W; }
playernt() { bash $R/airwasm/player/variant.sh $W nt; }

redo "plugins retarget" $T/{FreezeLayout,AsmFix,ObjcLower,GcSpill,ThreadCoro,TraceFn,LayoutDump,FieldUse}.cpp $T/{A64Graft.h,retarget.sh,asmonly.txt,nospill.txt,interpsplit.py,textdraw.py}
redo retarget $T/{irpatch,weaken}.txt
redo "avmplus jit" $R/airwasm/avmplus-air32.patch
redo jit $R/airwasm/jit/{build_jit.sh,airjit.cpp,wasmback.cpp,jitstubs.cpp} $T/jitprep.py
redo ffmpeg $R/airwasm/ff/ffmpeg.patch $R/airwasm/player/build_ff.sh
redo fp35lift $T/{fp35lift.cpp,fp35tables.py,fp35global.py,fp35settings.py}
step sdk "downloading the AIR SDK (Adobe) and checking it"
step avmplus "getting avmplus"
step plugins "building the LLVM passes"
step unpack "unpacking AIR's bitcode"
step vp6c "taking VP6's C routines from the arm64 slice"
step ffmpeg "building FFmpeg's H.264, AAC and MP3 decoders"
step gcsafe "finding functions that never collect garbage"
step retarget "retargeting 1134 modules to wasm (the long step)"
if [ -n "$FP35" ] && [ ! -f $F/fp35dbg_arm64 ]; then rm -f $B/done/{player,playernt}; fi   # added later: link again
if [ -n "$FP35" ] || [ -f $F/fp35dbg_arm64 ]; then
  step fp35app "reading Flash Player 35"
  step airfacts "collecting AIR's layouts and types"
  step fp35fields "matching Flash Player 35's fields to AIR's"
  step fp35lift "lifting AVM1"
else
  say "note: no --fp35, so this player runs ActionScript 3 movies only (AS1/AS2 movies will not run)"
fi
step jit "building the ActionScript 3 JIT"
rm -f $B/done/player; step player "linking and optimising the player"
[ -z "$NT" ] || { rm -f $B/done/playernt; step playernt "building the player without tail calls"; }
bash $T/../win7ding.sh $W/win7/ding.wav > $B/log/ding.txt 2>&1 || say "note: Windows 7's ding could not be fetched, About makes no sound"
AIR_WASM=$W/pl/air_player.opt.wasm AIR_WASM_NT=$W/v_nt/pl/air_player.opt.wasm SETTINGS_SWF=$W/fp35/settings.swf bash $R/tools/make_site.sh $B/reflashed-site.zip > $B/log/site.txt 2>&1 || { tail $B/log/site.txt; exit 1; }
grep note: $B/log/site.txt || true
say "done: $B/reflashed-site.zip (unzip it and serve the folder over HTTP; demo.html is the test page)"
echo "player: $W/pl/air_player.wasm   for the test commands: export W=$W"
