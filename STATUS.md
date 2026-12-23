# Status

Target: Adobe Flash Player 32 (libflashplayer.so, i386 Linux NPAPI), statically lifted x86 -> C -> wasm32 (~30.6k functions, ~97 MB wasm).
See docs/NOTES.md (lab notebook) and docs/HOWTO.md (commands).

Working
- Plugin loads in wasm under a Node NPAPI host and in headless Chromium (web/), plays SWFs and presents frames.
- Differential tests vs the original player running natively (tools/difftest.sh, 0 differing pixels): shapes, animation, AS2, AS3 (haxe),
  AS3 try/throw/catch (real setjmp/longjmp via wasm EH), bitmap fill, text.
- Clean lifts reproduce the working set (tools/extra_entries.txt persists on-demand and bulk-lifted functions).
- Browser host: canvas rendering, mouse/keyboard via XEvents (click.swf verified).

Known limits
- AS3 JIT must stay off (virtual mms.cfg AS3JIT=0); NanoJIT output cannot be lifted ahead of time.
- Indirect call targets that were never lifted trap with `call_ind_miss`; fix with `tools/iter.sh` (SWF=... ) which lifts and rebuilds.
  Content not covered by the tests may hit more misses.
- Keyboard input is only wired (not verified with a test). wmode=window path is less tested than opaque. Sound, video, networking and
  NPAPI scripting are not exercised. No performance or size work done (97 MB wasm, registers as globals).

- Session 28: Firefox 155 verified (st3d 26,153,51; longloop jit=1 green; perf 60 fps) with no wasm/host change; needs Firefox 153+ (or the JSPI pref on 121-152). See NOTES.
- Session 17: startup 14 s -> ~8.2 s (MMgc scanned fake 235 MB stacks; shim now reports real stack bounds), see NOTES.

## Session 3 (release, speed, input, audio)
- Release (gen32r, -O1, EXPORTS=min RELEASE=1 ./build.sh): 93.3 MB raw, gzip-9 14.85 MB, brotli-9 8.67 MB. -O2/-Oz save only 1-3% per chunk and -O2 stalls on the 4-8 MB chunks. Dead-function elimination is not possible: call_ind references every lifted function. wasm-opt -Oz was started but not finished. tools/pack.sh writes .gz/.br; web/player.js loads flash.wasm.gz via DecompressionStream, else flash.wasm (WASM_ENC=gz|br in web/test.js). difftest passes on the release build.
- Speed (perf.swf, 60 fps AS3): the host used a 100 ms expose timer (about 10 fps) and every thread block was a wasm trap. Now NPN_InvalidateRect drives expose, rt_wake_ms drives sleeping, and thread abort uses wasm EH. Result: node 59.8 fps, browser 58-60 fps, first frame 1.3-2.4 s.
- Audio: ALSA shim (runtime/alsa_shim.c) feeds host_audio_write (node WAV dump AUDIO_WAV, WebAudio in the browser). tone.swf (SampleDataEvent, 440 Hz) verified: 440 Hz in the WAV. Timeline PCM sound (sound.swf) never opens ALSA, natively either.
- Session 4: keyboard fixed (gdk_keyval_to_unicode/XQueryKeymap shims; key difftest + browser test pass); URLLoader.load fixed (no libcurl: NPN_GetURLNotify; scripting objects disabled, relative URL resolution, browser fetch); difftest 10/10, web test passes. Stage3D: no GL imports in the plugin; native window-mode reference not obtained yet (see NOTES). Previously open items below are resolved except Stage3D.
- (old) Open: browser key test fails (key.swf never sees keyCode 66; XLookupString/X keycode mapping in gtk_shim.c written but not verified); load.swf (URLLoader.load) draws nothing in wasm while native draws red; the cause is not found (no NPN request is made).

