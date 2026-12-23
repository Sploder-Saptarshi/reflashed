# HOWTO

**Session 70: the Flash Player 32 engine was removed.** Only the AIR engine is left (Sessions 59 and later; Session
69 rebuilds it from scratch; Session 70 below). The Flash 32 sections (up to Session 58) are kept as a record: their
scripts (build.sh, runtime/, tools/gen.py and the patchers, web/pp*.js, tools/corpus.js, tools/native ...) are at
commit 008201f, the last commit with them (`git checkout 008201f -- <path>`).

Paths: repo `/home/user/flash-wasm-recomp`, lifted C + wasm in `/home/user/work/gen32p` (G), rebased ELF
`/home/user/work/fp32/fp32.elf` (E, base 0x8000000) with `fp32.json`, original plugin
`/home/user/work/fp32/npapi/libflashplayer.so`.

## Build everything from scratch (start here)

Ubuntu 24.04, Node 18 or newer, about 7 GB of disk, network access to airdownload.adobe.com and github.com:

```bash
bash tools/build_all.sh --fp35 "/path/to/Flash Player Debugger.app"
```

`--fp35` is your own copy of Flash Player 35's macOS standalone Debugger (the .app, a zip of it, or the binary inside);
it holds the AS1/AS2 code. Without it the player is built with ActionScript 3 only, and you can add it later by running
the command again with `--fp35`. Everything goes to `~/air-build` (`--work <dir>` for another place), the result is
`~/air-build/flash-wasm-site.zip`. After a failure, fix the cause and run it again: finished steps are skipped (delete
`~/air-build/done/<step>` to redo one, e.g. `retarget` after changing irpatch.txt or a pass). Logs are in
`~/air-build/log`. The other commands in this file use `W`; the script prints its value for this build (`~/air-build/w`),
and `AVMPLUS=~/air-build/avmplus` is needed to rebuild the JIT.

