# HOWTO

How to build, test and put the player on a page. After the first sections it goes by session (59 and later), the numbers of
docs/NOTES.md. Sessions 1 to 58 were about the Flash Player 32 engine, removed in Session 70: their commands and scripts are
at commit 008201f.

`W` is the work directory (`~/air-build/w` after `tools/build_all.sh`; the examples say `/home/user/dl/air/w`).

## Build everything from scratch (start here)

Ubuntu 24.04, Node 18 or newer, about 7 GB of disk, network access to airdownload.adobe.com and github.com:

```bash
bash tools/build_all.sh --fp35 "/path/to/Flash Player Debugger.app"
```

`--fp35` is your own copy of Flash Player 35's macOS standalone Debugger (the .app, a zip of it, or the binary inside);
it holds the AS1/AS2 code. Without it the player is built with ActionScript 3 only, and you can add it later by running
the command again with `--fp35`. Everything goes to `~/air-build` (`--work <dir>` for another place), the result is
`~/air-build/reflashed-site.zip`. After a failure, fix the cause and run it again: finished steps are skipped (delete
`~/air-build/done/<step>` to redo one, e.g. `retarget` after changing irpatch.txt or a pass). Logs are in
`~/air-build/log`. The other commands in this file use `W`; the script prints its value for this build (`~/air-build/w`),
and `AVMPLUS=~/air-build/avmplus` is needed to rebuild the JIT.