## HW acceleration (Stage3D) - latest
- NPAPI FP32.142 has no GL/GPU backend. Switched to PPAPI FP32.0.0.403 Linux i386 (libpepflashplayer.so, GPU via PPB_Graphics3D/PPB_OpenGLES2 -> WebGL).
- Lifted+built in /home/user/work/gen_pp. Real PPB layer generated from the Pepper headers (tools/gen_ppb.py, runtime/ppb_shim.c, web/gles2.js WebGL dispatcher, web/pp.js browser host). DidCreate -> true, DidChangeView and Graphics2D frames run, no traps.
- Blocked: PPP_Instance.HandleDocumentLoad returns false so the SWF is never read; no GL calls yet; AS3JIT=0 not enforced in the PPAPI build (it never opens mms.cfg). Details and next steps: docs/NOTES.md 'PPAPI player: real PPB layer (session 5)'.

## PPAPI (FP 32.0.0.403) status
Threads: JSPI coroutines working (node 24 required). SWF still not loaded: HandleDocumentLoad returns 0 because 83dbc50 returns true (see docs/NOTES.md session 6). GPU/Stage3D, AS3JIT=0 and PP=1 difftest pending. NPAPI (gen32p) unchanged.

## PPAPI update (session 7)
Fixed PPB_Flash.GetSetting numbering (enum is 1-based), lifted all PIC switch-table cases (tools/jt_scan2.py, gen.py --add @file), serve System/mms.cfg through PPB_Flash_File_ModuleLocal.OpenFile, real fdopen. Stage3D init now reaches Graphics3D + shader compile. Blocked: AVM still JITs (setting parser never reached), trap call_ind_miss @0x1b64f50; see docs/NOTES.md Session 7. NPAPI difftest unchanged.

## PPAPI update (session 8)
Root cause of the JIT blocker: unimplemented PPB_CharSet(Dev) (mms.cfg text is converted through it) -> fixed in runtime/ppb_shim.c (also PPB_Memory(Dev)). AVM now interprets (AS3JIT=0 honoured),
GOT-relative function pointers and `sub`-form switch tables lifted (+980 functions). st3d.swf runs trap-free, HandleDocumentLoad -> 1, red SWF frame presented (204,34,34).
Still blocked: Context3D never requested from the plugin (no 3rd Graphics3D.Create, no CONTEXT3D_CREATE/ERROR) so no green frame / driverInfo yet; see docs/NOTES.md Session 8 for the next step.
Size (unoptimised -O1 gen_pp build): 183.7 MB wasm, gzip -9 22.05 MB (brotli not installed, wasm-opt not run); the 15 MB goal needs the release flags + wasm-opt.

## PPAPI update (session 9)
Stage3D works in headless Chromium through WebGL: Context3D.driverInfo "OpenGL", CONTEXT3D_CREATE fires, st3d.swf clears to green (26,153,51) (docs/pp-st3d.png), an AGAL vertex+fragment program draws a colour
triangle (docs/pp-st3dtri.png). Fixes were host-side: GL probe values, GL_EXTENSIONS string, ChromiumMapSub, GL error draining, JSPI threads in web/pp.js. Details: docs/NOTES.md Session 9.

## PPAPI update (session 10)
- Release build (tools/pp_release.sh, gen_ppr): 180.9 MB raw, gzip -9 21.25 MB, brotli 12.90 MB (under 15 MB with brotli; gzip is NOT under 15 MB). Passes st3d (green), st3dtri, st3dtex, st3ddepth, click, key in Chromium.
- Input: PPP_InputEvent implemented (mouse + keyboard); click.swf turns green, key.swf reacts to keyCode 66 in the PPAPI player. Stage3D textured quad and depth test verified pixel-exact (docs/pp-st3dtex.png, docs/pp-st3ddepth.png).
- gen32p difftest pass=10 and web/test.js ok after the shared-file changes.
- Open: gzip size (needs ~30% fewer bytes: the 141 functions >100 KB are 25% of the code; coverage-driven pruning or -Oz/wasm-opt), wheel/IME/mouse-lock, wmode=window.
- wasm-opt -Oz on gen_ppr/flash.wasm ran >75 min (3 GB RSS, no output) and was lost to a container restart; no result. Not needed for the brotli goal; retry with OPT=1 tools/pp_release.sh in a long-lived session.