Browser for the tests: any Playwright whose `chromium.launch()` works, or `CHROME=/path/to/chromium` (the
`/home/user/work/nodetools` and `/tmp/chromium` paths further down are one machine's scratch install).

## Build (incremental only, never a full recompile; never edit runtime/rt.h)
    ELF=/home/user/work/fp32/fp32.elf JOBS=4 ./build.sh /home/user/work/gen32p
Only changed chunks/shims are recompiled. A fresh lift: `python3 tools/gen.py $E $G` (~2.5 min lift, long compile);
it reads `tools/extra_entries.txt` so on-demand lifted functions survive.

## Run
    cd /home/user/work/gen32p
    WMODE=opaque RUN_SECS=5 node /home/user/flash-wasm-recomp/host/run.js flash.wasm /home/user/work/fp32/fp32.elf X.swf
Frame goes to `/tmp/frame.ppm` (host_present, 0xAARRGGBB pixels), log to stdout (use `> /tmp/run.log`).
`rt_dbg()` prints debug lines. Always wrap in `timeout` and tail.

## Iterate (lift missed indirect-call targets)
    SWF=/abs/x.swf tools/iter.sh 30     # run, find "TRAP: call_ind_miss @0x..", gen.py --add, rebuild, repeat
`gen.py --add` appends the address to tools/extra_entries.txt (commit it). ~30-60 s per iteration.
Run python from the repo dir (`/tmp/dis.py` shadows stdlib `dis`).

## Native reference (original plugin, i386, Xvfb, gdb)
Setup (once): i386 libs (`dpkg --add-architecture i386; apt-get install libgtk2.0-0:i386 libx11-6:i386 gdb gcc-multilib`),
Xvfb: `Xvfb :9 -screen 0 800x600x24 &`, export `DISPLAY=:9`.
Host: `tools/native/host.c` (gcc -m32 NPAPI host; dlopen's the plugin and gtk, NPP_New/SetWindow/NewStream/Write,
pumps the glib loop, then dumps the window with XGetImage to a PPM):
    gcc -m32 -g -O0 -o /tmp/nat/host2 tools/native/host.c -ldl /usr/lib/i386-linux-gnu/libX11.so.6
    DISPLAY=:9 WM=opaque NITER=500 /tmp/nat/host2 x.swf out.ppm
gdb: `DISPLAY=:9 WM=opaque gdb -batch -x cmds.gdb --args /tmp/nat/host2 x.swf` with
`set breakpoint pending on; b main; run; ` then break on the plugin address. Plugin is loaded at a random base:
get it from `info proc mappings` / `info sharedlibrary`. **rebased address = native addr - load base + 0x8000000**.
Example gdb scripts: `b gdk_draw_image` and print the GdkImage (see NOTES.md).

## Regression tests
    python3 tools/mktests.py     # writes tools/tests/{shapes,anim,as2,bitmap,text}.swf
    tools/mkhx.sh                # AS3 tests from tools/tests/hx/*.hx (apt-get install haxe)
    tools/native_ref.sh [names]  # regenerate native references tools/tests/*.ref.ppm
    tools/difftest.sh [names]    # wasm vs native, PASS/FAIL per test (tools/cmp.py, tolerance 2/255)

## Browser host
Files: web/index.html (`?swf=URL`, file input, URL box), web/player.js (FlashPlayer class: fetches flash.wasm, fp32.elf, fp32.json, got.json
from `assets/`, in-memory WASI incl. a virtual /etc/adobe/mms.cfg with AS3JIT=0, same NPAPI sequence as host/run.js, canvas via putImageData,
setTimeout tick loop). Input in windowless mode (default wmode=opaque) is sent as XEvent structs (ButtonPress/Release, MotionNotify,
KeyPress/Release) through NPP_HandleEvent; in wmode=window it goes through rt_gtk_input (GDK events).

Headless test (builds nothing, needs a built flash.wasm in GEN):

    cd web && GEN=/home/user/work/gen32p ELF_DIR=/home/user/work/fp32 node test.js

It serves assets, opens shapes.swf, as3.swf and click.swf in Chromium (Playwright), screenshots the canvas to docs/web-*.png and clicks
(100,100) in click.swf (red stage turns green in the click area; the test checks the pixel). Takes about 90 s.
Rebuild test SWFs: `python3 tools/mktests.py` (hand-built SWFs) and `tools/mkhx.sh` (AS3 via haxe).

## PPAPI player (FP 32.0.0.403, for Stage3D/WebGL)
Target dirs: ELF /home/user/work/pp403/pp.elf (+pp.json), gendir /home/user/work/gen_pp (lift ~4 min, needs ~9 GB RAM, run alone; full build ~8 min, incremental ~1.5 min).
- Regenerate PPB tables (needs the Pepper headers, see NOTES): `python3 -I tools/gen_ppb.py <ppapi/c dir> runtime/ppb_names.h host/gles2_sigs.json`.
- Build + run: `tools/pp.sh [swf]` (env WMODE=direct, RUN_SECS, NOBUILD=1; PPB_TRACE=1 logs handled PPB calls; GL_TRACE=1 logs GLES2 calls; RT_DBG=1 logs file opens).
- Missed indirect targets: `GEN_EXTRA=$PWD/tools/extra_entries_pp.txt G=/home/user/work/gen_pp ELF=/home/user/work/pp403/pp.elf WMODE=direct tools/iter.sh N`.
  Bulk lift of switch-table cases: `objdump -d --no-show-raw-insn -M intel -j .text pp.elf > /tmp/pp.dis; python3 -I tools/jt_scan.py /tmp/pp.dis pp.elf > /tmp/jt.txt` then `python3 tools/gen.py pp.elf gen_pp --add $(cat /tmp/jt.txt)` (filter to instruction boundaries first).
- Full switch-table scan (capstone, ~80 s): `python3 -I tools/jt_scan2.py /home/user/work/pp403/pp.elf > /tmp/jt3.txt`, then `GEN_EXTRA=$PWD/tools/extra_entries_pp.txt python3 tools/gen.py /home/user/work/pp403/pp.elf /home/user/work/gen_pp --add @/tmp/jt3.txt` (@file accepted) and rebuild incrementally.
- Browser: `node web/pptest.js st3d.swf docs/pp-st3d.png` (GEN=/home/user/work/gen_pp ELF_DIR=/home/user/work/pp403); serves web/pp.html (PepperPlayer, WebGL canvas).

## PPAPI JSPI runs (session 6)
Use node 24: `NODE="/home/user/work/node24/node_modules/node/bin/node --wasm-stack-switching-stack-size=131072 --liftoff-only --stack-size=60000"` (default in tools/pp.sh). Options: NODOC=1, PPURL=, PPPAGE=, DUMPAT=addr,addr, TRACE_RING=1 (/tmp/ring.txt), JDBG=1 (block/wake log), RUN_SECS, NOBUILD=1.

- `gen.py --add @file`: the file must be ONE comma-separated line. Incremental lift of a miss: `GEN_EXTRA=$PWD/tools/extra_entries_pp.txt python3 tools/gen.py <elf> <gen> --add <hex>` (<1 s) then `tools/pp.sh`. PPAPI GOT base is 0x8f12ff4.
- Debug-print from a lifted chunk: add `extern void rt_dbg(unsigned,unsigned,unsigned);` and `rt_dbg(tag,a,b);` (log line `dbg <hex>`) to gen_pp/chunk_XXXXX.c, rerun tools/pp.sh (rebuilds it); restore the chunk afterwards.

## PPAPI browser run with Stage3D (session 9)
`node web/pptest.js st3d.swf docs/pp-st3d.png` (also st3dd.swf diagnostic, st3dtri.swf AGAL triangle; GEN/ELF_DIR default to gen_pp/pp403). Needs Chromium with JSPI (Playwright's 158 works).
Env: WAIT=ms, PPB_TRACE=1, GLLOG=1, GLSRC=1, QS='&glerr=1'. Output lines `px:` (center pixel via readPixels) and `canvas:`; `[page] [L] ...` is the plugin log. Rebuild test SWFs:
`haxe -swf out.swf -main Main -swf-version 11.8 -D swf-header=320:240:12:ffffff` on tools/tests/hx/*.hx (mkhx.sh uses version 11; use 11.8 for Stage3D). Misses: lift with
`GEN_EXTRA=$PWD/tools/extra_entries_pp.txt python3 tools/gen.py <pp.elf> <gen_pp> --add <addr>` then `ELF=... ./build.sh <gen_pp>` (about 3 min wasm link).

## PPAPI release build + input (session 10)
`tools/pp_release.sh` (env SRC=gen_pp DST=gen_ppr OPT=1 for wasm-opt -Oz): copies the dev gendir (objects included), links with minimal exports + strip, prints gzip -9 and brotli sizes (needs `pip install brotli`).
Test the release: `GEN=/home/user/work/gen_ppr node web/pptest.js st3d.swf out.png` (also st3dtri, st3dtex, st3ddepth, click, key). pptest env: `CLICK=100,100 KEYS=b CLICKWAIT=8000 PX="x,y;x,y"` (top-left coords).
New test SWFs: st3dtex.swf, st3ddepth.swf from tools/tests/hx (`haxe -swf out.swf -main Main -swf-version 11.8 -D swf-header=320:240:12:ffffff`). Serve the release with `Content-Encoding: br` (12.9 MB).
Note: tool-runner shells in this environment background any command after about 1 s; redirect output to a file and poll.

## PPAPI audio, perf, size (session 11)
- Audio: `AUDIO_WAV=/tmp/a.wav AUDIO_DBG=1 RUN_SECS=15 tools/pp.sh $PWD/tools/tests/tone.swf; python3 -I tools/wavchk.py /tmp/a.wav` (RMS, peak, zero-crossing Hz). Browser: `AUDIO=1 node web/pptest.js tone.swf out.png` prints an `audio:` line (rms/peak/hz of the WebAudio buffers).
- Perf: `GEN=/home/user/work/gen_ppr WAIT=15000 PERF=20000 node web/pptest.js perf.swf o.png` prints `perf: {fps, meanMs, p50, p95, max}` (SwapBuffers cadence); add `PROF=/tmp/x.cpuprofile` (use GEN=gen_pp for names) and `python3 -I tools/cpuprof.py /tmp/x.cpuprofile`.
- Settings panel perf (Session 47): `WAIT=5000 RCLICK=200,150 MENUCLICK='Settings...' MENUWAIT=3000 PERFLATE=1 PERF=5000 node web/pptest.js perf.swf o.png` measures fps with the panel open (PERFLATE = after RCLICK/MENUCLICK); `SEQ='r:200,150;m:Settings...;s:a.png;c:237,180'` scripts right-click/menu/click/screenshot steps. Hot-function names in profiles can be checked by wasm func index = imports(60) + code body index.
- Release: `WOPT=1 PACK=1 tools/pp_release.sh` (link + wasm-opt -O1 + strip, ~7 min incremental; PACK writes flash.opt.wasm.br q11 and .gz). Serve with `GEN=/home/user/work/gen_ppr node web/serve_pp.js 8080` (Content-Encoding: br) and open `/?swf=/tests/tone.swf`.
  Test the opt build: `GEN=/home/user/work/gen_ppr WASM=flash.opt.wasm BR=1 node web/pptest.js st3d.swf o.png`. (Do not pass OPT=1 to the script env: build.sh reads OPT as a clang flag; the wasm-opt switch is WOPT.)
- Which functions run (pruning data): `node24 <flags> --trace-wasm-compilation-times host/run.js flash.wasm pp.elf x.swf 2>&1 | grep "Compiled function"`.

## PPAPI media, fonts, input, pacing (session 12)
- New test SWFs (tools/tests/hx, assets in tools/tests/hx/assets; `tools/mkhx.sh` copies them; Stage3D/media ones need `-swf-version 11.8`): snd, sndlcd, video (FLV Sorenson+MP3), video264 (H.264+AAC), textin (input TextField, device fonts, wheel).
- Check video/audio: `AUDIO=1 DIFF=80,20,160,120 node web/pptest.js video264.swf o.png` (diff: = changed canvas pixels between snapshots; audio: = WebAudio rms/peak/hz). Input: `CLICK=100,25 KEYS=h,i WHEEL=100,100,-240 node web/pptest.js textin.swf o.png` (screenshot shows the text).
- Lift misses in a PPAPI run: `SWF=video264.swf tools/iterpp.sh N` (pptest based; lifts the first call_ind_miss, rebuilds gen_pp incrementally, repeat). For function pointers stored through a GOT-base register or in vtables (.data.rel.ro absolute pointers) bulk-lift with
  the scan described in NOTES Session 12 instead of one by one (each round trip is about 4 min). `gen.py --add @file` takes one comma-separated line.
- Debug a trap in a lifted function: dump the object with `rt_dbg` from gen_pp/chunk_XXXXX.c (see Session 6 notes), restore the chunk, rebuild (incremental `ELF=/home/user/work/pp403/pp.elf ./build.sh /home/user/work/gen_pp`, ~1.5 min).
- Release: `WOPT=1 PACK=1 tools/pp_release.sh` takes ~12 min now (the brotli q11 pack alone is ~5 min); pptest BR=1 serves the .br, so wait for `wrote .br` before testing with BR=1 (a stale .br from a previous run is served silently).

## Corpus tests
- `tools/mkcorpus.sh [names]` builds tools/tests/corpus/*.swf from tools/tests/corpus_src (haxe). `python3 -I tools/as2gen.py` writes the AS2 SWFs.
- `PAR=3 TMO=40000 node tools/corpus.js` runs them in Chromium (env GEN, ELF_DIR, WASM, BR, OUT, MD, CDIR). Don't rebuild gen_pp during a run.
- `tools/native_corpus.sh [names]` gives native verdicts (needs Xvfb :9 and /tmp/nat/host2).
- Verdict: centre pixel green = pass, red (G=step, B=errorID) = fail.
- Corpus debugging: `T.d(v)` in a test paints debug swatches, `tools/native_corpus.sh n; python3 -I tools/natvals.py n` prints fail codes and values from the native run; `T.verbose=true` T.logs every check (wasm, shown in MD msgs). `tools/native_corpus.sh` fails bd_encode/loader_img/snd_*/urlloader_bin for host reasons.

## Ruffle corpus (session 15)
`python3 -I tools/trace_patch.py /home/user/work/gen_pp` then incremental `ELF=... ./build.sh /home/user/work/gen_pp`; run `STRIDE=5 PAR=3 node tools/ruffle_run.js avm2` (results in /home/user/work/ruffle_runs/<kind>.jsonl; summarise with ruffle_runs/agg.py). Corpus data is untrusted: never copy into the repo.

## Startup timing (session 16)
`REPEAT=2 CACHE=1 GEN=/home/user/work/gen_ppr WASM=flash.opt.wasm BR=1 node web/pptest.js st3d.swf o.png` prints `loadN: wall .. marks {...}` (several loads in one context); a normal run prints `marks:`. `JSFLAGS=""` drops `--liftoff-only`. Page flags `?nostream` (arrayBuffer loader).

## Runtime NanoJIT bridge (jit=1)
- Needs flash.wasm built with `--growable-table` (build.sh does it; relink-only is enough).
- `QS='&jit=1' TESTDIR=tools/tests/corpus node web/pptest.js longloop.swf /tmp/x.png`; `UNTIL=1` prints ms until the centre pixel is green; `EVAL='JSON.stringify(window.player.jit.stats)'` shows translated/failed counts.
- Whole corpus: `QS='&jit=1' PAR=3 TMO=40000 node tools/corpus.js` (QS is appended to the page URL; per-test jit stats in the json).
- Offline translator test: `node tools/jitsurvey/njit_test.js /home/user/work/jitdump/nat/d` (`V=1` for failures). Logs: `JITX unsupported ...`.

## JIT differential fuzzer (Session 22)
Needs a venv with unicorn+capstone+numpy (`/home/user/work/venv`).
- Native dumps: `python3 tools/jitsurvey/njit_diff.py corpus /home/user/work/jitdump/nat/d --seeds 100 [--fn SUBSTR] [--bisect]`
- Synthetic edge cases: `python3 tools/jitsurvey/njit_diff.py synth --seeds 50 [--only alu|shift|sse|...]`
- Functions JIT-compiled in the browser: run with `QS='&jit=1&jitdump=2' node web/pptest.js X.swf o.png > log` (console `JITD` chunks, works even if the page crashes), or `jitdump=1` with `EVAL='window.player.jit.dumps'`; then `njit_diff.py corpus log --bisect`.
- JIT speed benchmark (Session 25): `tools/mkcorpus.sh jitbench; mv tools/tests/corpus/jitbench.swf tools/tests/`, then `QS='&jit=1' UNTIL=1 WAIT=60000 TESTDIR=tools/tests node web/pptest.js jitbench.swf o.png`; profile with `GEN=... WAIT=300 PERF=3500 PROF=x.json` + `tools/cpuprof.py`. Needs dispatch.c patched by `tools/tailcall.py` (`cache_install`) for the ci_install fast path.
- Regression gate: `node tools/jitsurvey/njit_test.js /home/user/work/jitdump/nat/d` must stay 88/88.
- JIT + try/catch (Session 23): NanoJIT code calls `_setjmp`; jit.js wraps such functions in `sj_run` and resumes at the setjmp return point. Check `stats.sj` via `EVAL='JSON.stringify(window.player.jit.stats)'`. If JIT pages abort with no RuntimeError, suspect an uncaught longjmp exception.

### Release build with JIT
`WOPT=1 PACK=1 nohup tools/pp_release.sh > log &` (~15 min with wasm-opt + brotli q11).
Test: `QS="&jit=1" UNTIL=1 GEN=/home/user/work/gen_ppr WASM=flash.opt.wasm BR=1 TESTDIR=tools/tests/corpus node web/pptest.js longloop.swf o.png`.
If the page hangs, check that the link has `--export=__wasm_call_ctors` (see NOTES Session 24b).

## Standalone site (site/)
`tools/make_site.sh [gen_dir] [out.zip]` copies the release `flash.opt.wasm.br`, pp.elf/pp.json, got.json, gles2_sigs.json and web/*.js into the gitignored `site/assets/` + `site/js/` and zips `site/` (default out: scratchpad `flash-wasm-site.zip`, ~16 MB). Unzip, `python3 serve.py [port]` (serves flash.wasm from the .br with `Content-Encoding: br`), open the URL, pick/drop a .swf (`?jit=1` for the JIT, `?swf=URL` also works). See site/README.txt. Works in Chrome/Edge 137+ and Firefox 153+ (Firefox <=152: pref `javascript.options.wasm_js_promise_integration`). Firefox testing: `BROWSER=firefox [QS='&jit=1'] node web/pptest.js st3d.swf o.png` (Playwright Firefox, installed with `npx playwright install firefox`; needs a GL display, wrap in `xvfb-run -a -s "-screen 0 1280x1024x24 +extension GLX"`; plain headless has no WebGL2). Re-run the script after changing web/*.js (it overwrites site/js).

After a fresh lift of gen_pp, run `python3 tools/spinpatch.py <gen_dir>` before `build.sh` (adds the yield in the isolate-lock spin loop; idempotent, NOTES Session 27).

### Key-press tests (pptest.js)
`KEYS='Space@8000,Space@9000'` sends real key events (ms after CLICK), `KEYHOLD` hold ms, `SHOTS=ms,count` screenshots `<out>-N.png`, `EVALEND=js`. PERF measures after keys. Use `WAIT=8000` before `CLICK`. JIT: `NJIT_ROBUST=1|force` for tools/jitsurvey; `&jitforce`, `&norobust` in the page URL.


## Threads (no-JSPI) variant (Session 29)
Build: `cp` the gen_pp objects to `/home/user/work/gen_ppt` (everything except flash*.wasm), then `tools/link_threads.sh` (~1 min, relink only; never touches gen_pp/gen_ppr).
Run: `GEN=/home/user/work/gen_ppt QUIET=1 WAIT=8000 QS='&threads=8' node web/pptest_t.js st3d.swf docs/ppt-st3d.png` (expected `px: [26,153,51,255]`; `FULL=1` keeps polling for 25 s, `LOGN=n` log length, `QS='&threads=0'` = single-worker cooperative mode (black), `QS='&verbose'` keeps CallOnMainThread log lines, `XARGS='--renderer-cmd-prefix=...'` extra chromium args, `JSF='--flag'` extra V8 flags). Prints `info:` (JSPI hidden/offered, shared memory, cross-origin isolation), marks, frames, px, baton hold stats. Page: `web/pp_t.html?swf=/tests/x.swf&threads=8` served with `Cross-Origin-Opener-Policy: same-origin` + `Cross-Origin-Embedder-Policy: require-corp`.

Threads build additions (Session 33): `CLICK=x,y KEYS=Space@2500 CLICKWAIT=ms PX=x,y` (input), `VFSDUMP=1` (localStorage keys), `QS='&threads=8&prof'` + `PROFOUT=f.json` (host_block/wake ring + pump + swap times; prints `fps (last 5 s)`), `QS='&wasm=flash_t.opt.wasm'` (optimised threads wasm), `BROWSER=firefox` under `xvfb-run -a -s "-screen 0 1280x1024x24 +extension GLX"` (JSPI pref off). Release wasm for the site: `EXPORTS=min WOPT=1 OUT=flash_min.wasm tools/link_threads.sh` -> `flash_t.opt.wasm`, brotli q11 -> `flash_t.opt.wasm.br`; `tools/make_site.sh` packs it (GEN_T) and site/index.html falls back to it when JSPI is missing and the page is cross-origin isolated (serve.py / serve_pp.js send COOP/COEP).

Threads + JIT (Session 35): refresh the objects first (`cp /home/user/work/gen_ppr/ppb_shim.o /home/user/work/gen_ppt/` whenever ppb_shim.c changed: a stale one leaks the heap and kills Chromium), release link `MAXMEM=2147483648 EXPORTS=min WOPT=1 OUT=flash_min.wasm tools/link_threads.sh` (same 2 GB heap as the JSPI build!), brotli q11 `flash_t.opt.wasm.br`, then `tools/make_site.sh`. Test: `TURBO=1 QS='&threads=8&wasm=flash_t.opt.wasm&jit=1' TESTDIR=/home/user/work/user_swf_run3 WAIT=6000 PERF=30000 CLICK=160,150 CLICKWAIT=6000 KEYS=Space@8000 node web/pptest_t.js run3.swf o.png` (prints `perf:` fps, `jitlog:` (all zero expected), `jit:` stats; `TURBO=1` drops `--liftoff-only`; Firefox needs WAIT=12000, it loads slower). Site: JSPI stays default, `?threads=1` forces the threads build, `?jspi=1` forces JSPI, `?jit=0` turns the JIT off in threads.

## Register promotion (Session 34/36)
After any re-lift of gen_pp: `python3 tools/regpromo.py /home/user/work/gen_pp @tools/regpromo_list.txt` (rewrites only chunks holding the listed functions; idempotent; `--report` dry run), then `ELF=/home/user/work/pp403/pp.elf JOBS=1 nohup ./build.sh /home/user/work/gen_pp &` (chunk_xtra_080c9109 needs ~7 GB: never build in parallel with other big builds). Profile with PROF=x.json + `tools/cpuprof.py` and append new hot function names to the list. Design for xmm/mm locals: shadow `xmm[0..7]`/`mm[0..7]` as `u64x2 x_0..x_7` locals the same way (flush before calls/return, reload after calls; only for functions whose xmm uses are all inline `xmm[N]` with constant N), so CPUID SSE2 paths avoid the array loads/stores.
- GL profile: `QS='&gllog=1' GLLOG=1 node web/pptest.js ...` prints call names; count with `tr ' ' '\n' | sort | uniq -c`. `&glerr=1` checks gl.getError after each call.

## SIMD fast paths (Session 37/40)
CPUID defaults to MMX/SSE/SSE2 (libc_shim `rt_cpuid`); `-DRT_CPUID_SCALAR` gives the scalar paths (for A/B: relink the same objects with a libc_shim.o compiled with that flag, as flash_scalar.wasm, then `WASM=flash_scalar.wasm`). After a re-lift of gen_pp: `python3 tools/simdrelift.py <pp.elf> /home/user/work/gen_pp @tools/simdhot_list.txt`, `python3 tools/simdpromo.py /home/user/work/gen_pp @tools/simdhot_list.txt` (then regpromo as above), then `JOBS=1 nohup ./build.sh /home/user/work/gen_pp &` (incremental; chunk_xtra_080c9109 ~7 GB / 10+ min). Validate new op forms with `tools/simd_difftest.py`. Gates: st3d px [26,153,51,255], corpus 40/41.

- Mouse UI (Session 41): `HOVER=60,90 node web/pptest.js hover.swf o.png` prints canvas.style.cursor; `DRAG=100,170,700,500` drags out of the canvas and prints the events Flash received; `RCLICK=100,100 DSF=2 SHOT=menu.png` opens the 7.css context menu and screenshots the page (MENUCLICK=About, MENUKEY=Escape, MENUOUT=x,y). Pages that embed the player need `vendor/7css/7.scoped.css` + `ctxmenu.js` (see web/pp.html).

## Embedding with one script tag (Session 42, web/flashwasm.js)
Build the site (`GEN_T=... bash tools/make_site.sh`), unzip, serve with site/serve.py (or any server that sends `flash.wasm`/`flash_t.wasm`/`pp.elf` from the `.br` files with `Content-Encoding: br`; threads mode also needs COOP same-origin + COEP require-corp on the page and same-origin assets). Then in any page:
```html
<script>window.FlashWasm = { config: { autoplay: 'auto' } };</script>   <!-- optional, before the script -->
<script src="https://your.host/flash-wasm-site/flashwasm.js"></script> <!-- ideally in <head>, before swfobject -->
```
Every `<object>`/`<embed>` Flash element (also inserted later, SWFObject nesting) becomes a `<flash-wasm-player>`; nothing happens when real Flash is installed. Config: `polyfills:false` (opt out), `autoplay:'auto'|'on'|'off'` (auto = click-to-play overlay unless audio may start), `publicPath` (directory holding js/ and assets/, default = the script's directory), `spoofPlugin:false` (do not fake navigator.plugins), `backend:'auto'|'jspi'|'threads'`, `jit:false`, `verbose:true`. Page query: `?threads=1`, `?jspi=1`, `?jit=0|1`. Manual use: `const p = FlashWasm.createPlayer(); parent.append(p); await p.load('movie.swf')` or `p.load({bytes, name})`; events `flashwasm-state`; `p.destroy()`; `FlashWasm.players`. Cross-origin SWFs need CORS (the SWF is fetched with fetch()). Demo: site/demo.html. Test scripts used: scratchpad fw.js (demo: counts players/pixels) and idx.js (index: hover cursors, drag-out, menu); real-Flash simulation = addInitScript defining navigator.plugins['Shockwave Flash'] + mimeTypes.

## Flash's own context menu (Session 43)
`RCLICK=100,100 DSF=2 SHOT=out.png node web/pptest.js anim.swf o.png` shows Flash's menu (PPB_Flash_Menu via the 7.css UI); `MENUCLICK='Quality>High'` picks (currently crashes, see NOTES Session 43). Needs a build with runtime/ppb_shim.c from Session 43 (incremental `./build.sh /home/user/work/gen_pp`).

## Networking from Flash (URLRequest) - notes for site owners

Flash content loaded through the player uses the browser's `fetch` for URLLoader/URLStream/Loader/sendToURL (no sockets: Socket, XMLSocket and RTMP do not work).
- Same-origin requests (the page's own host, or `http://localhost/x` which maps to the SWF's folder) just work, cookies included.
- Cross-origin requests need CORS on the server: `Access-Control-Allow-Origin: <page origin>` (not `*` when cookies are sent) and, for POST with custom headers or non-simple content types, an answer to the `OPTIONS` preflight with `Access-Control-Allow-Headers`/`-Methods`. A CORS failure surfaces in Flash as an IOErrorEvent (network failure), not a SecurityErrorEvent. crossdomain.xml is not consulted.
- Cookies/credentials: fetch is sent with `credentials: 'include'` only when the request's ALLOWCREDENTIALS property is set (Flash never sets it) or the page opted in (`&creds=1` in the page URL / `player.netCredentials = true`), otherwise `same-origin` (cookies only for the page's own origin). Cross-origin credentialed requests need `Access-Control-Allow-Credentials: true` and an explicit (non-`*`) allowed origin; the cookie must also be allowed by the browser (SameSite / third-party cookie rules).
- `HTTPStatusEvent.responseHeaders` / `URLRequest` response headers only contain the headers the browser exposes: for cross-origin responses add `Access-Control-Expose-Headers: X-Foo, ...`.
- Browser-controlled headers (Cookie, Host, Origin, Referer, User-Agent, Content-Length, ...) set by the SWF through URLRequestHeader are dropped.
- navigateToURL opens a new window (GET) or submits a form (POST, urlencoded data); browsers may block it unless it follows a user gesture.
- Threads build: requests are synchronous XHR and fully buffered (no incremental ProgressEvent).


## Player size and menu zoom (Session 46)

- The player box follows the SWF like real Flash: size = width/height attribute (px or %) > inline style > original element rect (ignoring the 300x150 default) > SWF header size. A lone `%` width keeps the SWF aspect. Resizing the element later (ResizeObserver / window zoom) updates Flash's view: NO_SCALE content gets `Event.RESIZE` and new `stageWidth/Height`; SHOW_ALL scales. `scale` and `salign` params are forwarded. Listen to `flashwasm-resize` on the element. Standalone `pp.html` sizes to the header; custom hosts can set `pp.view={w,h,dpr}` and call `pp.setView(w,h,dpr)`.
- The right-click menu is Win7 sized (22px items, Segoe UI 12px) and counter-scales browser zoom. Needs `ctxmenu.css` beside `ctxmenu.js` (auto-linked; make_site.sh copies it). Override zoom detection with `?menuzoom=N` or `FlashContextMenu.zoom` / `.baseDpr`. Limits: see NOTES Session 46.

## Fonts and text layout (session 48)
- Test: `node web/pptest.js fonts.swf out.png` (640x480; rebuild with `tools/mkhx.sh`). Native reference at 640x480: copy tools/native/host.c, replace 320/240 by 640/480 (window, NPWindow, XGetImage, PPM header), `gcc -m32 ... -ldl libX11.so.6`, then `DISPLAY=:9 WM=opaque NITER=500 host640 fonts.swf native.ppm`.
- Device text uses PPB_BrowserFont_Trusted only (PPB_Flash_FontFile is never called). Fonts: web/vendor/fonts/Liberation{Sans,Serif,Mono}-{Regular,Bold,Italic,BoldItalic}.woff2 (SIL OFL, license in LICENSE-Liberation.txt) are loaded by `FlashPlayer.loadFonts()` and used for Arial/Times/Courier/_sans/_serif/_typewriter; letter/word spacing come from the BrowserFont description. Regenerate woff2 with fontTools (`pip install fonttools brotli`; `TTFont(f).flavor='woff2'`). Host option `fontBase` overrides the font URL base.

## ExternalInterface and the element JS API (Session 49)
- Build the tests: `sh` the Haxe recipe in tools/mkhx.sh for `eitest.hx`/`lctest.hx` (both need `static function main()`; mkhx.sh builds all of tools/tests/hx). Run: `INIT=tools/tests/eitest_init.js WAIT=8000 EVALEND="JSON.stringify([player.echo({a:[1]}), player.add(2,3), window.eiLog])" node web/pptest.js eitest.swf x.png` (pptest `INIT=file.js` = page script run before the page; `&fv=role%3Dsend` in `QS` passes FlashVars in pp.html). Centre pixel green = all 14 in-SWF checks passed.
- Page side: `ExternalInterface.call("fn", ...)` evals `fn(...)` in the page (dotted names ok, arrays/objects/strings/numbers/bool/null via the `__flash__toXML` protocol). `ExternalInterface.addCallback("name", f)` makes `player.name(...)` (PepperPlayer) and `element.name(...)` (<flash-wasm-player>) callable synchronously; `element.callExternal('name', ...args)` and `element.callbacks` (list). Event `flashwasm-callback` {name} on registration.
- Element API: `load(url|{bytes,name})`, `play()`, `pause()`, `resume()`, `volume` (0..1), `readyState` (0 idle,1 loading,2 loaded/click-to-play,3 starting,4 running,-1 error), `isPlaying`, `metadata` (SWF header size/fps), events `loadedmetadata`, `ready`, `playing`, `pause`, `volumechange`, `flashwasm-state`, `flashwasm-resize`, `flashwasm-trace`. JSPI build only; the threads backend has no ExternalInterface/pause/volume.
- Callback discovery: Flash stores callbacks in its scriptable object, so names are found by probing PPP_Class HasMethod with identifier strings taken from the SWF (compressed SWFs ok, ZWS not). Names built at run time only work via `callExternal`.
- LocalConnection: works inside one player and (Session 51) across players of the same origin (two elements on a page, other tabs); see Session 51 below.

## Session 50: element API test, LocalConnection bridge (experimental)
- Element API test: `PAGE=eltest node web/eltest.js` (Playwright, serves web/ + gen_pp; `BROWSER=firefox xvfb-run -a -s "-screen 0 1280x1024x24 +extension GLX" ...` for Firefox; prints `RESULT {...}`, screenshot in scratch dir). Page: `tools/tests/pages/eltest.html`.
- LocalConnection bridge: after a fresh lift run `python3 -I tools/lcpatch.py <gen_dir>` (idempotent; hooks Write/Poll/Done of pep_localconnection.cpp) with the other patchers, then `build.sh`. (Session 51: now on by default, `?lcbridge=0` disables.)
- `rt_lc_in(kind,p,n)` is exported (pp_release.sh); `rt_lc_ack` no longer exists.

## Session 51: LocalConnection across players
- After a fresh lift: `python3 -I tools/lcpatch.py <gen_dir>` (now also overrides the registry lookup f_0842e780), then `build.sh`. Bridge is on by default (BroadcastChannel `flashwasm-localconnection`); `?lcbridge=0` turns it off. JSPI build only (not the threads build).
- Tests (all use `lctest.swf`): two elements on one page `PAGE=lcpage node web/eltest.js` (4 checks); one player alone must report `status=error`: `PAGE=lcrole QS='?role=send' node web/eltest.js`; two tabs: `PAGE=lcrole QS='?role=recv' PAGES='lcrole.html?role=send' node web/eltest.js` (prints `TABRESULT`); single instance `PAGE=lcboth`. Firefox: `BROWSER=firefox xvfb-run -a -s "-screen 0 1280x1024x24 +extension GLX" ...`.
- Debug: set `lc_dbg = 1` in ppb_shim.c (logs `LC write/read/done` with channel, segment, timestamp, length).

## Session 52: threads build parity
Refresh + link: copy every non-wasm file of gen_pp into gen_ppt (`for f in $(ls /home/user/work/gen_pp | grep -v -E '\.(wasm|br|old)$'); do cp -p /home/user/work/gen_pp/$f /home/user/work/gen_ppt/; done`), then `MAXMEM=2147483648 sh tools/link_threads.sh /home/user/work/gen_ppt`.
Element tests on the threads build: `THREADS=1 node web/eltest.js` (24/24), `THREADS=1 PAGE=lcpage node web/eltest.js`, two tabs `THREADS=1 PAGE=lcrole QS='?role=recv&threads=1' PAGES='lcrole.html?role=send&threads=1' node web/eltest.js`; `BROWSER=firefox` needs `xvfb-run -a -s "-screen 0 1280x1024x24 +extension GLX"`. Scripted page steps (resize, right-click, menu pick, screenshot): `THREADS=1 PAGE=swfpage QS='?threads=1&swf=resize.swf' STEPS='w:1000;z:640,400;w:2500;s:/tmp/x.png;p:630,390' node web/eltest.js` (`REPORT` lines = report?m= requests). nettest: `node tools/tests/nettest_server.js &` then `GEN=/home/user/work/gen_ppt QUIET=1 WAIT=25000 LOGN=6000 QS='&threads=8&creds=1' node web/pptest_t.js nettest.swf x.png`. In the threads build `el.callExternal()` and the callback methods return Promises.

## Session 53: letterbox, threads volume
- Centred SHOW_ALL: Flash itself does it (stage.align starts ""; Session 54 removed the polyfill letterbox, see below). Test: `PAGE=swfpage QS='?swf=resizeall.swf' STEPS="w:1500;z:600,400;w:1500;s:out.png" node web/eltest.js`; `&scale=noscale`, `&salign=tl` or `&__letterbox=0` switch it off (Flash then aligns top-left).
- Threads volume: `THREADS=1 node web/eltest.js` (check `threads volume stored`).
- bd_draw_copy probe: `GEN=/home/user/work/gen_pp node tools/corpus.js bd_ct_probe`, values in `/tmp/corpus.json` (grep -o 'probe [0-9A-F ]*'); chunk edits with rt_dbg: big chunk `chunk_xtra_080c9109.c` takes ~9 min to recompile (run build.sh with nohup, never `timeout`).

## Session 54: stage.align default
- Flash starts with stage.align "" (centred). Haxe SWFs show "TL" only because `flash.Boot` sets `stage.align = "TOP_LEFT"` when empty: build alignment tests with `-D dontWaitStage` (mkhx.sh: first line `// fps=12 size=480:300 defs=dontWaitStage`; used by align.hx, alignns.hx, resizeall.hx).
- Tests: `PAGE=swfpage QS='?swf=align.swf&w=600&h=400[&salign=tl]' STEPS='w:2000' node web/eltest.js | grep REPORT` (align/scale/stage size via report?m=); `?swf=alignns.swf` must report size=600x400; `?swf=resizeall.swf` is centred letterboxed in the full element (screenshot: `STEPS='w:2500;s:out.png'`). Also `THREADS=1` and `BROWSER=firefox` under xvfb-run.
- How it was found: `rt_dbg` in f_08338c90 (Stage.align setter, chunk_0419c.c, restored afterwards) printed flags 0 before the call and the string "TOP_LEFT" from the caller (AS3 native thunk f_0827aa8a).

## Session 56: memory, direct branches, harness
- No system Chromium/Playwright browsers here: `npm i playwright @sparticuz/chromium` in a scratch dir, `node -e "require('@sparticuz/chromium').default.executablePath().then(console.log)"` unpacks /tmp/chromium; then `NODE_PATH=<dir>/node_modules CHROME=/tmp/chromium node web/pptest.js ...` (CHROME also in pptest_t.js and tools/corpus.js).
- Memory: `MEMLOG=3000 node web/pptest.js memchurn.swf o.png` prints `mem:` lines (renderer/GPU RSS, wasm memory, mmap counters, audio frames, swaps); `MEMLOG=1000` with host/run.js prints `[mem]` lines. A/B the old mmap code: compile libc_shim.c with `-DRT_MMAP_OLD` and relink.
- Post-lift: gen.py now emits direct branches itself; for an older gen dir run `python3 tools/directgoto.py <gen> all` (or `@tools/directgoto_list.txt`) before build.sh. `--undo chunk_x.c,...` reverses it (bisecting).
- build.sh compiles chunks with `-fno-strict-aliasing`: a gen dir built before Session 56 needs one full recompile (`rm <gen>/chunk_*.o <gen>/dispatch.o`, then build.sh; ~9 min with JOBS=3, needs swap on a 16 GB machine only for gen.py).
- pptest SEQ: `h:x,y` move, `p:x,y` move + 300 ms + press of PRESSMS (200) ms, `w:ms` wait, besides `c:`/`r:`/`m:`/`s:`; MEMLOG samples the whole run.
- Test SWFs: memchurn.swf (allocation churn), render.swf (640x480 software-renderer benchmark: `JSFLAGS="" QS="&jit=1" WAIT=8000 PERF=10000 node web/pptest.js render.swf o.png`).

## Session 57: native baseline host
- Build: `tools/native/pp/build.sh` (needs gcc-multilib; output /home/user/work/native/pphost). Plugin: `PPSO=` (default /home/user/work/pp403/libpepflashplayer.so).
- Run: `pphost <swf> [seconds] [w] [h]` prints `native: {fps, meanMs, sdMs, p50, p95, max, cpuPct, untilGreenMs, rssMB, peakMB, ...}`. Env: `WARM=s` (stats skip), `LOG=1`, `TRACE=1`
  (every PPB call), `CBLOG=n` (shim->plugin calls), `SHOT=f.ppm`, `MEMLOG=ms`, `WMODE=`, `FAKE_DATE=0`, `MMS_CFG=`/`MM_CFG=` (files served as System/mms.cfg, mm.cfg),
  `SEQ='h:x,y;p:x,y;w:ms;s:f.ppm'` (stage coords; stats start WARM s after the last step), `SEQDELAY=ms` (default 3000), `PRESSMS`.
- Same path in the browser: `QS='&jit=1&g2d=1'` (Graphics3D refused, Graphics2D presents). Use `JSFLAGS=""` for TurboFan timings (pptest defaults to --liftoff-only).
- Sonic movie (user SWF, not committed): native `SEQ='h:275,50;w:500;p:275,50;w:4000;h:280,260;w:500;p:280,260;w:14000;h:35,210;w:500;p:35,210;w:4000;h:275,285;w:500;p:275,285' WARM=1 pphost sonic.swf 50 550 400`;
  WASM the same steps +8 px (page coords) with `TESTDIR=/home/user/work/user_swf PERFSEQ=1 PERF=20000`.
- Native profile: `PROF=/tmp/np.txt WARM=3 pphost render.swf 13 640 480`, then map samples to lifted functions: `grep -ho "f_[0-9a-f]\{8\}(void)" $GEN/chunk_*.c | grep -o "f_[0-9a-f]*" | sort -u > funcs.txt`
  and `python3 -I tools/native/pp/natprof.py /tmp/np.txt funcs.txt 30` (nearest entry at or below each address; ITIMER_PROF ticks at the kernel HZ here, ~4 ms per sample). Compare with `PROF=x.cpuprofile` + tools/cpuprof.py on gen_pp.
- Displacement folding (Session 57): after a re-lift and ALL other post-lift patchers, `python3 -I tools/memofs.py <gen> all` (idempotent; `--undo all|chunk_x.c,...`
  restores the LD32((u32)(x+Nu)) form, needed before re-running regpromo/simdpromo/etc. on a chunk). Then build.sh (copies runtime/memofs.h).
- Pixel checks: `QS='&jit=1&g2d=1' DUMP=w.ppm node web/pptest.js renderstill.swf o.png` vs `SHOT=n.ppm pphost tools/tests/renderstill.swf 5 640 480`; compare the two
  PPMs pixel by pixel (rasterpaths*.swf: masks, blend modes, stage quality low/med/best; renderstill.swf: render.hx scene frozen).
- JIT call-site caches (Session 57): on by default with `?jit=1` in the JSPI build; `&nosite` turns them off (A/B). Sites live in runtime.c jit_sites[].

## Session 58: script speed
- Browser here: `npm i playwright @sparticuz/chromium` in /home/user/work/nodetools (done), unpack with `node -e "require('@sparticuz/chromium').default.executablePath().then(console.log)"` after a machine rebuild (/tmp/chromium), then `NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium`. `npx playwright install` is blocked here.
- Profile with names under JSPI: `JSFLAGS="--prof --logfile=/tmp/v8.log --no-logfile-per-isolate --perf-basic-prof" QS='&jit=1' UNTIL=1 node web/pptest.js X.swf o.png`, then `python3 -I tools/v8prof.py /tmp/v8.log /tmp/perf-*.map [from_s] [top]` (one map per run: delete old ones first). `-liftoff` entries are baseline code.
- JIT loop re-entry (tier-up for long loops) is on with `?jit=1`; `&nores` turns it off (A/B). GC stress: `QS='&jit=1' UNTIL=1 TESTDIR=tools/tests node web/pptest.js jitgc.swf o.png` must go green (built with `tools/mkcorpus.sh jitgc`, moved out of corpus/).
- Offline translator check of one dumped function: dump with `QS='&jit=1&jitdump=2'`, split the JITD lines into `<entry>_<lo>.bin`, translate with web/jit.js's exported `translate()` and `WebAssembly.validate`.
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

## Session 61: AIR engine on wasm (airwasm/)

```bash
# avmplus at the pinned commit, patched to AIR's layouts (outside the repo)
git clone https://github.com/adobe/avmplus /home/user/airsrc/avmplus && (cd /home/user/airsrc/avmplus && git checkout 858d034 && git apply $OLDPWD/airwasm/avmplus-air32.patch)
clang++ -shared -fPIC -O1 $(llvm-config-18 --cxxflags) tools/air/FreezeLayout.cpp -o tools/air/FreezeLayout.so
# W = work dir with bc7/ (Session 59 extract of libRuntimeInterpreter armv7) and vmset_i.txt (module list)
mkdir $W/wi && cat $W/vmset_i.txt | xargs -P4 -I{} bash tools/air/retarget.sh $W/bc7/{}.bc $W/wi
airwasm/build.sh $W                         # -> $W/air.wasm
python3 -I tools/air/abc_tests.py /tmp/abct # test and benchmark ABC files
node airwasm/run.mjs $W/air.wasm /tmp/abct/t_add.abc /tmp/abct/b_intloop.abc
# native i386 reference from the same IR
mkdir $W/ni && cat $W/vmset_i.txt | xargs -P4 -I{} bash tools/air/retarget_native.sh $W/bc7/{}.bc $W/ni
airwasm/build_native.sh $W && $W/air_native /tmp/abct/b_intloop.abc
# layout checks after changing the patch or avmcfg
python3 -I tools/air/forcelayout.py <ir-ll-dir> airwasm/hcc.sh /tmp/force.cpp
airwasm/hcc.sh /tmp/force.cpp -fsyntax-only -Xclang -fno-access-control -Xclang -fdump-record-layouts > /tmp/force.dump
python3 -I tools/air/layoutcheck.py <ir-ll-dir> /tmp/force.dump
python3 -I tools/air/vtcheck.py <ir-ll-dir> airwasm/hcc.sh avmplus::AvmCore avmplus::Toplevel
```

## Session 62: JIT build and tests (airwasm/jit)

```bash
clang++ -shared -fPIC -O1 $(llvm-config-18 --cxxflags) tools/air/GcSpill.cpp -o tools/air/GcSpill.so
airwasm/rebuild_all.sh $W              # retarget AIR modules (with gc-spill), JIT modules, link air.wasm and airj.wasm
airwasm/jit/build_jit.sh $W            # JIT modules only (incremental); then: JIT=1 OUT=$W/airj.wasm airwasm/build.sh $W
python3 -I tools/air/abc_tests.py /tmp/abct
node airwasm/run.mjs $W/airj.wasm /tmp/abct/b_fnloop.abc   # env: AIRJIT=0 (interpreter only), AIRJIT_ALL=1 (JIT all
                                                           # builtins first), AIRJIT_TRACE=1, AIR_GC_MODE=2 (GC at every
                                                           # allocation), AIRJIT_DUMP=x.wasm (save a rejected module)
python3 -I tools/air/jitlayoutdiff.py /tmp/force_i.dump /tmp/force_jit.dump   # layouts: interpreter vs JIT headers
```
```bash
# Haxe-built JIT tests (apt-get install haxe): each tests/*.hx has class Main { static function run():String }
airwasm/tests/run.sh $W/airj.wasm                 # JIT off vs on must match; GREEDY=1 adds a run with GC at every allocation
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
clang --target=wasm32 -O2 -ffreestanding -nostdlib -fno-builtin-malloc -c airwasm/objc/objc.c -o $W/pl/objc.o
```

## Session 64: AIR player in the browser
```bash
W=/home/user/dl/air/w
# pass plugins (TraceFn is a debugging aid)
for p in AsmFix ObjcLower TraceFn; do clang++-18 -shared -fPIC -O1 $(llvm-config-18 --cxxflags) tools/air/$p.cpp -o tools/air/$p.so; done
# one module again (e.g. after an AsmFix change); REARCHIVE=1 rebuilds pl/libair.a
bash tools/air/retarget.sh $W/bc7/CTPlayer.bc $W/wa
# the player: framework ObjC (airwasm/objc/fw), plat/, generated GL entry points, stubs, link -> $W/pl/air_player.wasm
REARCHIVE=1 bash airwasm/player/build.sh $W
# headless boot on a mock WebGL2 (GL call counts); TRACE=1 first ObjC send per class/selector, TRACE=2 every send,
# VFSTRACE=1 missing paths, STACK=1 stack on failure
node airwasm/player/run.mjs $W/pl/air_player.wasm tools/tests/st3dtri60.swf 2000
# C++ function-entry trace: retarget a module with AIR_TRACE=<regex>, rebuild, run (TRACEN=n first n, TRACEAFTER=ms all later)
AIR_TRACE='_ZN10CorePlayer' bash tools/air/retarget.sh $W/bc7/splayer.bc $W/wa
# Chromium (scratch install; HOWTO note above): /home/user/work/nodetools + /tmp/chromium
NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium node airwasm/web/airtest.js st3dtri60.swf out.png
#   prints the stage pixel at PX (default 160,120, top-left coords); QS='&gllog=1' GLLOG=1 dumps GL calls; LOG=1 page log
```
- Page: airwasm/web/air.html?swf=<url> (air.js boots air_player.wasm with airhost.js + airgl.js + ../../web/gles2.js on WebGL2).
- AIR's iOS launcher reads the descriptor from Info.plist keys (CTInitialWindowContent, CTNamespaceURI, renderMode, ...), as ADT writes them; airhost.js bundle() writes them, plus UILaunchStoryboardName (without it the launch orientation is 0 and AIR rotates the stage to portrait).

## Session 65: AIR player FPS, keys, error tracing

```bash
export NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium
# FPS (presents per 5 s), keys at given times, screenshots
TESTDIR=/home/user/work/swf_user QS='&test=1' PERF=75000 KEYS="20000:Enter,40000:Enter" SHOTS="30000,74000" \
  node airwasm/web/airfps.js sm64.swf /tmp/sm      # -> /tmp/sm_30s.png ...
# every error the engine throws / uncaught errors: page query jittrace=4 (LOG=1 prints the page log)
TESTDIR=... QS='&jittrace=4' LOG=1 node airwasm/web/airfps.js x.swf
# player without the JIT
NOJIT=1 bash airwasm/player/build.sh $W
# IR patches per module (tools/air/irpatch.txt) apply on retarget; after editing, retarget that module and REARCHIVE=1
```

## Session 66: ExternalInterface, LocalConnection, FlashVars, AVM1 field matching

```bash
cd airwasm/web; export NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium
INIT=../../tools/tests/eitest_init.js WAIT=7000 SETTLE=6500 node airtest.js eitest.swf     # EITEST DONE 14/14
INIT=../../tools/tests/eitest_init.js WAIT=7000 SETTLE=6500 node airtest.js lctest.swf     # both roles, got=1
# LocalConnection between tabs (receiver page + sender page, page query &lctrace=1 logs block syncs)
INIT=../../tools/tests/eitest_init.js WAIT=12000 SETTLE=11000 QS='&flashvars=role%3Drecv' \
  PAGE2='lctest.swf&flashvars=role%3Dsend' node airtest.js lctest.swf                     # recv got=1, send status
# link map of the player
LINKMAP=1 bash airwasm/player/build.sh $W     # -> $W/pl/air_player.map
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
cp fp35.bc $W/fp35/fp35.bc && bash $REPO/airwasm/player/build.sh $W      # lifted code + MMgc bridge go in
# AVM1 smoke tests (green = right, t_false red)
python3 -I tools/avm1smoke.py
cd airwasm/web && for t in t_true t_false t_eq t_add t_var t_lt t_str; do TESTDIR=../../tools/tests/avm1 node airtest.js $t.swf /tmp/$t.png | grep px; done
# a wasm stack for an error: page query &stack=1 (QS='&stack=1' LOG=1 with airtest.js)
```

## Session 68: AIR player: menus, storage, speed, packaging

```bash
W=/home/user/dl/air/w; export NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium
python3 -I tools/air/fp35global.py /home/user/work/fp35lift/fp35dbg_arm64 $W/fp35/global.swf   # FP35's AS2 setup movie (data)
# retarget: AIR_OPT (default O2, empty = off) and AIR_NEON (default 1) apply to every module; full run:
ls $W/bc7/*.bc | GCSPILL_SAFE=$W/nogc_full.txt xargs -P4 -I{} bash tools/air/retarget.sh {} $W/wa
REARCHIVE=1 bash airwasm/player/build.sh $W && bash airwasm/player/release.sh $W     # pl/air_player.opt.wasm(.br)
# airtest.js additions (from airwasm/web or with the path):
#   CLICK=x,y,right MENUPICK=<label>   right-click, print the menu, pick an item
#   WHEEL=x,y,deltaY   KEYAT=20:Enter,40:Enter   RELOAD=1 (SharedObjects come back)   PAGESHOT=file.png
#   PERF=ms [WARM=ms] [PROF=x.cpuprofile -> python3 -I tools/cpuprof.py x.cpuprofile]   MEMLOG=ms,n
#   page query: &jit=0, &glerrors, &nostore, &stack=N
TESTDIR=/home/user/work/swf_user KEYAT=20:Enter,40:Enter WARM=10000 PERF=15000 node airwasm/web/airtest.js sm64.swf x.png
TESTDIR=/home/user/work/swf_user MEMLOG=10000,6 node airwasm/web/airtest.js sm64.swf x.png
# the element with the AIR engine: window.FlashWasm = { config: { engine: 'air' } } or ?engine=air;
# AIR_WASM=$W/pl/air_player.opt.wasm tools/make_site.sh adds it to the site
```

## Session 69: rebuilding the AIR player in a new workspace

**`tools/build_all.sh` now does all of this in one command (Session 79);** the steps below are what it runs.

```bash
REPO=/home/user/flash-wasm-recomp W=/home/user/dl/air/w FP35=/home/user/work/fp35lift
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
REARCHIVE=1 bash airwasm/player/build.sh $W && bash airwasm/player/release.sh $W      # builds the JIT first if $W/wj is empty
NODE_PATH=/home/user/work/nodetools/node_modules CHROME=/tmp/chromium node airwasm/web/aircorpus.js      # 41/41
```
- The JIT is always linked (NOJIT=1 to leave it out); pages turn it off with `?jit=0`.
- JIT debugging of "function signature mismatch": record the target and `ci->_typesig` before each indirect call in
  wasmback.cpp (store into spare airjit_wstats slots), read them from the page, map the table index to a name.

## Session 70: AIR only

```bash
# the site (AIR engine only): needs the release player from airwasm/player/release.sh
bash tools/make_site.sh /tmp/flash-wasm-site.zip      # unzip, then: python3 serve.py 8080 in flash-wasm-site/
# <flash-wasm-player> API tests (web/eltest.js serves the site layout from the source tree; AIRW / WASM pick the player)
QS='?test=1' node web/eltest.js                       # every check ok (test=1: preserveDrawingBuffer for the probes)
PAGE=lcpage QS='?test=1' node web/eltest.js
```

## Session 71: Settings movie

```bash
# FP35's own Settings movie (Adobe data: work directory only); make_site.sh copies it into site/assets/
python3 -I tools/air/fp35settings.py /home/user/work/fp35lift/fp35dbg_arm64 $W/fp35/settings.swf
# after changing tools/air/fp35/calls.tsv or plat/mmgc: regenerate the FP35 tables (Session 67), copy fp35.bc to $W/fp35,
# then REARCHIVE=1 bash airwasm/player/build.sh $W. After changing weaken.txt: retarget the module named there first.
```
- Sound-clock test: a suspended AudioContext resumed after 10 s must not leave a gap in presents (dojo-style movies
  with stream sound); compare the `presents` counter in `host.stats()` frame to frame.

## Session 72: two players (tail calls / none)

```bash
REARCHIVE=1 bash airwasm/player/build.sh $W && bash airwasm/player/release.sh $W   # air_player.wasm: tail calls
bash airwasm/player/variant.sh $W nt          # $W/v_nt/pl/air_player.opt.wasm: no tail calls (Firefox 115-120, Safari 16.4-18.1)
bash tools/make_site.sh out.zip               # ships both (AIR_WASM, AIR_WASM_NT); flashwasm.js picks by WebAssembly.validate
WASM=$W/v_nt/pl/air_player.wasm node airwasm/web/aircorpus.js                # corpus on the nt player
NOTAIL=1 WASM=/nonexistent QS='?test=1' node web/eltest.js                   # the polyfill must pick air_player_nt.wasm
wasm-dis $W/v_nt/pl/air_player.opt.wasm | grep -c return_call               # 0
```
- After changing a source, rebuild both players. Switching retarget flags by hand: delete `$W/pl/fw/*.o` (only
  rebuilt when the .m changes).

## Session 73: sandbox and loaderInfo.url

```bash
# after changing tools/air/irpatch.txt: retarget the modules it names in both players
for m in SecurityContext SystemSecurityGlue LoaderInfoGlue; do GCSPILL_SAFE=$W/nogc_full.txt bash tools/air/retarget.sh $W/bc7/$m.bc $W/wa; done
REARCHIVE=1 bash airwasm/player/build.sh $W && bash airwasm/player/release.sh $W && bash airwasm/player/variant.sh $W nt
node airwasm/web/aircorpus.js sec_sandbox       # sandboxType remote, allowDomain works, loaderInfo.url http
# a site-locked SWF as if served from its own site: Chromium --host-resolver-rules='MAP www.example.com:80 127.0.0.1:<port>'
```

## Session 74: SharedObjects

```bash
# after changing irpatch.txt / weaken.txt (sharedobject, privacyui, SecurityContext): retarget those modules, then both players
for m in sharedobject privacyui SecurityContext; do GCSPILL_SAFE=$W/nogc_full.txt bash tools/air/retarget.sh $W/bc7/$m.bc $W/wa; done
REARCHIVE=1 bash airwasm/player/build.sh $W && bash airwasm/player/release.sh $W && bash airwasm/player/variant.sh $W nt
node airwasm/web/aircorpus.js so_rules sharedobj          # Flash Player's SharedObject rules
# where saves go: QS='&verbose=1' LOG=1 node airtest.js x.swf | grep '\[vfs\] write'   (Documents/#SharedObjects/<random>/<host>/<path>/)
# a storage request by hand: the site, a movie that flushes > 100 KB, then Allow / Deny in the Settings movie
```

## Session 75: application domains, Flash Player's API

```bash
# after changing irpatch.txt (Runtime, CTContentPlayer, PlayerAvmCore): retarget those modules, then both players
for m in Runtime CTContentPlayer PlayerAvmCore; do echo $W/bc7/$m.bc; done | GCSPILL_SAFE=$W/nogc_full.txt xargs -P3 -I{} bash tools/air/retarget.sh {} $W/wa
REARCHIVE=1 bash airwasm/player/build.sh $W && bash airwasm/player/release.sh $W && bash airwasm/player/variant.sh $W nt
node airwasm/web/aircorpus.js app_domain api_surface
# the API diff: AIR (AbcData / PlayerAvmCore IR) against FP35 (Mach-O) at a SWF version; --plan prints airapi.py's tables
llvm-dis-18 $W/bc7/AbcData.bc -o /tmp/abcdata.ll; llvm-dis-18 $W/bc7/PlayerAvmCore.bc -o /tmp/pac.ll
python3 -I tools/air/apidiff.py /tmp/abcdata.ll /tmp/pac.ll /home/user/work/fp35lift/fp35dbg_arm64 --swf 32
python3 -I tools/air/apidiff.py --plan /tmp/abcdata.ll /tmp/pac.ll /home/user/work/fp35lift/fp35dbg_arm64
# the corpus without the JIT
QS='&jit=0' node airwasm/web/aircorpus.js
```


## Session 76: Settings panel, 3D bitmap speed, loading another SWF

```bash
# AIR_NEON now reaches AsmFix (retarget.sh exports it first); the modules with NEON paths:
for m in raster bmpfilters geom jdcolor jidctint mcbmpcache; do echo $W/bc7/$m.bc; done | GCSPILL_SAFE=$W/nogc_full.txt xargs -P4 -I{} bash tools/air/retarget.sh {} $W/wa
REARCHIVE=1 bash airwasm/player/build.sh $W && bash airwasm/player/release.sh $W && bash airwasm/player/variant.sh $W nt
# frame cost and a profile; DPR=2 runs the page at devicePixelRatio 2 (airtest.js)
TESTDIR=<dir> WARM=8000 PERF=8000 [DPR=2] [PROF=/tmp/x.cpuprofile] node airwasm/web/airtest.js rainbow.swf o.png
python3 -I tools/cpuprof.py /tmp/x.cpuprofile
# a C function of an AIR module replaced from airwasm/plat: rename it in irpatch.txt (define -> air_orig_X, plus a
# declare of the original name), write the original name in a plat/*.c file, retarget the module, build
# Settings panel: right-click > Settings... on <flash-wasm-player> at several sizes (the panel sits in the shadow root)
# Loading another SWF: site/index.html, pick files one after another with page.setInputFiles('#pick', f)
```

## Session 77: bug compatibility, stack in the throw trace

```bash
# after changing irpatch.txt's Runtime lines: retarget Runtime, build both players
GCSPILL_SAFE=$W/nogc_full.txt bash tools/air/retarget.sh $W/bc7/Runtime.bc $W/wa
REARCHIVE=1 bash airwasm/player/build.sh $W && bash airwasm/player/release.sh $W && bash airwasm/player/variant.sh $W nt
# every engine error with the ActionScript methods on the stack; several clicks (x,y,button,wait ms after;...)
TESTDIR=<dir> MOUSEAT=6000 CLICK='240,183,left,6000;150,230,left,8000;355,378,left,0' MOUSEWAIT=20000 WAIT=45000 \
  LOG=1 QS='&jittrace=4' node airwasm/web/airtest.js algorithmcrew_109.swf o.png
```

## Session 78: typing into an input field in a test

```bash
TESTDIR=<dir> MOUSEAT=20000 CLICK='275,242,left,4000;273,335,left,4000;300,150,left,1500' TYPE='Bob' WAIT=60000 SETTLE=500 \
  node airwasm/web/airtest.js stick-rpg.swf o.png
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
bash airwasm/player/build_ff.sh ffmpeg $W     # H.264, AAC, MP3 -> $W/ff; applies airwasm/ff/ffmpeg.patch to the clone
bash tools/air/vp6c.sh $W                     # VP6's C routines from the arm64 slice -> $W/bc7/vp6c.bc
GCSPILL_SAFE=$W/nogc_full.txt bash tools/air/retarget.sh $W/bc7/vp6c.bc $W/wa
REARCHIVE=1 bash airwasm/player/build.sh $W
# to change the decoders: edit the clone, then: git -C ffmpeg diff > airwasm/ff/ffmpeg.patch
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

On by default where the browser has it. `?hwvideo=0` (or `FlashWasm.config.hwVideo = false`) turns it off, `any` also takes
the browser's software decoder, for testing without a GPU. `player.host.videoStats` counts its streams and frames; the page log says
"[video] back to FFmpeg: <reason>" when it gave up. A clone of FFmpeg patched before this session must be reset first
(`git -C ffmpeg checkout .`), then `build_ff.sh` as above.

## Session 82: AIR against Flash Player

```bash
export CHROME=/opt/pw-browsers/chromium
node airwasm/web/keytest.js         # keys, focus, clipboard, input methods, hit areas (real browser events)
node airwasm/web/settingstest.js    # the Settings panel
node airwasm/web/filetest.js        # file dialogs: load, save, download, upload
node airwasm/web/pagetest.js        # links, allowScriptAccess, allowNetworking (alone: it waits on timers)
```

Ruffle's SWF tests hold what Adobe's players print. They need a clone of github.com/ruffle-rs/ruffle outside this repository:

```bash
RUFFLE=~/ruffle OUT=/tmp/r.json node airwasm/web/ruffle.js 'avm2/focus'     # no filter: all of them, some 15 minutes
```

Our own movies with Adobe's output beside them (geometry, maths, dates, recursion, Stage3D software mode, AS2 loading AS3):

```bash
node tools/tests/adobe/run.js               # V=1 prints the differences; build.sh rebuilds the movies (Haxe 4)
```

The built-in ActionScript of the two players, by name and by code (the binary is Flash Player 35's arm64 debugger):

```bash
python3 -I tools/air/apidiff.py <AbcData.ll> <PlayerAvmCore.ll> <FP35 binary>
python3 -I tools/air/bodydiff.py $W/pl/lc/avmglue_abc.c <FP35 binary> avmglue
```

`tools/tests/airdiff.swf` and `clip.swf` print API behaviour; the `.txt` beside each is Adobe's projector's output (`drm` alone
differs on purpose). The movie's `trace()` reaches the page as `flashwasm-trace` events with `FlashWasm.config.trace = true` or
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

Ruffle's corpus: `RUFFLE=<clone> V=1 OUT=r.json node airwasm/web/ruffle.js [regex]`.

## Session 84: page parameters and the JavaScript API

Configuration and methods: docs/API.md. Test (wmode, base, scale, SetVariable, storage, ...):

```bash
PAGE=api QS='?test=1' SHOT=api.png node web/eltest.js
```

`tools/tests/src/pageapi.py` makes its movie, `tools/tests/pageapi.swf`.

## Session 85: the browser extension

```bash
bash tools/make_extension.sh [out]                                        # [out]/chrome, [out]/firefox and zips (default build/extension)
node tools/tests/extension/policy.js                                      # what a page may load through the extension
RUFFLE_JS=<unpacked npm @ruffle-rs/ruffle> node tools/tests/extension/run.js build/extension/chrome
DISPLAY=:77 FIREFOX=<firefox> RUFFLE_JS=... node tools/tests/extension/firefox.js build/extension/firefox   # Xvfb :77: headless Firefox had no WebGL
```

`extension/README.md` says how it is built and what it may do.

## Session 86: camera and microphone

```bash
node airwasm/web/capturetest.js          # WASM=<player> SETTINGS_SWF=<settings.swf> SHOTS=<dir> ONLY=<part> V=1; Chromium's fake devices
```

Its movie: `haxe -main Main -swf capture.swf -swf-version 11.8` from `tools/tests/hx/capture.hx` (copied to `Main.hx`).

## Session 87: memory

```bash
node tools/tests/leak.js [movie.swf ...]  # WASM=<player>: play and destroy() three times, nothing may stay
```