Browser for the tests: any Playwright whose `chromium.launch()` works, or `CHROME=/path/to/chromium` (the
`/home/user/work/nodetools` and `/tmp/chromium` paths further down are one machine's scratch install).

## After a change

| Changed | Do |
|---|---|
| `web/`, `reflashed/web/` (JavaScript) | nothing: the tests serve the source files; `tools/make_site.sh` for the site |
| `reflashed/objc`, `reflashed/plat`, `reflashed/rt`, `tools/air/airstubs.py` | `REARCHIVE=1 bash reflashed/player/build.sh $W` |
| `reflashed/jit`, avmplus | delete the object in `$W/wj`, `bash reflashed/jit/build_jit.sh $W`, then `build.sh` as above |
| `tools/air/irpatch.txt`, `weaken.txt` | `GCSPILL_SAFE=$W/nogc_full.txt bash tools/air/retarget.sh $W/bc7/<module>.bc $W/wa` for each module named, look for `$W/wa/<module>.fail`, then `build.sh` |
| for release | `bash reflashed/player/release.sh $W`, `bash reflashed/player/variant.sh $W nt`, `bash tools/make_site.sh`, `bash tools/make_extension.sh` |

## Tests

`WASM=<player.wasm>` picks the player in all of them, `CHROME=<path>` the browser.

```bash
node reflashed/web/aircorpus.js                         # 45/45; again with QS='&jit=0'
(cd reflashed/web && node airtest.js st3dtri60.swf o.png)   # px [64,65,127,255]
(cd reflashed/web && INIT=../../tools/tests/eitest_init.js WAIT=7000 SETTLE=6500 node airtest.js eitest.swf)   # 14/14
QS='?test=1' node web/eltest.js                       # the element; PAGE=api: options, plug-in methods; PAGE=lcpage: LocalConnection
node reflashed/web/settingstest.js                      # also capturetest, filetest, keytest, pagetest
node tools/tests/leak.js                              # nothing left after destroy()
node tools/tests/adobe/run.js                         # traces against those recorded from Adobe's player
node tools/tests/fuzz.js 0 500 *.swf                  # damaged copies of movies: prints those that trap or hang
RUFFLE=<ruffle clone> OUT=res.json node reflashed/web/ruffle.js [regex]   # Ruffle's movies with Adobe's traces (about 4700)
```

`PAGE=swfpage QS='?swf=align.swf&w=600&h=400&salign=tl' STEPS='w:2000;s:out.png' node web/eltest.js | grep REPORT` plays one movie
in a page and walks through steps (wait, resize, right-click, screenshot).

Test movies: `tools/mkcorpus.sh [names]` builds `tools/tests/corpus/*.swf` from `tools/tests/corpus_src` (a green centre pixel is a
pass; red has the step in G and the error in B), `tools/mkhx.sh` those of `tools/tests/hx`, `python3 -I tools/as2gen.py` the AS2 ones.
Haxe sets `stage.align` to TOP_LEFT by itself: build alignment tests with `-D dontWaitStage` (first line `// defs=dontWaitStage`).

## On a page

docs/API.md has the options and methods. For site owners:

- The movie and what it loads come through the browser's `fetch`: another site's files need CORS headers there.
- Cookies are sent as in Flash; if the server's CORS answer does not allow that, a GET is repeated without them.
- For response headers of another site, the server has to list them in `Access-Control-Expose-Headers`.
- Headers that belong to the browser (Cookie, Host, Origin, Referer, User-Agent, ...) cannot be set by a movie.
- Sockets and RTMP need a WebSocket proxy (`tools/socketproxy.js`, Session 83).
- The player takes its size from the width and height attributes, else the style, else the replaced element, else the SWF.

## Session 59: AIR 32 bitcode retarget (study)

```bash
# needs llvm-18-dev; SDK zip from airdownload.adobe.com unpacked outside the repo
clang++ -shared -fPIC -O1 $(llvm-config-18 --cxxflags) tools/air/FreezeLayout.cpp -o tools/air/FreezeLayout.so
llvm-lipo-18 lib/aot/lib/libRuntimeInterpreter.arm-air.a -thin armv7 -output interp7.a
mkdir interp7 && (cd interp7 && llvm-ar-18 x ../interp7.a)
tools/air/extract.sh interp7 bc7            # __LLVM,__bitcode -> bc7/*.bc (+ .cmd)
mkdir w7 && ls bc7/*.bc | xargs -P4 -I{} tools/air/retarget.sh {} w7   # -> w7/*.o or *.fail
```

## Session 60: AIR merge study (boundary and layout checks)

```bash
# after Session 59's extract (bc7/ = armv7 interpreter bitcode)
mkdir nm && for b in bc7/*.bc; do llvm-nm-18 $b > nm/$(basename $b .bc).txt; done
python3 -I tools/air/modsyms.py nm syms.json
mkdir ir && ls bc7/*.bc | xargs -P4 -I{} sh -c 'python3 -I tools/air/irscan.py {} ir/$(basename {} .bc).json'
python3 -I tools/air/boundary.py .          # VM / glue / runtime call and layout counts
# Android x86 build with symbols: runtimes/air/android/device/x86/Runtime.apk -> lib/x86/libCore.so
tools/air/xdis.sh libCore.so 'avmplus::VTable::VTable\('     # disassemble by demangled name
objdump -d --no-show-raw-insn -M intel libCore.so > /tmp/x86full.txt
# HMAOT VM modules -> ARM asm (hmasm/*.s), then per-function offset comparison
python3 -I tools/air/layoutcmp.py hmasm /tmp/x86full.txt
```
```bash
# avmplus (github.com/adobe/avmplus) layouts vs AIR's air-fields (paths inside avmplus_cc.sh are this container's)
python3 -I tools/air/fieldsdump.py <sdk>/lib/aot/lib/air-fields.arm-air.txt tools/air/avmplus_cc.sh -DAVMFEATURE_JIT=0 -DAVMFEATURE_AOT=1 -DAVMFEATURE_HALFMOON_AOT_RUNTIME=1
```

## Session 61: AIR engine on wasm (reflashed/)

```bash
# avmplus at the pinned commit, patched to AIR's layouts (outside the repo)
git clone https://github.com/adobe/avmplus /home/user/airsrc/avmplus && (cd /home/user/airsrc/avmplus && git checkout 858d034 && git apply $OLDPWD/reflashed/avmplus-air32.patch)
clang++ -shared -fPIC -O1 $(llvm-config-18 --cxxflags) tools/air/FreezeLayout.cpp -o tools/air/FreezeLayout.so
# W = work dir with bc7/ (Session 59 extract of libRuntimeInterpreter armv7) and vmset_i.txt (module list)
mkdir $W/wi && cat $W/vmset_i.txt | xargs -P4 -I{} bash tools/air/retarget.sh $W/bc7/{}.bc $W/wi
reflashed/build.sh $W                         # -> $W/air.wasm
python3 -I tools/air/abc_tests.py /tmp/abct # test and benchmark ABC files
node reflashed/run.mjs $W/air.wasm /tmp/abct/t_add.abc /tmp/abct/b_intloop.abc
# native i386 reference from the same IR
mkdir $W/ni && cat $W/vmset_i.txt | xargs -P4 -I{} bash tools/air/retarget_native.sh $W/bc7/{}.bc $W/ni
reflashed/build_native.sh $W && $W/air_native /tmp/abct/b_intloop.abc
# layout checks after changing the patch or avmcfg
python3 -I tools/air/forcelayout.py <ir-ll-dir> reflashed/hcc.sh /tmp/force.cpp
reflashed/hcc.sh /tmp/force.cpp -fsyntax-only -Xclang -fno-access-control -Xclang -fdump-record-layouts > /tmp/force.dump
python3 -I tools/air/layoutcheck.py <ir-ll-dir> /tmp/force.dump
python3 -I tools/air/vtcheck.py <ir-ll-dir> reflashed/hcc.sh avmplus::AvmCore avmplus::Toplevel
```

## Session 62: JIT build and tests (reflashed/jit)

```bash
clang++ -shared -fPIC -O1 $(llvm-config-18 --cxxflags) tools/air/GcSpill.cpp -o tools/air/GcSpill.so
reflashed/rebuild_all.sh $W              # retarget AIR modules (with gc-spill), JIT modules, link air.wasm and airj.wasm
reflashed/jit/build_jit.sh $W            # JIT modules only (incremental); then: JIT=1 OUT=$W/airj.wasm reflashed/build.sh $W
python3 -I tools/air/abc_tests.py /tmp/abct
node reflashed/run.mjs $W/airj.wasm /tmp/abct/b_fnloop.abc   # env: AIRJIT=0 (interpreter only), AIRJIT_ALL=1 (JIT all
                                                           # builtins first), AIRJIT_TRACE=1, AIR_GC_MODE=2 (GC at every
                                                           # allocation), AIRJIT_DUMP=x.wasm (save a rejected module)
python3 -I tools/air/jitlayoutdiff.py /tmp/force_i.dump /tmp/force_jit.dump   # layouts: interpreter vs JIT headers
```
```bash
# Haxe-built JIT tests (apt-get install haxe): each tests/*.hx has class Main { static function run():String }
reflashed/tests/run.sh $W/airj.wasm                 # JIT off vs on must match; GREEDY=1 adds a run with GC at every allocation
# Haxe ABC loads in the bare VM after tools/air/abcrebase.py points flash.* classes at Object (no player classes yet);
# Haxe features that need flash.Boot's player side (throw, {a:1} literals, Bool/UInt to String) fail in both modes.
```

## Session 63: full retarget, arm64 grafts, Objective-C runtime
```bash
W=/home/user/dl/air/w
# arm64 slice (fat archive) -> $W/a64/bc; retarget.sh picks it up automatically (AIR_A64 overrides the dir)
llvm-lipo-18 $SDK/lib/aot/lib/libRuntimeInterpreter.arm-air.a -thin arm64 -output $W/a64/lib.a
mkdir -p $W/a64/o && (cd $W/a64/o && llvm-ar-18 x ../lib.a) && tools/air/extract.sh $W/a64/o $W/a64/bc
# pass plugins
for p in AsmFix ObjcLower; do clang++-18 -shared -fPIC -O1 $(llvm-config-18 --cxxflags) tools/air/$p.cpp -o tools/air/$p.so; done
# all modules -> $W/wa (log per module: grafts, traps, objc-lower counts)
ls $W/bc7/*.bc | GCSPILL_SAFE=$W/nogc_full.txt xargs -P4 -I{} bash tools/air/retarget.sh {} $W/wa
grep -h "trap id" $W/wa/*.log      # should list only *_NEON functions and CTPlayer::ComputeStackBase
# player link (archive semantics; ObjC modules forced in)
llvm-ar-18 rcs $W/pl/libair.a $(ls $W/wa/*.o | grep -v "sqlite3_all\|/MMgcPortMac.o\|/MacPortUtils.o")
clang --target=wasm32 -O2 -ffreestanding -nostdlib -fno-builtin-malloc -c reflashed/objc/objc.c -o $W/pl/objc.o
```

## Session 64: AIR player in the browser
```bash
W=/home/user/dl/air/w
# pass plugins (TraceFn is a debugging aid)
for p in AsmFix ObjcLower TraceFn; do clang++-18 -shared -fPIC -O1 $(llvm-config-18 --cxxflags) tools/air/$p.cpp -o tools/air/$p.so; done
# one module again (e.g. after an AsmFix change); REARCHIVE=1 rebuilds pl/libair.a
bash tools/air/retarget.sh $W/bc7/CTPlayer.bc $W/wa
# the player: framework ObjC (reflashed/objc/fw), plat/, generated GL entry points, stubs, link -> $W/pl/air_player.wasm
REARCHIVE=1 bash reflashed/player/build.sh $W
# headless boot on a mock WebGL2 (GL call counts); TRACE=1 first ObjC send per class/selector, TRACE=2 every send,
# VFSTRACE=1 missing paths, STACK=1 stack on failure
node reflashed/player/run.mjs $W/pl/air_player.wasm tools/tests/st3dtri60.swf 2000
# C++ function-entry trace: retarget a module with AIR_TRACE=<regex>, rebuild, run (TRACEN=n first n, TRACEAFTER=ms all later)
AIR_TRACE='_ZN10CorePlayer' bash tools/air/retarget.sh $W/bc7/splayer.bc $W/wa
# Chromium (scratch install; HOWTO note above): /home/user/work/nodetools + /tmp/chromium
NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium node reflashed/web/airtest.js st3dtri60.swf out.png
#   prints the stage pixel at PX (default 160,120, top-left coords); QS='&gllog=1' GLLOG=1 dumps GL calls; LOG=1 page log
```
- Page: reflashed/web/air.html?swf=<url> (air.js boots air_player.wasm with airhost.js + airgl.js + ../../web/gles2.js on WebGL2).
- AIR's iOS launcher reads the descriptor from Info.plist keys (CTInitialWindowContent, CTNamespaceURI, renderMode, ...), as ADT writes them; airhost.js bundle() writes them, plus UILaunchStoryboardName (without it the launch orientation is 0 and AIR rotates the stage to portrait).

## Session 65: AIR player FPS, keys, error tracing

```bash
export NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium
# FPS (presents per 5 s), keys at given times, screenshots
TESTDIR=/home/user/work/swf_user QS='&test=1' PERF=75000 KEYS="20000:Enter,40000:Enter" SHOTS="30000,74000" \
  node reflashed/web/airfps.js sm64.swf /tmp/sm      # -> /tmp/sm_30s.png ...
# every error the engine throws / uncaught errors: page query jittrace=4 (LOG=1 prints the page log)
TESTDIR=... QS='&jittrace=4' LOG=1 node reflashed/web/airfps.js x.swf
# player without the JIT
NOJIT=1 bash reflashed/player/build.sh $W
# IR patches per module (tools/air/irpatch.txt) apply on retarget; after editing, retarget that module and REARCHIVE=1
```

## Session 66: ExternalInterface, LocalConnection, FlashVars, AVM1 field matching

```bash
cd reflashed/web; export NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium
INIT=../../tools/tests/eitest_init.js WAIT=7000 SETTLE=6500 node airtest.js eitest.swf     # EITEST DONE 14/14
INIT=../../tools/tests/eitest_init.js WAIT=7000 SETTLE=6500 node airtest.js lctest.swf     # both roles, got=1
# LocalConnection between tabs (receiver page + sender page, page query &lctrace=1 logs block syncs)
INIT=../../tools/tests/eitest_init.js WAIT=12000 SETTLE=11000 QS='&flashvars=role%3Drecv' \
  PAGE2='lctest.swf&flashvars=role%3Dsend' node airtest.js lctest.swf                     # recv got=1, send status
# link map of the player
LINKMAP=1 bash reflashed/player/build.sh $W     # -> $W/pl/air_player.map
# AVM1 field matching (FP35 Debugger arm64 slice in $FP; outputs are data, not committed)
T=tools/air; for s in LayoutDump FieldUse; do clang++ -shared -fPIC -O1 $(llvm-config-18 --cxxflags) $T/$s.cpp -o $T/$s.so; done
ls $W/bc7/*.bc | xargs -P8 -I{} sh -c 'b=$(basename {} .bc); opt-18 -load-pass-plugin=$T/LayoutDump.so -passes=layout-dump -disable-output {} > $W/layout/v7/$b.txt'   # same for a64/bc -> layout/a64
ls $W/bc7/*.bc | xargs -P8 -I{} sh -c 'b=$(basename {} .bc); opt-18 -load-pass-plugin=$T/FieldUse.so -passes=field-use -disable-output {} > $W/fielduse/$b.txt'
ls $W/bc7/*.bc | xargs -P8 -I{} sh -c 'b=$(basename {} .bc); llvm-dis-14 {} -o - | grep -E "^(define|declare) |^%[^ ]+ = type " > $W/types/$b.txt'
llvm-objdump-18 --arch=arm64 -d --no-show-raw-insn --section=__text "$FP" > $D/dbg_a64.s
python3 -I $T/fp35fields.py $D/dbg_a64.s $W/layout $D/fp35fields.json [--types $W/types --fieldmap $D/fieldmap.json]
python3 -I $T/fieldmatch.py $W/fielduse $D/fp35fields.json $D/fieldmap.json $D/closure.txt
```

## Session 67: AVM1 lifted from FP35 (fp35lift)

```bash
# fp35lift: source in tools/air/fp35lift.cpp; its inputs and outputs (FP35 data) stay in /home/user/work/fp35lift
clang++ -O1 -std=c++17 $(llvm-config-18 --cxxflags) $REPO/tools/air/fp35lift.cpp -o fp35lift $(llvm-config-18 --ldflags --libs all --system-libs)
llvm-lipo-18 "$FP" -thin arm64 -output fp35dbg_arm64        # FP35 Debugger, arm64 slice
# the table: runs fp35lift until the lift is clean; writes fp35.tsv, fp35lift.log, fp35.bc in the work dir
#   roots0.txt holds the root functions (here _ZN10CorePlayer15HandleDoActionsEb); FP35DBG='Type+0xoff' traces one row
cd /home/user/work/fp35lift && W=/home/user/dl/air/w python3 -I $REPO/tools/air/fp35tables.py ./fp35lift fp35dbg_arm64 $W/bc7 . roots0.txt 30
cp fp35.bc $W/fp35/fp35.bc && bash $REPO/reflashed/player/build.sh $W      # lifted code + MMgc bridge go in
# AVM1 smoke tests (green = right, t_false red)
python3 -I tools/avm1smoke.py
cd reflashed/web && for t in t_true t_false t_eq t_add t_var t_lt t_str; do TESTDIR=../../tools/tests/avm1 node airtest.js $t.swf /tmp/$t.png | grep px; done
# a wasm stack for an error: page query &stack=1 (QS='&stack=1' LOG=1 with airtest.js)
```

## Session 68: AIR player: menus, storage, speed, packaging

```bash
W=/home/user/dl/air/w; export NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium
python3 -I tools/air/fp35global.py /home/user/work/fp35lift/fp35dbg_arm64 $W/fp35/global.swf   # FP35's AS2 setup movie (data)
# retarget: AIR_OPT (default O2, empty = off) and AIR_NEON (default 1) apply to every module; full run:
ls $W/bc7/*.bc | GCSPILL_SAFE=$W/nogc_full.txt xargs -P4 -I{} bash tools/air/retarget.sh {} $W/wa
REARCHIVE=1 bash reflashed/player/build.sh $W && bash reflashed/player/release.sh $W     # pl/air_player.opt.wasm(.br)
# airtest.js additions (from reflashed/web or with the path):
#   CLICK=x,y,right MENUPICK=<label>   right-click, print the menu, pick an item
#   WHEEL=x,y,deltaY   KEYAT=20:Enter,40:Enter   RELOAD=1 (SharedObjects come back)   PAGESHOT=file.png
#   PERF=ms [WARM=ms] [PROF=x.cpuprofile -> python3 -I tools/cpuprof.py x.cpuprofile]   MEMLOG=ms,n
#   page query: &jit=0, &glerrors, &nostore, &stack=N
TESTDIR=/home/user/work/swf_user KEYAT=20:Enter,40:Enter WARM=10000 PERF=15000 node reflashed/web/airtest.js sm64.swf x.png
TESTDIR=/home/user/work/swf_user MEMLOG=10000,6 node reflashed/web/airtest.js sm64.swf x.png
# the element with the AIR engine: window.Reflashed = { config: { engine: 'air' } } or ?engine=air;
# REFLASHED_WASM=$W/pl/air_player.opt.wasm tools/make_site.sh adds it to the site
```

## Session 69: rebuilding the AIR player in a new workspace

**`tools/build_all.sh` now does all of this in one command (Session 79);** the steps below are what it runs.

```bash
REPO=$PWD W=/home/user/dl/air/w FP35=/home/user/work/fp35lift
apt-get install -y llvm-18-dev llvm-14 binaryen && python3 -m pip install brotli     # llvm-dis-14: typed-pointer IR
curl -LO https://airdownload.adobe.com/air/win/download/32.0/AIRSDK_Compiler.zip      # sha256 0a1fc18e...d28c (Session 59)
unzip AIRSDK_Compiler.zip lib/aot/lib/libRuntimeInterpreter.arm-air.a -d sdk; L=sdk/lib/aot/lib/libRuntimeInterpreter.arm-air.a
for p in FreezeLayout AsmFix ObjcLower GcSpill TraceFn LayoutDump FieldUse; do clang++ -shared -fPIC -O1 $(llvm-config-18 --cxxflags) tools/air/$p.cpp -o tools/air/$p.so; done
llvm-lipo-18 $L -thin armv7 -output $W/interp7.a && mkdir -p $W/i7o && (cd $W/i7o && llvm-ar-18 x ../interp7.a) && tools/air/extract.sh $W/i7o $W/bc7
llvm-lipo-18 $L -thin arm64 -output $W/a64/lib.a && mkdir -p $W/a64/o && (cd $W/a64/o && llvm-ar-18 x ../lib.a) && tools/air/extract.sh $W/a64/o $W/a64/bc
# GC-safety list: gcgraph.py over the first retarget stage of every module (opt with arm-asm-fix,objc-lower,freeze-layout,
# lowerinvoke,simplifycfg -> $W/ill_full/*.bc, as in retarget.sh); externals that call back into the engine
# (CFRunLoopRun, AudioQueue*, qsort, bsearch, CFDictionaryApplyFunction, CFRelease, UIApplicationMain, atexit, __cxa_*) left
# out of --safe-ext so their callers count as collecting
python3 -I tools/air/gcgraph.py $W/nogc_full.txt $W/ill_full --safe-ext safeext.txt
ls $W/bc7/*.bc | GCSPILL_SAFE=$W/nogc_full.txt xargs -P4 -I{} bash tools/air/retarget.sh {} $W/wa   # ~10 min, 4 cores
# avmplus for the JIT (Session 61), then the FP35 AVM1 lift (user's Flash Player 35.0.0.60 Debugger.app, arm64 slice)
llvm-objdump-18 --arch=arm64 -d --no-show-raw-insn --section=__text $FP35/fp35dbg_arm64 > $FP35/dbg_a64.s
#   then rewrite it to the format the parsers read: "<sym>:" headers without address -> "sym:"; "  addr:  \top\targs" -> "addr:\top\targs";
#   "bl\t0x... <sym>" (no +offset) -> "bl\tsym"
# $W/layout/{v7,a64}, $W/fielduse, $W/types as in Session 66; FP35 fields in two rounds:
python3 -I tools/air/fp35fields.py $FP35/dbg_a64.s $W/layout $FP35/fp35fields.json && python3 -I tools/air/fieldmatch.py $W/fielduse $FP35/fp35fields.json $FP35/fieldmap.json
python3 -I tools/air/fp35fields.py $FP35/dbg_a64.s $W/layout $FP35/fp35fields2.json --types $W/types --fieldmap $FP35/fieldmap.json
python3 -I tools/air/fieldmatch.py $W/fielduse $FP35/fp35fields2.json $FP35/fieldmap2.json        # 2,141 classes, 9,686 fields
# fp35tables.py also reads: $W/syms.tsv (module<TAB>D|W<TAB>symbol without the Mach-O "_", from llvm-nm of bc7),
# $W/layout/map.json (tools/air/layoutmap.py $W/layout $W/layout/map.json), $W/vtables/<module>.txt (the @_ZTV lines of llvm-dis-14)
echo _ZN10CorePlayer15HandleDoActionsEb > $FP35/roots0.txt
(cd $FP35 && python3 -I $REPO/tools/air/fp35tables.py ./fp35lift fp35dbg_arm64 $W/bc7 . roots0.txt 30)   # 230 functions
mkdir -p $W/fp35 && cp $FP35/fp35.bc $W/fp35/ && python3 -I tools/air/fp35global.py $FP35/fp35dbg_arm64 $W/fp35/global.swf
REARCHIVE=1 bash reflashed/player/build.sh $W && bash reflashed/player/release.sh $W      # builds the JIT first if $W/wj is empty
NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium node reflashed/web/aircorpus.js      # 41/41
```
- The JIT is always linked (NOJIT=1 to leave it out); pages turn it off with `?jit=0`.
- JIT debugging of "function signature mismatch": record the target and `ci->_typesig` before each indirect call in
  wasmback.cpp (store into spare airjit_wstats slots), read them from the page, map the table index to a name.

## Session 70: AIR only

```bash
# the site (AIR engine only): needs the release player from reflashed/player/release.sh
bash tools/make_site.sh /tmp/reflashed-site.zip      # unzip, then: python3 serve.py 8080 in reflashed-site/
# <reflashed-player> API tests (web/eltest.js serves the site layout from the source tree; AIRW / WASM pick the player)
QS='?test=1' node web/eltest.js                       # every check ok (test=1: preserveDrawingBuffer for the probes)
PAGE=lcpage QS='?test=1' node web/eltest.js
```

## Session 71: Settings movie

```bash
# FP35's own Settings movie (Adobe data: work directory only); make_site.sh copies it into site/assets/
python3 -I tools/air/fp35settings.py /home/user/work/fp35lift/fp35dbg_arm64 $W/fp35/settings.swf
# after changing tools/air/fp35/calls.tsv or plat/mmgc: regenerate the FP35 tables (Session 67), copy fp35.bc to $W/fp35,
# then REARCHIVE=1 bash reflashed/player/build.sh $W. After changing weaken.txt: retarget the module named there first.
```
- Sound-clock test: a suspended AudioContext resumed after 10 s must not leave a gap in presents (dojo-style movies
  with stream sound); compare the `presents` counter in `host.stats()` frame to frame.

## Session 72: two players (tail calls / none)

```bash
REARCHIVE=1 bash reflashed/player/build.sh $W && bash reflashed/player/release.sh $W   # air_player.wasm: tail calls
bash reflashed/player/variant.sh $W nt          # $W/v_nt/pl/air_player.opt.wasm: no tail calls (Chrome 95-111, Firefox 100-120, Safari)
bash tools/make_site.sh out.zip               # ships both (REFLASHED_WASM, REFLASHED_WASM_NT); reflashed.js picks by WebAssembly.validate
WASM=$W/v_nt/pl/air_player.wasm node reflashed/web/aircorpus.js                # corpus on the nt player
NOTAIL=1 WASM=/nonexistent QS='?test=1' node web/eltest.js                   # the polyfill must pick air_player_nt.wasm
wasm-dis $W/v_nt/pl/air_player.opt.wasm | grep -c return_call               # 0
```
- After changing a source, rebuild both players. Switching retarget flags by hand: delete `$W/pl/fw/*.o` (only
  rebuilt when the .m changes).

## Session 73: sandbox and loaderInfo.url

```bash
# after changing tools/air/irpatch.txt: retarget the modules it names in both players
for m in SecurityContext SystemSecurityGlue LoaderInfoGlue; do GCSPILL_SAFE=$W/nogc_full.txt bash tools/air/retarget.sh $W/bc7/$m.bc $W/wa; done
REARCHIVE=1 bash reflashed/player/build.sh $W && bash reflashed/player/release.sh $W && bash reflashed/player/variant.sh $W nt
node reflashed/web/aircorpus.js sec_sandbox       # sandboxType remote, allowDomain works, loaderInfo.url http
# a site-locked SWF as if served from its own site: Chromium --host-resolver-rules='MAP www.example.com:80 127.0.0.1:<port>'
```

## Session 74: SharedObjects

```bash
# after changing irpatch.txt / weaken.txt (sharedobject, privacyui, SecurityContext): retarget those modules, then both players
for m in sharedobject privacyui SecurityContext; do GCSPILL_SAFE=$W/nogc_full.txt bash tools/air/retarget.sh $W/bc7/$m.bc $W/wa; done
REARCHIVE=1 bash reflashed/player/build.sh $W && bash reflashed/player/release.sh $W && bash reflashed/player/variant.sh $W nt
node reflashed/web/aircorpus.js so_rules sharedobj          # Flash Player's SharedObject rules
# where saves go: QS='&verbose=1' LOG=1 node airtest.js x.swf | grep '\[vfs\] write'   (Documents/#SharedObjects/<random>/<host>/<path>/)
# a storage request by hand: the site, a movie that flushes > 100 KB, then Allow / Deny in the Settings movie
```

## Session 75: application domains, Flash Player's API

```bash
# after changing irpatch.txt (Runtime, CTContentPlayer, PlayerAvmCore): retarget those modules, then both players
for m in Runtime CTContentPlayer PlayerAvmCore; do echo $W/bc7/$m.bc; done | GCSPILL_SAFE=$W/nogc_full.txt xargs -P3 -I{} bash tools/air/retarget.sh {} $W/wa
REARCHIVE=1 bash reflashed/player/build.sh $W && bash reflashed/player/release.sh $W && bash reflashed/player/variant.sh $W nt
node reflashed/web/aircorpus.js app_domain api_surface
# the API diff: AIR (AbcData / PlayerAvmCore IR) against FP35 (Mach-O) at a SWF version; --plan prints airapi.py's tables
llvm-dis-18 $W/bc7/AbcData.bc -o /tmp/abcdata.ll; llvm-dis-18 $W/bc7/PlayerAvmCore.bc -o /tmp/pac.ll
python3 -I tools/air/apidiff.py /tmp/abcdata.ll /tmp/pac.ll /home/user/work/fp35lift/fp35dbg_arm64 --swf 32
python3 -I tools/air/apidiff.py --plan /tmp/abcdata.ll /tmp/pac.ll /home/user/work/fp35lift/fp35dbg_arm64
# the corpus without the JIT
QS='&jit=0' node reflashed/web/aircorpus.js
```


## Session 76: Settings panel, 3D bitmap speed, loading another SWF

```bash
# AIR_NEON now reaches AsmFix (retarget.sh exports it first); the modules with NEON paths:
for m in raster bmpfilters geom jdcolor jidctint mcbmpcache; do echo $W/bc7/$m.bc; done | GCSPILL_SAFE=$W/nogc_full.txt xargs -P4 -I{} bash tools/air/retarget.sh {} $W/wa
REARCHIVE=1 bash reflashed/player/build.sh $W && bash reflashed/player/release.sh $W && bash reflashed/player/variant.sh $W nt
# frame cost and a profile; DPR=2 runs the page at devicePixelRatio 2 (airtest.js)
TESTDIR=<dir> WARM=8000 PERF=8000 [DPR=2] [PROF=/tmp/x.cpuprofile] node reflashed/web/airtest.js rainbow.swf o.png
python3 -I tools/cpuprof.py /tmp/x.cpuprofile
# a C function of an AIR module replaced from reflashed/plat: rename it in irpatch.txt (define -> air_orig_X, plus a
# declare of the original name), write the original name in a plat/*.c file, retarget the module, build
# Settings panel: right-click > Settings... on <reflashed-player> at several sizes (the panel sits in the shadow root)
# Loading another SWF: site/index.html, pick files one after another with page.setInputFiles('#pick', f)
```

## Session 77: bug compatibility, stack in the throw trace

```bash
# after changing irpatch.txt's Runtime lines: retarget Runtime, build both players
GCSPILL_SAFE=$W/nogc_full.txt bash tools/air/retarget.sh $W/bc7/Runtime.bc $W/wa
REARCHIVE=1 bash reflashed/player/build.sh $W && bash reflashed/player/release.sh $W && bash reflashed/player/variant.sh $W nt
# every engine error with the ActionScript methods on the stack; several clicks (x,y,button,wait ms after;...)
TESTDIR=<dir> MOUSEAT=6000 CLICK='240,183,left,6000;150,230,left,8000;355,378,left,0' MOUSEWAIT=20000 WAIT=45000 \
  LOG=1 QS='&jittrace=4' node reflashed/web/airtest.js algorithmcrew_109.swf o.png
```

## Session 78: typing into an input field in a test

```bash
TESTDIR=<dir> MOUSEAT=20000 CLICK='275,242,left,4000;273,335,left,4000;300,150,left,1500' TYPE='Bob' WAIT=60000 SETTLE=500 \
  node reflashed/web/airtest.js stick-rpg.swf o.png
```

## Session 79: exactness tests, reference players

```bash
bash tools/tests/blurcmp.sh $W     # plat/blur.c against AIR's BoxBlurPass: 6000 random cases, same bytes; times
bash tools/tests/blitcmp.sh $W     # plat/blit.c against AIR's PixelBlit32Ato32: 20000 cases
# after changing irpatch.txt's lines for a module: retarget it, then REARCHIVE=1 build
apt-get install haxe; cd tools/tests/hx; haxe -main EditMenu -swf ../editmenu.swf -swf-version 11.8 -swf-header 320:240:30:ffffff
# tools/tests/editmenu.swf: right-click each field (the first gives focus, the next opens the Edit menu);
# tools/tests/cursor.swf: Mouse.registerCursor, hide, show, unregister (one click each)

# Adobe's own projectors as the reference (not committed). Linux: libgtk2.0-0 and an X server (Xvfb) are enough.
# Windows under Wine, headless: wineserver needs a private runtime dir, else it dies at once
apt-get install -y --no-install-recommends wine wine32:i386 xvfb xdotool imagemagick     # after dpkg --add-architecture i386
mkdir -p -m 700 /run/user/0; Xvfb :77 -screen 0 1400x1100x24 &
XDG_RUNTIME_DIR=/run/user/0 WINEPREFIX=<dir> WINEARCH=win32 DISPLAY=:77 wine flashplayer_32_sa.exe 'Z:/path/movie.swf'
# drive it with xdotool, look with: import -window root shot.png
```

## Session 80: video

`build_all.sh` does these; by hand (apt: `make wasi-libc libclang-rt-18-dev-wasm32`):

```bash
git clone --depth 1 -b n7.1.1 https://github.com/FFmpeg/FFmpeg ffmpeg
bash reflashed/player/build_ff.sh ffmpeg $W     # H.264, AAC, MP3 -> $W/ff; applies reflashed/ff/ffmpeg.patch to the clone
bash tools/air/vp6c.sh $W                     # VP6's C routines from the arm64 slice -> $W/bc7/vp6c.bc
GCSPILL_SAFE=$W/nogc_full.txt bash tools/air/retarget.sh $W/bc7/vp6c.bc $W/wa
REARCHIVE=1 bash reflashed/player/build.sh $W
# to change the decoders: edit the clone, then: git -C ffmpeg diff > reflashed/ff/ffmpeg.patch
```

FFmpeg is LGPL 2.1 in this configuration (no GPL parts) and linked into the player: whoever hands out the built player
must keep to that licence (say so, and offer FFmpeg's source with ffmpeg.patch and a way to link a changed one).

Test clips for tools/tests/hx/{videoev,videoapi,stagevideo,videotex}.hx, next to the swf:

```bash
G="-f lavfi -i testsrc2=s=320x240:r=25:d=3 -f lavfi -i sine=f=440:r=44100:d=3 -map_metadata -1 -fflags +bitexact"
ffmpeg $G -c:v flv1 -g 12 -b:v 500k -c:a libmp3lame -b:a 64k a.flv
ffmpeg $G -c:v libx264 -g 25 -bf 2 -pix_fmt yuv420p -b:v 300k -c:a aac -b:a 64k b.flv
ffmpeg -i b.flv -c copy -movflags +faststart c.mp4
cd tools/tests/hx; cp videoev.hx /tmp/Videoev.hx     # Haxe wants the class name's capital
haxe -cp /tmp -main Videoev -swf videoev.swf -swf-version 32 -D swf-header=400:400:30:ffffff   # size and fps: the .hx file's first line
# VideoTransforms.hx plays p.flv; the tests leave their log in a SharedObject of the same name, as projectors have no trace
```

AS2: `tools/tests/avm1/{videosmooth,videoev}.as` are the first frame's script of a movie with a Video named `the_video`,
e.g. Ruffle's tests/tests/swfs/avm1/netstream_play_flv; JPEXS puts them in (the folder names matter):

```bash
mkdir -p in/scripts/frame_1; cp tools/tests/avm1/videosmooth.as in/scripts/frame_1/DoAction.as
java -jar ffdec-cli.jar -importScript netstream_play_flv/test.swf out.swf in      # next to a.flv, b.flv, c.mp4
# the projector with sound: pulseaudio with module-null-sink, and ~/.asoundrc: pcm.!default { type pulse }
```

## Session 81: H.264 in hardware

On by default where the browser has it. `?hwvideo=0` (or `Reflashed.config.hwVideo = false`) turns it off, `any` also takes
the browser's software decoder, for testing without a GPU. `player.host.videoStats` counts its streams and frames; the page log says
"[video] back to FFmpeg: <reason>" when it gave up. A clone of FFmpeg patched before this session must be reset first
(`git -C ffmpeg checkout .`), then `build_ff.sh` as above.

## Session 82: AIR against Flash Player

```bash
export CHROME=/opt/pw-browsers/chromium
node reflashed/web/keytest.js         # keys, focus, clipboard, input methods, hit areas (real browser events)
node reflashed/web/settingstest.js    # the Settings panel
node reflashed/web/filetest.js        # file dialogs: load, save, download, upload
node reflashed/web/pagetest.js        # links, allowScriptAccess, allowNetworking (alone: it waits on timers)
```

Ruffle's SWF tests hold what Adobe's players print. They need a clone of github.com/ruffle-rs/ruffle outside this repository:

```bash
RUFFLE=~/ruffle OUT=/tmp/r.json node reflashed/web/ruffle.js 'avm2/focus'     # no filter: all of them, some 15 minutes
```

Our own movies with Adobe's output beside them (geometry, maths, dates, recursion, Stage3D software mode, AS2 loading AS3):

```bash
node tools/tests/adobe/run.js               # V=1 prints the differences; build.sh rebuilds the movies (Haxe 4)
# with FFDEC=.../ffdec.jar build.sh rebuilds the as2stress movies too
```

The built-in ActionScript of the two players, by name and by code (the binary is Flash Player 35's arm64 debugger):

```bash
python3 -I tools/air/apidiff.py <AbcData.ll> <PlayerAvmCore.ll> <FP35 binary>
python3 -I tools/air/bodydiff.py $W/pl/lc/avmglue_abc.c <FP35 binary> avmglue
```

`tools/tests/airdiff.swf` and `clip.swf` print API behaviour; the `.txt` beside each is Adobe's projector's output (`drm` alone
differs on purpose). The movie's `trace()` reaches the page as `reflashed-trace` events with `Reflashed.config.trace = true` or
`?astrace` (off otherwise: release players do not trace).
`<embed>`'s `allowScriptAccess` and `allowNetworking` work as in Flash: a SWF from another site than the page needs
`allowScriptAccess="always"` for ExternalInterface, `javascript:` and `_self` links.

## Session 83: sockets, Workers, Stage3Ds, comparing with Adobe

A proxy for sockets (only what `--allow` names can be reached), and a player that uses it:

```bash
node tools/socketproxy.js --listen 8181 --allow 'game.example.com:9339,843' --origin https://mysite.example
```

`AIRPlayer.start(canvas, { socketProxy: 'ws://127.0.0.1:8181/{host}/{port}?tls={tls}' })`, or with websockify a list
`[{ host, port, proxyUrl }]`, as Ruffle has.

Test movies (haxe 4; the command for each is in its first lines): `tools/tests/workers`, `tools/tests/stage3ds`,
`tools/tests/fxbench` (times of blend modes and filters, to compare with Adobe's player). `tools/tests/adobe/run.js` runs small
movies against recorded Adobe output.

Ruffle's corpus: `RUFFLE=<clone> V=1 OUT=r.json node reflashed/web/ruffle.js [regex]`.

## Session 84: page parameters and the JavaScript API

Configuration and methods: docs/API.md. Test (wmode, base, scale, SetVariable, storage, ...):

```bash
PAGE=api QS='?test=1' SHOT=api.png node web/eltest.js
```

`tools/tests/src/pageapi.py` makes its movie, `tools/tests/pageapi.swf`.

## Session 85: the browser extension

```bash
bash tools/make_extension.sh [out]                                        # [out]/{chrome,firefox,chrome95,firefox115} and zips (default build/extension)
node tools/tests/extension/policy.js                                      # what a page may load through the extension
RUFFLE_JS=<unpacked npm @ruffle-rs/ruffle> node tools/tests/extension/run.js build/extension/chrome
DISPLAY=:77 FIREFOX=<firefox> RUFFLE_JS=... node tools/tests/extension/firefox.js build/extension/firefox   # Xvfb :77: headless Firefox had no WebGL; MARIONETTE=1 and .../firefox115 for Firefox 115
node tools/tests/menustyle.js                                             # the menu and windows on pages with hostile styles
node tools/tests/menuwin.js                                               # the menu and dialogs as windows: dragging, focus, text selection
```

`extension/README.md` says how it is built and what it may do.

## Session 86: camera and microphone

```bash
node reflashed/web/capturetest.js          # WASM=<player> SETTINGS_SWF=<settings.swf> SHOTS=<dir> ONLY=<part> V=1; Chromium's fake devices
DISPLAY=:77 FIREFOX=<firefox> node reflashed/web/captureff.js   # the device tabs in Firefox (its fake devices)
```

Its movie: `haxe -main Main -swf capture.swf -swf-version 11.8` from `tools/tests/hx/capture.hx` (copied to `Main.hx`).

## Session 87: memory

```bash
node tools/tests/leak.js [movie.swf ...]  # WASM=<player>: play and destroy() three times, nothing may stay
```

## Session 88: damaged files, H.264 publishing

```bash
WASM=$W/pl/air_player.opt.wasm node tools/tests/fuzz.js 0 500 *.swf                       # damaged movies; f<seed>.swf is kept when one traps or hangs
DATA=1 STACK=30 WASM=$W/pl/air_player.wasm node tools/tests/fuzz.js 0 500 *.png *.mp3 *.flv   # damaged files that a movie loads
WASM=$W/pl/air_player.opt.wasm node tools/tests/monkey.js 0 200 *.swf                     # random mouse, keyboard, wheel and resize input
# publishing: an RTMP server on port 19350 (node-media-server: { rtmp: { port: 19350 } }), ffmpeg, and
node tools/socketproxy.js --allow localhost:19350 &
node tools/tests/publish/run.js h264      # or main, nelly, speex; NOENC=1: a browser without VideoEncoder
```

`tools/tests/avm1/wheel.as` (put into a movie as in Session 80) prints what `onMouseWheel` gets.

## Session 89: vector shapes

```bash
cd tools/tests/rasterfuzz && haxe -main Main -swf /tmp/rasterfuzz.swf -swf-version 11.4 -D swf-use-doabc   # flashVars from=0&count=1500
haxe -main Tiles -swf /tmp/tiles.swf -swf-version 11.8       # times ordinary art, traces its checksum
bash tools/tests/blurcmp.sh $W                               # also the one-channel blur now
cd tools/tests/kids && haxe -main Kids -swf /tmp/kids.swf -swf-version 11.8   # removing many children: times, checksums of the order
```

`rasterfuzz.swf` traces `scene:checksum`; run it in two builds of the player and compare the sorted lines.
`kids.swf` traces times and one checksum per round of random adds, moves and removals; the checksums must not differ between builds.

## Session 91: the icon

```bash
NODE_PATH=$(npm root -g) node tools/icons.js      # extension/icons/*.png from reflashed.svg
```

## Session 92: Global Settings

```bash
NODE_PATH=$(npm root -g) node tools/tests/globalset.js [screenshots dir]     # the window of a site that brings the player itself
ONLY=global node tools/tests/extension/run.js <extension>/chrome             # the menu opens the extension's page (also in firefox.js)
```

After this session run `tools/air/fp35settings.py` again (build_all.sh does): the Settings panel's "?" needs the new settings.swf.

## Session 93: the start and loading screens

```bash
NODE_PATH=$(npm root -g) node tools/tests/startscreen.js [screenshots dir]
```

## Session 95: sound, VP6 and the ding

```bash
export NODE_PATH=$(npm root -g)
node tools/tests/soundtest.js                                         # hidden tab, blocked sound, a stopped clock (Chromium)
FIREFOX=/path/to/firefox DISPLAY=:0 node tools/tests/soundtest.js     # a real Firefox; WASM=<air_player_nt> for 115; needs a sound device
node tools/tests/vp6cmp.js movie.swf                                  # the VP6 decoder against FFmpeg, frame by frame
bash tools/win7ding.sh $W/win7/ding.wav                               # Windows 7's ding for About (build_all.sh does this)
```

## Session 96: old browsers, and a drag that leaves the player

```bash
export NODE_PATH=$(npm root -g)
node tools/tests/dragtest.js drag; node tools/tests/dragtest.js drag2     # AS3, AS2: each step against Adobe's Flash Player 32
SITE=<unzipped site> OUT=<dir> DISPLAY=:77 node tools/tests/browsers.js \
  "f100=/path/firefox --no-remote --profile {prof} {url}" "c95=/path/chrome --no-sandbox --user-data-dir={prof} --autoplay-policy=no-user-gesture-required {url}"
```

Old builds: archive.mozilla.org (with `distribution/policies.json` `DisableAppUpdate`), Chromium snapshots, Playwright's WebKit builds (`MiniBrowser --autoplay-policy=allow {url}`).

## Session 97: the extension in Chrome 95 to 111, smaller downloads

```bash
CHROME=/path/to/chrome-95..111 DISPLAY=:77 RUFFLE_JS=... node tools/tests/extension/oldchrome.js build/extension/chrome95   # one browser on a display: a covered window gets a frame a second
git -C <ffmpeg> checkout . && bash reflashed/player/build_ff.sh <ffmpeg> $W    # after a change of ffmpeg.patch: it is applied to clean sources only
```

The site has `.br` copies beside its scripts, tables and fonts. `serve.py` sends them; nginx does with `brotli_static on`, others send the plain files.

## Session 98: blending in older Firefox, Ruffle's API

- `node tools/tests/extension/run.js <out>/chrome` has pages for a site's own `fetch()` (`ONLY=archive`) and for `<ruffle-embed>`, `<video>` and YouTube (`ONLY=forms`).
- `reflashed/player/release.sh` needs `wasm-dis` (Binaryen, beside `wasm-opt`) and stops with "use a shuffle there" if a bitselect has a constant mask.
- A Firefox bug in optimised wasm shows from the start with `javascript.options.wasm_baselinejit` set to `false`.

## Session 99: the context menu against Flash's

```bash
node tools/tests/menus.js            # 50 right-clicks on 26 small movies (about a minute; needs python3, and haxe for the ActionScript 3 ones); menus.txt has what Flash shows
CLICK=230,230,right MENUPICK=Box TESTDIR=<dir> node reflashed/web/airtest.js x.swf out.png    # (in reflashed/web) prints a menu and chooses an item; HOLD=key+key:seconds holds keys
ONLY=ruffleopt RUFFLE_JS=... node tools/tests/extension/run.js build/extension/chrome       # Ruffle's options; ONLY=file: a movie from the computer
```