## PPAPI update (session 11)
- Audio: PPB_AudioConfig/PPB_Audio/PPB_AudioOutput(Dev) implemented (runtime/ppb_shim.c, pump-driven callback -> host_audio_write -> WAV dump in node, WebAudio in Chromium). tone.swf verified: 44.1 kHz stereo, RMS 0.212 FS, 439.7 Hz (node WAV and Chromium). "Failed to enumerate audio output devices" fixed (completion callback). sound.swf (timeline PCM) never opens an audio stream (same natively): not verified.
- Perf: perf.swf and a new 60 fps Stage3D test (st3dtri60.swf) run at 57-58 fps in headless Chromium (timer jitter; CPU 50% idle, hot code = AVM interpreter). Host fix: per-GL-call regex/array in web/pp.js.
- Size: `WOPT=1 PACK=1 tools/pp_release.sh` -> wasm-opt -O1 (2.5 min): 167.9 MB raw, gzip 19.78 MB, brotli q11 10.25 MB (<15 MB, served with Content-Encoding: br by web/serve_pp.js); passes st3d/st3dtri/st3dtex/click/tone/perf. gzip still > 15 MB.
- Pruning: only 7.1% of code bytes (5114/61977 functions) run across tone/st3dtri/perf/click; lazy cold module is feasible with JSPI but needs build/lifter work (NOTES Session 11), not implemented.
- gen32p difftest pass=10, web/test.js ok (perf 60 fps) after the shared-file change.

## PPAPI update (session 12)
- Media: embedded MP3 `Sound`, `Sound.loadCompressedDataFromByteArray`, and `NetStream`+`Video` with FLV (Sorenson/MP3) and H.264/AAC (appendBytes) work in headless Chromium: audio rms 0.056-0.08, video pixels change every 600 ms. Flash decodes in software, no PPB_VideoDecoder/WebCodecs needed.
- Text: PPB_BrowserFont_Trusted implemented over canvas 2D (host_font import); device-font TextFields render, input TextField receives typed text; std::tr1 __prime_list GOT data supplied (fixed a div-by-zero). Mouse wheel (PPB_WheelInputEvent, type 5) works.
- Pacing: precise block timers + rAF-driven pump: perf.swf 59.1 fps, st3dtri60 59.3-59.5 fps (was 57.x). 600+ more functions lifted (GOT-register lea targets, vtables).
- Release (gen_ppr, WOPT+PACK): brotli q11 10.43 MB, gzip 20.04 MB; st3d/st3dtri/st3dtex/click/tone/video264/textin/perf pass. gen32p difftest pass=10.
- Startup (Session 18): table dispatch replaces the 73k-case call_ind switch; release page-load to running ~0.95 s (was ~14 s). Brotli 10.25 MB.
- Not done: IME composition events, PPB_Flash_FontFile (not requested), embedded-font/complex text shaping checks, camera/mic, networking beyond URLLoader, wmode=window, lazy cold module.

Corpus (Session 13): 23/38 PASS on wasm, no lift misses or traps. Open: SharedObject (ModuleLocal VFS), Worker busy-loop, bytearray_comp hang, bd_draw_copy alpha, urlloader_bin crash. Release and gen32p not rebuilt after host_fetch.

Corpus (Session 14): 37/40 on wasm, 35/40 native (NPAPI dropped). ModuleLocal in-memory VFS done (sharedobj passes); host_fetch crash fixed (registers saved across the Suspending import). Open: bd_draw_copy alpha multiplier of ColorTransform in draw, worker spin, txt_html hang, interpreter stack overflow in 20000-iteration loops. See docs/NOTES.md Session 14.

## Session 15
trace() output is captured to the host (rt_trace_hook, mm.cfg ErrorReportingEnable=1). Ruffle avm2 sample: 86/105 pass (incl. 11 loose). See docs/NOTES.md Session 15.

## PPAPI update (session 16)
- Startup profiled (release, headless Chromium): about 14 s = compile 2.9 s, ELF/GOT 0.8, static ctors 4.0, Flash init to first swap 2.9, DidCreate 3.7. compileStreaming, HTTP caching (ETag), dropping --liftoff-only: no measurable gain; wasm code cache / IDB Module do not work for the 168 MB module. Next: post-init snapshot (plan in NOTES Session 16). st3d and tone verified after the change.
- Session 20: NanoJIT output survey (docs/NOTES.md): AS3JIT on via `?jit=1`, dumps + opcode/ABI analysis, translator estimated small (~45 mnemonics, cdecl `Atom f(env,argc,argv)`); tools/jitsurvey/.

- Session 21: runtime NanoJIT x86->wasm bridge (`?jit=1`, web/jit.js, docs/NOTES.md Session 21): longloop 2.8 s -> 1.5 s wall, corpus 35/41 PASS with jit=1 (40/41 at jit=0); unsupported fcompp, no direct wasm->wasm calls yet.

- Session 22: JIT differential fuzzer (tools/jitsurvey/njit_diff.py, docs/HOWTO.md); fixed add-BE flags, min/max NaN, fcompp; jit=1 corpus 36/41. Open: bytearray_comp, net_sock, worker, misc_sys (suspect _setjmp from JIT code, NOTES Session 22).
- Session 23: JIT crash root cause = NanoJIT try/catch code calls _setjmp; jit.js now wraps such functions in sj_run + resume switch (NOTES Session 23). jit=1 corpus 39/41 (bd_draw_copy, worker fail; both also fail at jit=0, which is 38/41).
- Session 24: JIT runs SM64 at 13.4 fps (0.7 fps interpreter): flag state across blocks/chunks, 100k-insn cap, 4096 exec regions (NOTES Session 24).
- Session 25: JIT call overhead: lifted->JIT calls cached in dispatch ci cache (no JSPI import per call), direct call_indirect to lifted targets; jitbench 3.5 s -> 2.8 s, corpus jit=1 39/41 (NOTES Session 25).
- Session 26: Run 3 (third-party game) loads and plays at ~56-60 fps in all configs (interp, JIT, release); see NOTES.
- Standalone zip-able site: site/ + tools/make_site.sh (python3 serve.py, file picker/drag-drop SWF loader; verified st3d and longloop?jit=1 in Chromium).
- Session 27: worker test fixed (isolate-lock spin yields via tools/spinpatch.py + per-loop PPB_MessageLoop queues); jit=1 corpus 40/41 (bd_draw_copy only). NOTES Session 27.
- Session 30: jit.js pushad/popad + robust stepper fallback; Run 3 MISS not reproduced (see NOTES).
- Session 31: rainbow demo crash fixed (PPB resource buffers leaked ~35 MB/frame -> 2 GB heap OOM); see NOTES.
- Session 29: no-JSPI 'real threads' variant (shared Memory + Workers + Atomics, OffscreenCanvas): relinks existing objects with --shared-memory (no recompile); st3d/st3dtri/st3dtex/st3ddepth match the JSPI pixels; slow (perf.swf ~3.5 fps), no input/audio yet (docs/NOTES.md Session 29).
- Session 32: clean release built from HEAD (Session 27 spin patch + Session 31 resource fix); corpus 40/41 jit=0 and jit=1 (only bd_draw_copy), rainbow ~16 fps / Run 3 ~35-38 fps, no crash; site zip 15.2 MB (see NOTES).
- Session 33: threads (no-JSPI) build now 60 fps on perf.swf (was 3.5: per-worker clock offsets made Flash's timer thread sleep ~700 ms/frame), mouse/key/audio/localStorage-VFS forwarded, site falls back to it when JSPI is missing (zip 25.5 MB); Chromium + Firefox verified (docs/NOTES.md Session 33).
- Session 34: register promotion (tools/regpromo.py) of hot lifted functions: rainbow ~15 -> 19 fps in dev build; see NOTES.
- Session 35: threads build + JIT (shared table-index counter + broadcast log): Run 3 ~36-40 fps vs JSPI+JIT 38 (equal, so JSPI stays site default); fixed threads-build Chromium crashes (stale ppb_shim.o, 1 GB max heap); see NOTES.
Session 36: regpromo list (tools/regpromo_list.txt), ImageData malloc (no memset), inline lrintf: rainbow 16.5->22.8 fps, Run 3 35->52 fps
- Session 38: GL sync (getError drains, texture binding query, uniform location) removed in web/gles2.js; Run 3 ~41 -> ~48 fps; clock_time_get (70k calls/frame) needs a runtime-side fix.
- Session 37: SIMD fast paths: tools built (simdpromo/simdrelift/difftest), gen_simd built but fps/gates unmeasured; see NOTES.
- Session 39: coarse guest clock, Run 3 51 -> 55 fps (dev).
- Session 40: SIMD (MMX/SSE/SSE2) is now the default CPUID; rainbow ~20.2 -> ~21.6 fps (+7 %), Run 3 unchanged; hot SIMD list tools/simdhot_list.txt exhausted, st3d/corpus 40/41 pass.
- Session 41: Windows 7 (vendored 7.css) right-click menu, drag capture outside the canvas, SetCursor hover cursors (Chrome+Firefox verified); Flash's own menu items and custom cursor images need C shim work. See NOTES.
- Session 42: web/flashwasm.js polyfill (one script tag: auto-replaces <object>/<embed> Flash, MutationObserver, deactivates when real Flash exists, click-to-play, several players per page), threads host now has the Win7 menu/drag capture/cursors; site/demo.html. See NOTES Session 42.
- Session 43: Flash's real right-click menu (Create/Show/MessageLoop) displays in the 7.css UI; picking an item still crashes (NOTES).

- Session 44: Flash context-menu picks work (Chromium+Firefox); the crash was a 4-byte esp leak per callback in pump_loop/fm_complete. See NOTES.
- Session 45: URLRequest networking (methods, headers, POST/binary body, credentials, status + response headers, streaming download + progress, navigateToURL POST); no sockets. See NOTES.
- Session 46: player/stage sized from the SWF header + live resize (RESIZE, DPR), Win7-metric zoom-independent context menu (web/ctxmenu.css). See NOTES.
- Session 47: Settings-panel lag fixed (tr1 hash<string> hashed a garbage-length buffer; panel 5 fps -> 42 Chromium / 60 Firefox), see NOTES.
- Session 48: device text fixed: BrowserFont letter/word spacing were ignored; Arial/Times/Courier/_sans/_serif/_typewriter now use bundled Liberation fonts (web/vendor/fonts, OFL); Flash never calls PPB_Flash_FontFile (see NOTES).
- Session 49: ExternalInterface works (call page JS, addCallback -> methods on PepperPlayer / <flash-wasm-player>, JSPI build); element JS API (readyState, ready event, volume, pause/resume, callExternal). LocalConnection works inside one player only (no cross-instance bridge). See NOTES.
- Session 50: `<flash-wasm-player>` JS API verified in Chromium + Firefox (24 checks; fix: element defined at load). LocalConnection cross-instance bridge: Write broadcast via BroadcastChannel works, delivery into the receiver does not yet (opt-in `?lcbridge=1`, experimental). See NOTES.
- Session 51: LocalConnection works across player instances (two elements on a page and two tabs; Chromium + Firefox): shared-memory registry mirrored over BroadcastChannel, remote lookup override, ack only when a matching receiver consumed it; on by default (`?lcbridge=0` disables). See NOTES.
- Session 52: threads build at parity with JSPI: ExternalInterface (ExecuteScript = sync page round trip, page->AS3 calls are Promises), LocalConnection bridge, Flash context menu (pick via shared cell: the nested menu loop blocks the worker), fonts, resize, nettest verified in Chromium + Firefox; settings.sol "rewrites" = 17 incremental startup writes on an empty profile (identical writes now skipped). See NOTES.
- Session 53: bd_draw_copy NOT fixed (narrowed: the axis-aligned/null-matrix draw path ignores the cxform alpha, packer and blender verified correct; jit=0/1 differ), SHOW_ALL centring via host letterbox in the polyfill (Flash starts with stage.align TL), threads-build `volume` works (gain node in pp_t_host.js). See NOTES.
- Session 54: stage.align default solved: Flash starts with "" (native-correct); "TL" came from Haxe's flash.Boot in our test SWFs. Polyfill letterbox workaround removed (NO_SCALE SWFs get the full element); align tests added (align.hx, alignns.hx); no runtime/*.c change
- Session 55: bd_draw_copy NOT fixed (root cause narrowed: command cxform +6 aAdd holds a stale pointer half, SetColor f_0847ce0e adds it to alpha; not the lifter, not heap zeroing). No code change. See NOTES.
- Session 56: munmap leak fixed (memchurn 2 GB -> flat 256 MB), threads build ~1.2 GB -> ~0.69 GB, `-fno-strict-aliasing` fixed a miscompile (corpus 41/41, bd_draw_copy passes), direct intra-function branches (render.swf 11.6 -> ~16.5 fps, module 184.6 -> 175 MB), fresher guest clock (frame jitter SD 3.5 -> ~1.8 ms). See NOTES.
- Session 57: native baseline host (tools/native/pp: original Pepper Flash + same PPB shim). render.swf native 33.8 fps vs WASM 17-18; jitbench 220 ms vs ~1260 ms; perf.swf and the Sonic movie keep pace at 2.5-5x the CPU; native RSS 22-45 MB vs renderer 430-600 MB.
- Session 57 (cont.): drawing gap analysed (lifted rasterizer ~2x native throughout; host <13%). Options written up in NOTES: lifter displacement folding (+~4%, prototype), hand-written hot routines (+25-35%, high risk), GPU drawing (very large).
- Session 57 (cont.): displacements folded into wasm load offsets (tools/memofs.py, full rebuild): render.swf +3.8%, jitbench -3.4%, flash.wasm 175 -> 162 MB, corpus 41/41 (jit=1 and jit=0).
- Session 57 (cont.): hand-written per-pixel compositor (f_0847ba0c) is pixel-exact but no faster (16.6 vs 16.5 fps); left off. Hand rewrites not recommended; new still-frame pixel tests (renderstill, rasterpaths*). The pilot code was then removed (tests kept).
- Session 57 (cont.): per-call-site caches for calls from JIT code (web/jit.js, runtime.c jit_lookup/jit_sites): jitbench 1279 -> 1177 ms (-8%); corpus 41/41.
- Session 58: script speed. Long-running JIT loops stayed in V8's baseline code (no wasm OSR); translations now re-enter themselves to pick up TurboFan code: long loops ~40 % faster, jitbench -5..7 %. Memory-traffic removal (JIT frame slots in locals) and the bounds-check theory tested and ruled out. New V8 tick profiler with names (tools/v8prof.py), GC stress test jitgc.swf.
- Session 59: AIR SDK 32.0.0.116 iOS runtime bitcode studied (tools/air): 1133 armv7 modules, 1102 retarget to wasm32 after a layout-freeze pass; AIR zlib and ETC1 code run at native speed. No AVM1 dispatch and no JIT in the AIR runtime.
- Session 60: AIR + JIT merge study. Flash-VM/AIR-runtime split is not a thin cut (37k calls, 53k inlined layout uses, inheritance, one GC); AIR's own builds disagree on AvmCore/VTable/Traits/GC layouts; AIR Android x86 libCore.so has the JIT with symbols. Recommended: AIR bitcode engine + new wasm-emitting AS3 JIT; Flash 32 lift kept for AVM1. Follow-up: open-source avmplus (2016, MPL 2.0) has CodegenLIR/nanojit/AOT source; with JIT=0 AOT=1 HALFMOON_AOT_RUNTIME=1 it matches 95/108 AIR 32 VM struct sizes; plan: avmshell to wasm, LIR->wasm backend, then AIR.
- Session 61: AIR 32's AVM2 runs on wasm from its interpreter-library bitcode (airwasm/, 2.9 MB): avmplus headers patched to AIR's layouts (339 structs, key vtables), host + libc stand-ins, native i386 reference from the same IR. setjmp lowering made the interpreter 5-8x slower; interpsplit.py fixes it: now 1.1-1.8x native. LLVM 14 useful for reading only.
- Session 62: JIT for AIR's engine: avmplus CodegenLIR against AIR's layouts + new LIR->wasm back end; JIT-compiled functions 3-50x faster than AIR's interpreter (30M int loop 70 ms vs 3 s). GC-safety pass (GcSpill) fixes objects freed while held in wasm locals.
- Session 63: whole AIR runtime retargets (1132/1133). ARM asm: arm64-slice C bodies grafted onto the armv7 IR (A64Graft: 22 functions incl. rasterizer and VP6), NEON paths pinned off; no reachable asm traps left. Player links like `-ObjC` (66 ObjC modules + archive); Objective-C runs on a new wasm runtime (objc-lower pass + airwasm/objc); Apple frameworks to be re-implemented for the browser (in progress).
- Session 64: AIR's whole iOS player runs in the browser: Apple frameworks re-implemented over browser APIs (Foundation, CF, UIKit, CoreGraphics, CFNetwork/NSURLSession over fetch, dispatch, keychain, EAGL), GL ES -> WebGL2 through web/gles2.js with client arrays and the EAGL drawable. st3dtri60 (AGAL triangle, present per frame) renders correctly in headless Chromium at ~56 fps (docs/air-st3dtri60.png). st3d shows its first (red) frame: in direct mode AIR composites the display list only at Context3D.present.
- Session 65: AIR player plays real games: sm64 (FlasCC, Stage3D standard) in game at 30 fps (its cap), rainbow 18-20/24 fps (headless SwiftShader). JIT linked into the player, Audio Queue output, keyboard input, big-file loading, NEON tables to C, screen framebuffer fix; corpus 31/37 AS3.
- Session 66: AIR ExternalInterface 14/14, LocalConnection (made native; across players and tabs), FlashVars. AVM1: gap measured (HandleDoActions + 131 AS2 natives, 1,707 FP35 functions), FP35->AIR armv7 field matching tools (9,686 fields mapped).
- Session 67: AVM1 runs in the AIR player: CorePlayer::HandleDoActions lifted from FP35 arm64 with fp35lift (230 functions, tables generated by tools/air/fp35tables.py, MMgc calls through a bridge); AVM1 smoke tests 7/7; AS2 natives next.
- Session 68: AIR player at FP32 level and past it: AS2 (FP35's setup movie), mouse/wheel/cursor/HiDPI, device text, context menu with the movie's items and built-ins, Settings panel, persistent SharedObjects, `<flash-wasm-player>` engine 'air'. BlurFilter crash fixed (grafted code's secrets). Speed: O2 for wasm + rasterizer NEON paths as SIMD128 (render 27.5 -> 23.9 ms/frame, about 2x the FP32 build). Memory flat over 60 s. Corpus 41/41 (AS2 4/4).
- Session 69: AIR player rebuilt from scratch (HOWTO now has every step); JIT fixes: compiled invokers through the wasm back end, Number-returning calls via airjit_dcall (signature mismatch with delegateInvoke); JIT always linked; corpus 41/41; AIR-only release site. Flash 32 still plays video that AIR cannot (Sorenson, H.264).
- Session 70: Flash Player 32 engine removed (last at 008201f); AIR is the only engine: flashwasm.js, make_site.sh, eltest.js AIR-only; corpus 41/41, element API tests all ok. Video still a known gap.
- Session 71: Settings panel is FP35's own Settings movie (tools/air/fp35settings.py, played in a second player); Key.isDown works (CTPlayer::IsKeyDown via plat/keystate.c); DefineFunction2 GC crash fixed (DebugRegisterRecord freed the FP35 way); sound clock no longer freezes stream-synced movies after the first click; CG text red/blue fix. Corpus 41/41.
- Session 72: isle.swf: JIT shares wasm locals (V8's 50,000-local limit rejected a huge method); NSSet retains members (InterruptionListener copyWithZone:); Firefox 115: second player without wasm tail calls (air_player_nt.wasm, ~6-10% slower), picked by feature detection. Safari 14 paused (known gap).
- Session 73: movies see Flash Player's "remote" sandbox instead of AIR's "application" one (Security.allowDomain no longer throws #3207, sandboxType "remote", saves unchanged); loaderInfo.url / loaderURL give the SWF's web address (sitelocks); new corpus test sec_sandbox.
- Session 74: SharedObjects as in Flash Player: movies keep their web address inside the runtime (remote sandbox, #SharedObjects/<random>/<host>/<path>/<name>.sol), 100 KB per site, flush() "pending" with Flash Player's own storage request and Flush.Success/Failed events; new corpus test so_rules (43/43).
- Session 75: a SWF loaded into new ApplicationDomain() no longer inherits the main movie's classes (creator5_b21 VerifyError #1053); web movies see Flash Player's ActionScript API (FP API series, AIR-only classes and members hidden by tools/air/airapi.py, ContextMenuBuiltInItems.clone added; diff tool apidiff.py); corpus 45/45.
- Session 76: Settings panel drawn inside the player, movie dimmed behind it, input only to the panel, none when the player is smaller than the panel (FP35 CanDisplay); rasterizer NEON paths were off since Session 68 (retarget.sh set AIR_NEON too late), on again, plus a SIMD 3D bitmap blit (plat/raster3d.c): 3D rainbow 45 -> ~28 ms a frame; the site's Browse loads another SWF without a reload (player.stop frees sound and WebGL).
- Session 77: bug compatibility follows the SWF version as in Flash Player (AIR gave the main movie the latest), so SWF 9/10 movies no longer throw #2109 on a goto to a missing label (algorithmcrew_109 plays); the throw trace shows the AS3 stack.
- Session 78: UITextField / UITextView for AIR's text editor, so clicking an input text field no longer stops the player (stick-rpg name field); typing goes to the Flash field.
- Session 79: text field caret, selection, clipboard and Edit menu, right-click rules, custom cursors and Mouse.hide, all checked against Adobe's projectors; memory use cut (sm64, isle); isle transitions, penguins freeze and SonicSpindrift start fixed; big blurs faster and still byte-identical (zook); tools/build_all.sh builds everything from scratch.
- Session 80: video. NetStream, Video and StageVideo play FLV and MP4 (Sorenson, VP6, Screen Video, H.264; MP3, AAC, Nelly, Speex, ...) on AIR's own pipeline with FFmpeg's H.264, AAC and MP3 decoders patched to Flash's; pictures compared pixel for pixel, sound and events against Adobe's projectors; AIR's threads run as coroutines.
- Session 81: H.264 decodes in the browser's hardware decoder (WebCodecs) where there is one, with FFmpeg taking over mid-stream if it fails; SIMD colour conversion and mipmaps; 1080p plays every frame (38% of the page's thread through WebCodecs). Not yet tried on a real GPU.
- Session 82: what AIR does otherwise than Flash Player, found with our own movies in Adobe's projectors and Ruffle's 4,707 SWF tests: desktop API, Clipboard, Settings panel, links and page security, keyboard, focus, input methods, file dialogs, Pixel Bender shaders.
- Session 83: bitmaps, filters, colour transforms and JPEGs equal Adobe's Windows player pixel for pixel; full screen, fscommand, signed Flex libraries; sockets and RTMP through a WebSocket proxy; ActionScript Workers (JSPI); four Stage3Ds. Ruffle's suite: 3,988 pass, 372 pass loosely, 347 to go, about 84 of which print what Adobe prints.
- Session 84: blends and filters about as fast as Adobe's Windows player, same pixels; HTML parameters (scale, salign, bgcolor, wmode=transparent, base, ...), addresses relative to the page, the plug-in's JavaScript methods (SetVariable, ...) and a configuration API for webmasters (docs/API.md).
- Session 85: a Chrome and Firefox extension (extension/): plays Flash on any page in place of Flash Player and Ruffle, on strict pages too, with cross-site loads by Flash's own rules and a socket proxy setting.
- Session 86: camera and microphone: Flash Player's privacy question, then the browser's; pictures, sound, echo cancellation, status events, the Settings panel's tabs, publishing over RTMP (Sorenson, Nellymoser, Speex).
- Session 87: less memory: a destroyed player is freed completely (72 MB stayed per restart), a movie's file is kept once, big blurs need no second full-size buffer, large blocks are given back when freed; no waiting for the GPU in multisampled drawing.
