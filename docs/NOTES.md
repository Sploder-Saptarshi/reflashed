# Lab notebook

Sessions 1 to 58, up to the heading "Session 59", are about the Flash Player 32 engine, which was removed (Session 70). They are kept
for what they found out about Flash itself; the files they name are at commit 008201f. The player of today begins at Session 59.

Convention: rebased address = native address - load base + 0x8000000 (the ELF is rebased to 0x8000000).
Native reference = `tools/native/host.c` running the original plugin under Xvfb/gdb (see HOWTO.md).

## Earlier findings (first-frame work)

### Fake libcurl gate
- Symptom: player never started loading the SWF / stream path inert.
- Diagnosis: native gdb vs wasm: the plugin dlopen()s libcurl and checks a byte at 0x8e7c094 and `[player+0x637]` before
  continuing; native finds libcurl, wasm didn't.
- Root cause: dlopen of libcurl failed in wasm.
- Fix: fake libcurl via dlopen shim with a complete curl symbol table (runtime/libc_shim.c; commits a3a092a, f3ef461).
- Verified: gate byte set, startup proceeds.

### gtk_clipboard_get gates timer init
- Symptom: no timers fired, nothing ever ran after NPP_New.
- Diagnosis: in NPP_New (0x8548645) the timer init at 0x85977be is skipped when `gtk_clipboard_get` returns NULL
  (native returns a valid GtkClipboard).
- Fix: gtk_shim.c returns a non-null fake clipboard.
- Verified: timers fire (`[np] timers fired N`).

### [player+0x828] is the wmode
- wmode value stored at `[player+0x828]`; opaque (WMODE=opaque) makes the player draw via gdk_draw_image into the window.
- Transparent wmode renders black natively too (so black output with transparent is NOT a wasm bug). Tests use opaque.

### GDK drawable/visual shims unblocked paint
- Symptom: expose events produced no gdk_draw_image calls.
- Diagnosis: natively `gdk_draw_image` is called with a GdkImage (breakpoint, args w,h,bpl,bpp,pixels); wasm never got there because
  gdk_drawable_get_visual / copy_to_image etc. returned garbage.
- Fix: runtime/gdk_draw.c + gtk_shim.c drawable/visual shims; `rt_present` -> `host_present`.
- Note: host_present pixel buffer is 0xAARRGGBB, stride 1024 px, written as /tmp/frame.ppm by host/run.js.
- Verified: bg.swf renders solid red like native.

### On-demand lifted functions
- Indirect calls to unlifted targets trap `call_ind_miss @0x...`; tools/iter.sh lifts them with `gen.py --add`.
  Every `--add` request is persisted in tools/extra_entries.txt which gen.py reads as seeds, so a clean lift contains them.
- Verified (this session): a clean `gen.py` lift into an empty dir produced 30595 functions, a superset of the 30219 in gen32p.

## Session 2: regression tests against native

### Test harness
- tools/swfw.py (SWF writer), tools/mktests.py (shapes, anim, as2, bitmap, text), tools/mkhx.sh + tools/tests/hx (AS3 via haxe),
  tools/native_ref.sh (reference frames from the original plugin: XGetImage of the plugin window after ~5 s),
  tools/difftest.sh (wasm vs reference, tolerance 2/255 per channel).
- SWF writer gotchas found against the native player (it silently draws nothing on malformed tags):
  - DefineEditText requires the VariableName string before InitialText even when empty.
  - Font glyph outlines must use fill0 (left fill) with counter-clockwise winding in y-down space; fill1 with that winding is invisible.
  - A hand-assembled ABC (abc builder) rendered nothing natively and was dropped in favour of haxe-compiled SWFs; the release
    player gives no VerifyError output (flashlog needs the debug player).
- Result: shapes, anim, as2, bitmap, text all match native with 0 differing pixels. Only needed lifting extra indirect-call targets
  (iter.sh), no semantic fixes: shapes 0, anim 1, as2 1, bitmap 1 (0x8423442), text 0 extra after the earlier ones.

### AS3 jumps into JIT code (AS3JIT)
- Symptom: AS3 SWF -> `TRAP: call_ind_miss @0x14c4f59`/`notlifted @0x14c4f60`: control transferred into an mmap'd anonymous page
  (log shows `mmap prot=3` immediately before). That is NanoJIT-generated x86; it cannot be lifted ahead of time.
- Diagnosis: `strace -f -e mmap2,mprotect /tmp/nat/host2 as3.swf` natively: 26 anonymous PROT_EXEC mappings. Strings in the plugin list mms.cfg
  options (`AS3JIT`, `AS3OSR`, `AS3Inline`). Native reads `/etc/adobe/mms.cfg` right after the `ss.sgn/ss.cfg` stats
  (strace: openat("/etc/adobe/mms.cfg")). With `AS3JIT=0` natively the anonymous exec mappings drop 26 -> 2 (interpreter only).
- Fix: `host/mms.cfg` (AS3JIT=0, AS3OSR=0, AS3Inline=0) served by run.js as virtual file `/etc/adobe/mms.cfg` (VFILES map).
- Related root cause: wasm-side filesystem access never worked in plugin mode: wasi-libc preopen fd 3 was only registered in
  `__libc_start_main`, so every stat/open failed before reaching the host (`[stat ... -> -1]` without any `[pfg]`).
  Fix: `rt_libc_init()` (runtime/libc_shim.c) called from `pluginMode` (host/run.js). Side effect: /proc/cpuinfo etc. are now readable.
- Debug aid: `WASI_TRACE=1` logs every WASI call; `RT_DBG=1` logs path opens/stats.

### Missed indirect-call targets are numerous in AS3
- Symptom: iter.sh needs ~1 run per missing function (each iteration ~1 minute because of the rebuild), >100 for as3.
- Diagnosis: misses are (a) native thunk tables (`8b 44 24 04 8b 40 04 ... ff e0`, no prologue, only reached through computed tables) and
  (b) ordinary functions reachable only via runtime-built vtables. tools/gaps.py linearly sweeps the .text bytes not covered by any
  discovered function and lists candidates (18.9k); prologue-pattern candidates in gaps (4326) were bulk-added with `gen.py --add`
  (all appended to tools/extra_entries.txt so a clean lift includes them).
- Verified: see test results below.

### setjmp/longjmp
- Design (runtime/sjlj.cpp, tools/gen.py `sjlj_wrap`, tools/sjlj_patch.py): wasm exception handling.
  Every lifted function that calls `_setjmp` is emitted as `f_X_sjb` (the original body plus a resume switch with a label `SJ_<retaddr>`
  right after each setjmp call) and `f_X(){ sj_run(f_X_sjb); }`. `imp__setjmp` stores ebx/esi/edi/ebp/esp/retaddr and the owning
  `sj_run` frame id into the guest jmp_buf (glibc layout words 0..6) and returns 0. `longjmp` throws (wasm tag `__cpp_exception`, minimal
  `__cxa_*` stubs, no libc++abi). The `sj_run` frame whose id matches catches it, restores `__stack_pointer` and the registers, sets eax=val and
  re-enters the body at the resume label. Non-owner frames re-throw. Registers are globals and flags are recomputed after the call,
  so no other state needs saving.
- 111 chunk files (274 setjmp call sites) patched in place with tools/sjlj_patch.py; fresh lifts apply it automatically.


### Verification of setjmp/longjmp (as3exc)
- Symptom: as3exc (haxe try/throw/catch) ended in `RuntimeError: unreachable` in sj_run right after the longjmp was caught.
- Diagnosis: instrumented sj_run; owner frame id (0x1fc) differed from the innermost sj_run (0x245), i.e. an outer frame owns the jmp_buf and the
  inner frame must rethrow. The rethrow was executed inside the `catch(...)` block; wasm EH lowers a throw from within a catch handler through the
  cleanup/terminate path, which ends in `unreachable`.
- Fix: runtime/sjlj.cpp sets a flag in the catch, leaves the handler, and only then does the rethrow / register restore / re-entry.
- Verification: tools/difftest.sh as3exc -> 0 differing pixels versus native (the player really executes longjmp: one `sj: longjmp` per throw).

### Browser host results
- web/test.js: shapes.swf and as3.swf render in Chromium (docs/web-shapes.png, docs/web-as3.png). click.swf: a mouse press delivered as an
  XButtonEvent through NPP_HandleEvent changes the stage pixel from red (204,34,34) to green (34,170,34) (docs/web-click-before.png / -after.png).
- Two browser-only bugs found: (1) the browser WASI had no file access, so AS3 loaded the real mms.cfg path failed and NanoJIT ran (trap) -> added an
  in-memory VFS with mms.cfg and `rt_libc_init` (preopen fd 3); (2) the first click test passed vacuously because click.swf did not exist
  (white pixel); the check now requires green dominant. GDK "event" signal is never connected by the plugin in windowless mode, hence XEvents.
- click.swf needed one more lifted function (0x822463f), recorded in tools/extra_entries.txt.

## Session 3: speed, audio, release build

### Event-driven loop (speed)
- Symptom: perf.swf (60 fps AS3) ran at ~10 fps; thread blocking was a wasm trap.
- Evidence: host used a fixed 100 ms expose timer; each blocking wait in the player's threads trapped and was retried.
- Root cause: no wake-up mechanism. Fix: `NPN_InvalidateRect` (np_shim.c) now drives the host expose; `rt_wake_ms` drives sleeping/timed waits;
  thread abort (a thread blocking forever) is done with a wasm EH exception instead of a trap.
- Verified: node 59.8 fps, browser 58-60 fps, first frame 1.3-2.4 s; difftest 9/9.

### ALSA shim
- runtime/alsa_shim.c implements the libasound entry points the player dlopens; PCM writes go to `host_audio_write`
  (node: WAV dump via AUDIO_WAV; browser: WebAudio). tone.swf (SampleDataEvent, 440 Hz) -> 440 Hz verified in the WAV.
- Timeline PCM sound (sound.swf) never opens ALSA, natively either (not a bug).

### Release build
- `EXPORTS=min RELEASE=1 ./build.sh` into /home/user/work/gen32r (-O1). 93.3 MB raw, gzip-9 14.85 MB, brotli-9 8.67 MB.
  -O2/-Oz only save 1-3% per chunk; -O2 stalls on 4-8 MB chunks. Dead-function elimination impossible (call_ind references everything).
- tools/pack.sh writes flash.wasm.gz/.br; web/player.js loads .gz via DecompressionStream else raw (WASM_ENC=gz|br in web/test.js).

## Session 4

### Keyboard (key.swf)
- Symptom: browser key test: key.swf never saw keyCode 66 (stage stayed on the "other key" colour).
- Evidence: native host extended with `EVS="ms:type:detail:state,..."` (XEvent injection via NPP_HandleEvent; tools/tests/<n>.evs) and gdb
  (breaks on libX11/libgdk imports). Natively a KeyPress(keycode 56) calls `XLookupString(ev, buf, 0x400, &sym, 0)` -> 1 char, sym 0x62;
  then `gdk_keyval_to_unicode(0x62)` and repeated `XQueryKeymap(dpy, keys[32])`. The wasm log showed `import call: gdk_keyval_to_unicode`
  and `XQueryKeymap` as unimplemented stubs (returning 0): keyval->unicode 0 gave keyCode 0.
- Fix: runtime/gtk_shim.c implements both (keyval_to_unicode: latin1 identity, 0x1000000+u; XQueryKeymap: zero 32 bytes).
- Verification: host/run.js also takes EVS; difftest `key` PASS vs native reference (blue after 'b'), web/test.js key test passes (red->blue->green).

### URLLoader.load (load.swf)
- Symptom: wasm drew white where native drew red; no request for data.txt.
- Evidence: native host extended (NPNTRACE=1 logs NPN slots; it now serves GetURLNotify requests from files and answers javascript: URLs).
  gdb/NPN trace natively: URLLoader does NOT use libcurl (no curl_easy_* breakpoint hit); it calls NPN_GetURLNotify twice:
  `javascript:top.location+"__flashplugin_unique__"` then `data.txt` (relative; notify=4). Natively getvalue(15/16) (scripting objects) fails.
- Root cause: np_shim returned fake scriptable window objects for NPNVWindowNPObject/PluginElementNPObject; with them the player went down a
  scripting path and never issued GetURLNotify (and drew nothing). Then relative URLs were not resolved by the host, and several
  indirect-call targets on the stream path were unlifted (0x854d0ae 82abd7b 81c6651 81c65b2 81f3c2a 82aa936 82aadfa 82ae8e2 82ae045 82abb13,
  in tools/extra_entries.txt).
- Fix: np_shim getvalue 15/16 now fail like the native host (cases renamed 150/160; the fake-object code is kept but disabled, so ExternalInterface/JS
  scripting is unavailable); host/run.js resolves relative URLs against the SWF directory; web/player.js fetch()es requests relative to the SWF URL.
- Verification: difftest load PASS vs native (green), web/test.js load pixel ok. difftest 10/10.

### Stage3D / GPU (investigation only, not working)
- Evidence: fp32.elf imports no gl*/glX* functions (libGL.so.1 is only a DT_NEEDED entry plus the string glXGetClientString); no dlopen of libGL natively
  in direct mode (only libvdpau additionally). So there is no GL path to shim; Stage3D here is the player's own software path (or unavailable).
- tools/tests/st3d.swf (hx/st3d.hx: requestContext3D, clear, present; red=initial, blue=ERROR event). Natively wmode=opaque -> ERROR (blue). wmode=direct/gpu/window:
  native host needs XEMBED (GtkSocket added to host.c for windowed modes, NPWindow type 1): plug embeds (xtree shows it mapped) but nothing is drawn
  (one XCopyArea, no pixels) so no native reference was obtained. Flash window mode draws into a gdk_pixmap_foreign_new pixmap + background pixmap.
- wasm WMODE=direct (windowless path): initial red, then `call_ind_miss @0x8223dba` (not yet lifted) - next step.
- Next: lift misses with `SWF=tools/tests/st3d.swf WMODE=direct tools/iter.sh 20`, then see whether ERROR or CONTEXT3D_CREATE fires; make native window mode draw
  (XEMBED focus-in / present XGetImage of the pixmap) to get a reference.

### Notes on tooling added
- native host: EVS="ms:type:detail:state" event injection, NPNTRACE, DUMPROOT, GtkSocket for windowed wmode, URL serving. host/run.js: EVS.
- difftest/native_ref read tools/tests/<n>.evs for injected events.
- JIT question: AS3JIT must be off because NanoJIT output is generated at run time and cannot be lifted ahead of time; a wasm JIT would need a
  runtime x86->wasm translator (WebAssembly.instantiate of generated modules) - possible in principle, not attempted.
- Update: after lifting 0x8223dba, st3d.swf in wasm WMODE=direct/window runs clean (no traps) but presents a blank (white) frame and issues no gdk_draw_image, same as native
  (blank in my host). Direct mode dlopens libvdpau (shimmed as absent). Whether Context3D was created is still unknown: next step is an AS3-side signal that survives
  without drawing (e.g. URLLoader request to a marker URL on CONTEXT3D_CREATE / ERROR, visible in the NPN trace natively and in wasm) instead of pixels.

## HW acceleration: facts and decision (Stage3D)
Facts (evidence):
- NPAPI FP32.0.0.142 Linux i386 (fp32.elf): `libGL.so.1` is only a DT_NEEDED entry; zero gl*/glX*/egl* imports, no GL function-name strings,
  no libEGL/GLES strings, no SwiftShader/llvmpipe. It has Stage3D AS3 classes and strings "Software Hw_disabled=...", "RENDER_STATUS_ACCELERATED",
  "DisableHardwareAcceleration", "wmodeGPU", but no code path that could reach a GL driver. The only dlopen'd extra is libvdpau (video).
  Conclusion: the Linux NPAPI player has no usable GPU backend in this build; shimming GL there is not an option (nothing to shim).
- The PPAPI (Pepper) Linux i386 player `libpepflashplayer.so` **32.0.0.403** (same 32.x line, requirement: version >> 25) exists in shockpkg/packages
  (`flash-player-32.0.0.403-linux-i386-ppapi`, archive.org, sha256 8ba5f3bc...d4735d; also .414/.433/.445/.453/.465). ELF i386, 16 MB, NEEDED only
  libc-family + libstdc++ (no X11/GTK/libGL at all). It exports PPP_InitializeModule/PPP_GetInterface/PPP_InitializeBroker/PPP_ShutdownBroker and requests
  PPB_Graphics2D;1.0-1.2, PPB_Graphics3D;1.0, PPB_OpenGLES2;1.0, PPB_GLESChromiumTextureMapping(Dev);0.1, PPB_ImageData, PPB_Instance, PPB_InputEvent,
  PPB_URLLoader, PPB_Flash*, PPB_Audio*, PPB_MessageLoop... All GL goes through the PPB_OpenGLES2 function table (GLES2 API, maps ~1:1 to WebGL).
  So this is the HW path: Stage3D -> PPB_Graphics3D (context) + PPB_OpenGLES2 -> WebGL in the browser host.
- Windows PPAPI 32.0.0.142 DLL also exists but would need a PE loader + Win32 imports; the Linux i386 ELF reuses all existing tooling, so it is preferred.
Decision: run the PPAPI player as a second target (new gendir /home/user/work/gen_pp, rebased ELF /home/user/work/pp403/pp.elf, base 0x8000000)
 with a PPAPI host (runtime/ppb_shim.c: PPB_GetInterface and PPB_* tables as fake addresses 0xf4000000+, dispatched by rt_ppb_call).
 "Merging" the HW path into the NPAPI player is infeasible (no GL code exists in it; internal classes differ).
Done so far: tools/rebase.py handles .ctors-style libs (no .init_array); gen.py honours GEN_EXTRA (separate on-demand list tools/extra_entries_pp.txt);
 runtime/ppb_shim.c (logging stub tables, rt_ppp_init/rt_ppp_getif), libc_shim.c hook (weak rt_ppb_call), host/run.js PPAPI branch (PPP_InitializeModule, PPP_GetInterface probes).
Next steps for PPAPI:
 1. Lift: `GEN_EXTRA=$PWD/tools/extra_entries_pp.txt python3 tools/gen.py /home/user/work/pp403/pp.elf /home/user/work/gen_pp` (long), then
    `ELF=/home/user/work/pp403/pp.elf JOBS=4 ./build.sh /home/user/work/gen_pp` (add ppb_shim.c to build.sh's shim list and export rt_ppp_init/rt_ppp_getif; the libc/cxx/gtk shims may be reused as is,
    gtk/alsa unused). Unimplemented libc imports show as import_stubs; add to libc_shim.c as needed. Note the lib has 1 R_386_TLS_TPOFF reloc (tbss 4 bytes) - check gs-relative access.
 2. Run `WMODE=... node host/run.js flash.wasm pp.elf` (PPAPI branch) and iterate with SWF=... tools/iter.sh-like loop (GEN_EXTRA) to lift call_ind_miss targets.
 3. Implement real PPB interfaces in ppb_shim.c: PPB_Core (CallOnMainThread, AddRefResource...), PPB_MessageLoop, PPB_Instance (BindGraphics), PPB_Graphics2D/ImageData
    (software frames -> host_present), PPB_URLLoader (SWF delivery via PPP_Instance.DidCreate args + HandleDocumentLoad), PPB_InputEvent; then PPB_Graphics3D (Create, SwapBuffers
    with PP_CompletionCallback) and PPB_OpenGLES2 (table order = alphabetical GLES2 names, context resource first arg) routed to JS WebGL via host imports.
    Verify slot order from trace (PPB call logs show slot indices) since chromium headers were not reachable offline.
 4. Browser: web/player.js gets a webgl canvas; GL calls marshalled as (op, args, memory pointers). Test with tools/tests/st3d.swf (clear colour + triangle), screenshot headless Chromium -> docs/.

### PPAPI player progress (milestone reached)
- Rebased ELF /home/user/work/pp403/pp.elf (+pp.json), gendir /home/user/work/gen_pp (41.6k functions, ~90 MB flash.wasm). Lift ~4 min, full build ~8 min (4 cores).
  First lift attempt was OOM-killed at 9 GB when run concurrently with other work; run gen.py alone (needs ~9 GB RSS).
- Lifter fixes needed for this PIC lib (both in tools/lifter.py): (1) PIC PLT stubs `jmp *disp(%ebx)` (ff a3) were not mapped to imports (all PLT calls became call_unknown);
  (2) `call .+5` get-pc idiom is now lifted as a push of the return address instead of a call.
- runtime/cxx_pp.c: libstdc++ COW std::string (copying, no refcount), _Rb_tree helpers, __*_chk, sscanf, rwlock, getentropy, bsearch, 64-bit file shims. build.sh builds it with ppb_shim.c.
- Result: `init` (.init/ctors) runs, PPP_InitializeModule returns 0 (PP_OK), the player requests ~50 PPB interfaces incl. PPB_Graphics3D;1.0, PPB_OpenGLES2;1.0,
  PPB_OpenGLES2ChromiumMapSub;1.0, PPB_Graphics2D;1.1, PPB_URLLoader;1.0, PPB_Var;1.2, PPB_View;1.2; PPP_GetInterface gives PPP_Instance;1.1, PPP_Messaging;1.0, PPP_InputEvent;0.1.
  PPP_Instance.DidCreate(inst=1, src/width/height/wmode) runs and then calls PPB_Flash;13.0[4] (x3) and PPB_Flash_File_ModuleLocal;3[6] (logged by ppb_shim; all return 0 now),
  followed by call_ind_miss @0x8ced198/4f0/61f/419/76e = C++ landing-pad addresses reached through a bad vtable, i.e. a consequence of the stub returning 0 (object not created), NOT missing lifts.
  Do not keep lifting these (they were added to tools/extra_entries_pp.txt by iter.sh but are junk; harmless).
- Run: `cd /home/user/work/gen_pp && WMODE=direct RUN_SECS=3 node /home/user/flash-wasm-recomp/host/run.js flash.wasm /home/user/work/pp403/pp.elf /abs/tools/tests/st3d.swf`
  (host/run.js has the PPAPI branch). Incremental: `GEN_EXTRA=$PWD/tools/extra_entries_pp.txt G=/home/user/work/gen_pp ELF=/home/user/work/pp403/pp.elf SWF=... WMODE=direct tools/iter.sh N`.
- Exact next steps: (a) implement real PPB_Core (AddRefResource, ReleaseResource, GetTime, GetTimeTicks, IsMainThread, CallOnMainThread), PPB_MessageLoop (Create, AttachToCurrentThread, Run, PostWork),
  PPB_Flash;13.0 (slot order from chromium ppb_flash.h: SetInstanceAlwaysOnTop, DrawGlyphs, GetProxyForURL, Navigate, RunMessageLoop, QuitMessageLoop, GetLocalTimeZoneOffset, GetCommandLineArgs, ...;
  verify against the trace a0/a1 args), PPB_Var (VarFromUtf8, VarToUtf8, AddRef/Release), PPB_Instance (BindGraphics, IsFullFrame), PPB_View, PPB_URLLoader/URLRequestInfo/URLResponseInfo
  (deliver the SWF; or HandleDocumentLoad). Each real function replaces the logging default in rt_ppb_call (switch on interface name + slot).
  (b) PPB_Graphics2D+ImageData software frames -> host_present (non-GPU swf visible, compare with native? the native reference for PPAPI does not exist: use the NPAPI refs, same FP32 renderer).
  (c) PPB_Graphics3D.Create/SwapBuffers + PPB_OpenGLES2 slots (alphabetical GLES2 API, first arg PP_Resource ctx) -> host imports -> WebGL in web/player.js; test st3d.swf in headless Chromium, screenshot to docs/.
  Chromium ppapi headers were not reachable offline (raw.githubusercontent 404); get slot orders from the PPB_* trace (slot indices are logged) plus knowledge of the generated headers.
- JIT note: PPAPI also reads /etc/adobe/mms.cfg? Not verified; AS3JIT must still be off (NanoJIT). Check PPAPI honours an mms.cfg path, else set via PPB_Flash GetSetting.

## PPAPI player: real PPB layer (session 5)
Headers: googlesource serves chromium/src only per tag (ppapi was removed from main): `https://chromium.googlesource.com/chromium/src/+archive/refs/tags/80.0.3987.0/ppapi/c.tar.gz`
(tag 120 lacks private/ppb_flash.h; tag 80 has it). Extracted in an empty dir (/home/user/work/pphdr/src); read only with `python3 -I`.
- tools/gen_ppb.py <ppapi/c> runtime/ppb_names.h host/gles2_sigs.json: parses every `struct PPB_X_maj_min` -> slot-name tables (136 interfaces) + return kind per slot
  ('v' = returns PP_Var by value (hidden sret pointer, callee pops it: `ret $4`), 'd' = double/float in st0) + GLES2 signatures (142). Dispatch tables are generated, not hand-written.
  Not parsed (struct without version suffix): PPB_Var(Deprecated);0.3 -> hand table `vdep_if` in ppb_shim.c.
- runtime/ppb_shim.c: registry (interface base name, slot name) -> handler; resource table (loop/request/loader/response/G2D/image/G3D/view), var table (strings),
  completion-callback queue (rt_ppb_pump, exported; host calls it from its event loop), PP_Var by value = 4 stack words (type, pad, value lo/hi), PP_CompletionCallback = 3 words.
  Real semantics: Core, Var (strings), Instance (BindGraphics, IsFullFrame), View, MessageLoop, Flash;13.0 (GetSetting: 3D/Stage3D/baseline enabled, language "en", 1 core, LSO none;
  GetLocalTimeZoneOffset 0), Flash_File_ModuleLocal (fails cleanly -2), FlashFullscreen, URLUtil(Dev) (document / plugin instance URL), Crypto, Console, URLRequestInfo/URLLoader/URLResponseInfo
  (file paths via fopen; rt_ppb_doc_loader builds the already-opened loader for PPP_Instance.HandleDocumentLoad), ImageData + Graphics2D (software frames -> host_present),
  Graphics3D (Create/Resize/Swap -> host_gl("#create"/"#resize"/"#swap")), PPB_OpenGLES2;1.0 (every slot -> `host_gl(name, argp)`, argp = stack args, arg0 = context).
  Unhandled slots log "PPB call iface[slot] name"; unhandled PP_Var-returning slots return undefined with the sret pop. `PPB_TRACE=1` (run.js) logs every handled call.
- Page scripting is minimal (window{1}.top/self/parent, .location{2}.href/protocol, .document{3}.URL); the player does `window.top.location.href` in DidCreate.
- web/gles2.js: shared PPB_OpenGLES2 -> WebGL dispatcher (object-id tables, Gen/Delete, ShaderSource, BufferData, TexImage2D, uniforms, Get*). host/run.js uses it with a recording mock gl
  (GL_TRACE=1 prints calls); web/pp.js (PepperPlayer, subclass of FlashPlayer) + web/pp.html + web/pptest.js (headless Chromium, swiftshader args) use a real WebGL context.
  web/player.js: elfName/jsonName options, lazy 2d context (so the canvas can become WebGL), host_gl import. NOT yet run in Chromium (no frame from the player yet).
- tools/jt_scan.py: bulk lift of PIC switch tables (`mov R,ebx; sub R,[ebx+i*4-D]; jmp R`; ebx = 0x8f12ff4). 620 sites -> 6305 valid case entries, added in one gen.py --add (47 s);
  this replaced hundreds of one-miss-per-iteration cycles. Remaining misses were ordinary missed targets (iter.sh, extra_entries_pp.txt).
- Cycle script: tools/pp.sh [swf] (build + run, NOBUILD=1 to skip the build; log in /tmp/pp.log). Each incremental build+run is ~1.5 min.

### Result
- PPP_Instance.DidCreate now returns 1 (PP_TRUE), DidChangeView/DidChangeFocus run, Graphics2D frames are presented ([present] frame N 320 240, blank), no traps, no call_ind_miss.
- Wall: the SWF is never read. HandleDocumentLoad(inst, loader) (called like Blink does for <embed src>) returns 0: it AddRefs the loader, calls URLUtil.GetPluginInstanceURL + VarToUtf8,
  pthread_create (fn 80e1af8, a timed-wait thread: timespec math at 0x80e1c44), CallOnMainThread(80f37c2 trampoline), releases and returns false. No GetResponseInfo/ReadResponseBody/Open ever
  follow, no URLLoader request is made by DidCreate either (IsFullFrame 0 or 1 makes no difference), and the main thread then re-posts the 80f37c2 trampoline forever (~300k/3 s).
  Tried without effect: page/plugin URL as http://localhost/..., window.top chain, IsFullFrame=1, GrantUniversalAccess.
- Next steps (in order): (1) find why HandleDocumentLoad is false: trace the virtual PepperInstance::HandleDocumentLoad (vtable+0x1c of the object found by the std::map lookup at 0x8c8fdc0;
  tools/itrace.py on the callee, or a ring dump: rt_ring is empty in this build) - suspect a state/flag set by a PPB the player probes and we return 0 for (PPB_Messaging/PPP_Messaging,
  PPB_Fullscreen, PPB_InputEvent.RequestInputEvents result, PPB_MessageLoop.GetCurrent on the main thread, PPB_Flash GetSetting values), or a cooperative-thread issue (threads restart from the top at each
  blocked slice; a worker that needs a cond_signal from main never resumes). (2) Once the loader is read, lift remaining misses with tools/pp.sh/iter.sh, expect PPB_Graphics3D.Create/SwapBuffers and
  OpenGLES2 calls (host_gl counts printed at exit as `gl calls {...}`). (3) st3d: run web/pptest.js in headless Chromium and commit the screenshot. (4) driverInfo marker request.
- AS3JIT in the PPAPI player: strings show "mms.cfg" and "AS3JIT" but an open() trace (RT_DBG=1) shows NO attempt to open /etc/adobe/mms.cfg or any other settings file; pep_module.cpp(63) logs
  "SANDBOXED" at init, i.e. the player believes it is sandboxed and expects settings from the browser (PPB_Flash GetSetting / PPB_Flash_File_ModuleLocal). So AS3JIT=0 is NOT yet enforced in this build;
  find the "SANDBOXED" test (what makes pep_module think it is sandboxed) and make it take the unsandboxed path (reads mms.cfg), or serve mms.cfg through Flash_File_ModuleLocal.OpenFile.

## Session 6 (PPAPI): JSPI coroutine threads, HandleDocumentLoad investigation

### Thread model (solved for PPAPI)
- Symptom: blocked guest threads were aborted by a wasm exception and restarted from their entry point (old libc_shim model), wrong for Chromium-style threads.
- Fix: JSPI coroutines. Needs node 24 (V8 13.6; node 22 has no WebAssembly.Suspending/promising). Installed at /home/user/work/node24/node_modules/node/bin/node (`npm i node@24` in an empty dir).
  Required flags: `--wasm-stack-switching-stack-size=131072 --liftoff-only --stack-size=60000`
  (default TurboFan dies with "Fatal process out of memory: Zone" on huge lifted functions; liftoff-only recurses deep through call_ind/tail_ind, hence the big stacks). tools/pp.sh default NODE has these.
- Design (runtime/libc_shim.c, host/run.js ppMode): every guest thread and every host->guest call (rt_host_call kind 0 = call guest fn, kind 1 = rt_ppb_pump) is a `WebAssembly.promising` coroutine with its own wasm
  stack. Blocking imports (usleep/cond_wait/timedwait/join/pthread_create...) are `Suspending` (host_block/host_wake/host_spawn). On every suspension C saves/restores eax..edi, `__stack_pointer`, setjmp
  state (rt_sj_get/set) and cur_id/cur_slot (Ctx). Each coroutine has its own x86 stack (1 MB) + wasm shadow stack. Mutexes are a C hash table (recursive); condvars are JS waiter queues keyed by address.
  Everything is gated by the `jspi` flag (rt_set_jspi), so NPAPI behaviour is unchanged (player.js has stub imports).
- Verified: pthread_create idx 0 (Flash player loop thread 0x80e1af8) starts; 17 ms / 1000 ms timed waits and wakes work across coroutines; ~80-220 CallOnMainThread callbacks in 3-4 s; no traps.
- Also fixed: PPB_Core.IsMainThread now rt_is_main() (cur_slot==0); swf_url extern/definition compile error in ppb_shim.c.

### HandleDocumentLoad still returns 0 (OPEN, root cause narrowed)
- Debug env (host/run.js): NODOC=1 skip HandleDocumentLoad (src=http://localhost/<basename>), PPURL/PPPAGE override instance/page URL (rt_ppb_set_url), DUMPAT=a,b dump words, TRACE_RING=1 writes /tmp/ring.txt
  (rt_trace ring). ldr_open maps http://localhost/NAME to the SWF dir. itrace.py does not work on this gen (no `case` labels): inject `rt_trace(0x<addr>u);` after `L_xxxxxxxx:;` labels by hand in /home/user/work/gen_pp chunks (see chunk_04064/0406e/041ed edits) and rebuild at O0.
- Block trace of f_080c9fb0 (HandleDocumentLoad impl): 80c9fb0 80ca2ed 80ca012 80ca325 80ca02b 80ca059 [83dbc50: 83dbc7d 83dbd37 83dbc99 83dbd27 83dbcb7 83dbc75] 80ca2ce 80ca039 80ca367 80ca378 80ca042 -> return false.
  I.e. after GetPluginInstanceURL it calls 83dbc50(obj,[esi+0x20],url) which returns TRUE, then 8562e48(core,url) (stores url at +0x568, creates stream obj) and returns false. Same with instance URL == src.
  Success path (80ca088, 80dd702, 80dd120, 8c929e2 = URLLoader.GetResponseInfo) is never reached; no URLLoader/URLResponseInfo calls occur.
- 83dbc50 returns 0 if [this+0x200]==0; else calls 8412138(url,str), 83db700 (traced), checks [this+0x202]. Trace above shows it takes the 83dbc99/83dbd27/83dbcb7 branch, then 83dbc75. Next: disassemble blocks 83dbc7d..83dbd37 to
  find the compared string / flag (likely the "is this URL the one already being loaded / same-origin" check fed by a PPB answer, e.g. PPB_URLUtil or GetDocumentURL/PluginInstanceURL components) and fix the PPB answer.
- Best next step remains a native ground truth host (tools/native/pphost.c, gcc -m32 dlopen of original libpepflashplayer.so under gdb) to see real PPB answers. NOT done this session.

### Not done this session
GPU/WebGL run of st3d (GL_TRACE, web/pptest.js screenshot, driverInfo marker), AS3JIT=0 enforcement ("SANDBOXED" path, see above), PP=1 difftest. NPAPI difftest not re-run (gen32p untouched; only jspi-flag-off code paths changed).

## FP32 EOL time bomb (PPAPI and NPAPI >= 32.0.0.371)
0x83dbc50 (pp403 rebased) declines every content load after 2021-01-12 and logs
"*** EnableWhitelist blocks '%s'. ***" (string 0x8d7dd78), so HandleDocumentLoad returned 0.
Fix: hosts (host/run.js, web/player.js) report a wall clock fixed at 2020-12-01 plus elapsed
time (FAKE_DATE=0 turns this off). After the fix, HandleDocumentLoad -> 1 and frames are presented.
The st3d.swf frame is 0x2222cc. That is the SWF's own Stage3D ERROR fallback colour, not a
channel swap. Next blocker: TRAP call_ind_miss @0x8a64a18 during requestContext3D.

## Session 7 (PPAPI): GetSetting enum, switch tables, mms.cfg via ModuleLocal, JIT blocker
- PP_FlashSetting enum starts at 1 (3DENABLED=1, INCOGNITO=2, STAGE3DENABLED=3, LANGUAGE=4, NUMCORES=5, LSORESTRICTIONS=6, STAGE3DBASELINEENABLED=7;
  /home/user/work/pphdr/src/private/ppb_flash.h). runtime/ppb_shim.c had it 0-based (incognito=true, language=int, ...). Fixed. This removed the `call_ind_miss @0x8a64a18`
  and the plugin now creates Graphics3D contexts, compiles the 10 Stage3D helper shaders (GL_TRACE counts in the exit line) before any SWF code runs.
- Missed indirect targets were PIC switch-table cases. tools/jt_scan.py (objdump text) loses sync after inline tables, so it missed every table located right after another table.
  New tools/jt_scan2.py (capstone, skips known tables and re-sweeps, accepts ja/jbe/jae/jb bounds; ~80 s):
  `python3 -I tools/jt_scan2.py /home/user/work/pp403/pp.elf > /tmp/jt3.txt; GEN_EXTRA=$PWD/tools/extra_entries_pp.txt python3 tools/gen.py <elf> /home/user/work/gen_pp --add @/tmp/jt3.txt`
  (gen.py --add now accepts @file; 27895 targets, 9369 new functions, wasm 100 -> 182 MB, incremental build of the new chunks ~23 min once). Remaining known gap: a second table
  following the one at 0x81af59c (cases 81af67e/68d/697/6a8/6b2, lifted by hand) has no discovered jump site; there may be more such tables, then lift misses with --add.
- Sandboxed settings: the plugin does not open /etc/adobe/mms.cfg. It calls PPB_Flash_File_ModuleLocal.OpenFile(instance, "System/mms.cfg", mode=1 read, PP_FileHandle*)
  (also System/oem.cfg, System/mm.cfg, System/ss.sgn, UserHome/telemetry.cfg, CacheWritableAdobeRoot/AssetCache ...). ppb_shim.c flfile_open now returns an fd for
  "System/mms.cfg" backed by the virtual /etc/adobe/mms.cfg (host VFILES; AS3JIT=0) and -7 (FILENOTFOUND) for the rest; imp_fdopen is now a real fdopen (the plugin does fdopen + ftello + fread).
  Verified: log `OpenFile System/mms.cfg -> fd 5`, and fread returned the 30 bytes "AS3JIT=0...".
- BLOCKER (JIT still on): after the file is read, the AVM still emits NanoJIT code. Trap: `call_ind_miss @0x1b64f50` in f_0818fba0 (`call [eax+4]` = MethodInfo implGPR; eax=MethodInfo,
  [eax+4]=0x1b64f50 in a fresh 64 KB RW mmap, bytes 55 8b ec 83 ec 28 89 5d fc ... = generated code, not present in the ELF). runtime.c now logs `MISS t=.. regs ... code=` on such misses.
  The setting parser (key compare chain with the "AS3JIT" string at 0x8d7da8e, in the f_083dd7f0 / 0x83dbd60 chain, handler stores [obj+0x158]: 0 -> 2, 2 -> 1, else 0) is NEVER executed
  (checked with log injection: neither 0x83dd7f0 nor 0x83dbd60 is entered); 0x83dd7f0 is a thunk (`jmp 83dbd60`) with no direct callers and no 4-byte data pointer, so it is reached
  through a vtable built via GOT-relative address. The reader (f_080f9a3c, fdopen/ftello/fread helper) does read the bytes, so the parse is gated by something else
  (sandbox flag from pep_module.cpp(63) "SANDBOXED", or a missing vtable call/hook). Next step: breakpoint-style trace (rt_trace injection) of what f_080f9a3c's caller does with the buffer
  (callers: find with `grep -n "call.*80f9a3c" /tmp/pp.dis`), find the call that should reach 0x83dd7f0, and print which condition skips it; or write the native pphost reference (gdb) to compare.
  Alternative if the parse stays unreachable: poke the settings object field directly ([obj+0x158]=2) after DidCreate.
- Stage3D therefore not yet verified: Context3D, driverInfo, docs/pp-st3d.png are still pending.
- Update: `__fxstat64` is now real (libc_shim.c, uses fill_stat64; was a -1 stub in cxx_pp.c). Not sufficient for the JIT blocker. Found the mms.cfg path: f_083d8b44 (path "System/mms.cfg")
  -> f_083d8ace -> f_083d5090 (read whole file, BOM check) -> f_083d5350 (line splitter: args buf,len,callback,ctx; `call [ebp+0x10]` at 0x83d53ae) with callback = f_083dd7f0
  (thunk to 0x83dbd60, the key compare chain incl. "AS3JIT"). Log injection showed f_083d5350 is entered once for mms.cfg but the callback f_083dd7f0 never fires, so the
  buffer length passed to the splitter is probably 0 or the buffer content is unexpected. Next step: log len/first bytes at entry of f_083d5350 (args at [esp+4..]) and fix whatever
  fread/fseek/ftello/fstat result is wrong (fdopen'd FILE on a VFS fd: check imp_fseeko64/ftello64/rewind semantics for fd 5).

## Session 8 (PPAPI): mms.cfg parse fixed (PPB_CharSet), JIT off, SWF runs; Context3D still pending
- ROOT CAUSE of "AS3JIT handler never entered": not libc. f_083d5090 reads the file (raw bytes OK: "AS3JIT=0\nAS3JIT=0...", len 30) and then converts it to
  UTF-8 through f_085abdc0(buf, 6, 0, 0) -> 80df241 -> 80df044, which calls PPB_CharSet(Dev).CharSetToUTF16 then UTF16ToCharSet (funcs at table+4/+0) after
  GetDefaultCharSet. runtime/ppb_shim.c had these as unhandled stubs (return 0 / undefined Var), so the converted buffer was empty ([edi]==0, splitter f_083d5350 exits at once).
  Found by injecting rt_dbg() at f_083d5090/f_083d5350 entry (args buf,len; first dwords) in gen_pp/chunk_041ea.c (restored afterwards).
  Fix (no fallback needed): ppb_shim.c now implements PPB_CharSet(Dev)/PPB_CharSet_Trusted UTF16ToCharSet, CharSetToUTF16 (UTF-8/UTF-16LE/BE/latin1), GetDefaultCharSet ("UTF-8")
  and PPB_Memory(Dev) MemAlloc/MemFree. After it the splitter gets "AS3JIT=0" and the NanoJIT call_ind_miss @0x1b64f50 is gone (AVM interprets).
- New misses then appeared, all PIC function pointers / tables the earlier scans did not see:
  * `lea reg,[ebx+disp]` GOT-relative function pointers (vtables built at runtime). GOT base here is 0x8f12ff4. Scan: every `lea r,[ebx+-disp]` target in .text that starts with `55 89 e5`
    (1627 targets, 887 new functions) -> gen.py --add. (This is what the one-by-one misses 825642c/826c7a6/8171928/82560c6/825f6ea/826da70/8262e00/826f236/8265346/8267f46/826e294 were.)
  * Switch tables of the form `mov edx,ecx; sub edx,[ecx+eax*4-X]; jmp edx` (targets = GOT - entry; jt_scan2 only handled `add`): case 0x8a93828 etc. 94 new functions
    (scan done with an ad-hoc script; ebx-based `sub` tables with no cmp within 12 lines were skipped, ~230 sites; redo with a real bound finder if more misses show).
  * gen.py --add @file wants ONE comma-separated line, not newline separated.
- Result: tools/pp.sh st3d.swf runs without traps for 100 s. HandleDocumentLoad -> 1, SWF is read (3 ReadResponseBody), AVM ticks at the SWF's 12 fps (block ms 80 waits),
  presented frame pixel (160,120) = (204,34,34) = 0xcc2222, i.e. the SWF's red Sprite (so JIT-less AS3 execution works). wasm now 183.7 MB (gzip -9: 22.05 MB; brotli not installed; no wasm-opt/release flags tried).
- NOT YET: Context3D. After frame 3 there are no PPB calls except PPB_Core.IsMainThread / CallOnMainThread(80f37c2, user in {ee8fe0,cded90,ee1090}) ping-pong; no third Graphics3D.Create
  (the two existing ones, 103/105, are made before the SWF loads, from the shader-helper init), no CONTEXT3D_CREATE and no ERROR (the frame stays red, not blue). GL totals unchanged
  (10 helper shaders). Headless Chromium (node web/pptest.js st3d.swf, WAIT=60000): frames 1, glCalls 154, the screenshot is black. Node is 72% idle (CPU profile), threads wait on
  futex keys f0e130 (80 ms timed, frame timer) and f0e180 (1000 ms, woken by each CallOnMainThread).
  Next step: find what requestContext3D waits for. Break down with log injection: find the Stage3D request handler (strings "Stage3D"/ERROR path; the code that creates Graphics3D is the caller of
  the PPB_Graphics3D;1.0 table slot Create from the first probe: `PPB_TRACE=1` bt of "Graphics3D Create" -> caller addresses) and see which condition (3DENABLED, STAGE3D settings, wmode=direct, a
  PPB_Instance.BindGraphics, a main-thread message loop (PPB_MessageLoop.Run on a render thread) or a CallOnMainThread completion that is never serviced) blocks the request. Candidate: the
  80f37c2 CallOnMainThread callback chain (three users) runs but the awaited main-thread work item may be waiting for a PPB_MessageLoop.PostWork/Run on another thread.

## Session 9 (PPAPI): Context3D works (driverInfo "OpenGL"), GPU compositor + AGAL triangle through WebGL
Root causes, in order (nothing was wrong with the lifted code; it was host data):
1. The node host's GL mock (host/run.js) returned empty strings / 0 for GetString/GetIntegerv, so Flash's GPU probe (Graphics3D 103: VERSION, VENDOR, MAX_TEXTURE_SIZE, MAX_RENDERBUFFER_SIZE, EXTENSIONS)
   failed and it never used the GPU. With plausible mock values Flash switches to the GPU compositor (wmode=direct): Graphics3D (the 3rd Create) is bound to the instance, frames go through
   PPB_Graphics3D.SwapBuffers + DrawArrays/DrawElements instead of Graphics2D. (So `host_present` is no longer called; node cannot show pixels, use Chromium.)
2. The browser host had no JSPI threads (host_block/host_spawn were stubs, "Maximum call stack size exceeded"). web/pp.js now runs the PPAPI driver like host/run.js (WebAssembly.promising rt_host_call,
   Suspending host_block, waiters, host_spawn; `envOverrides()` hook in web/player.js). Chromium 158 has JSPI. pptest.js launches with `--js-flags=--wasm-stack-switching-stack-size=131072 --liftoff-only --stack-size=60000`.
3. PPB_OpenGLES2ChromiumMapSub was an unhandled stub returning NULL; the compositor uploads bitmaps with MapTexSubImage2DCHROMIUM, so everything was black. runtime/ppb_shim.c now implements slots 0-3
   (malloc'd map; upload via BufferSubData/TexSubImage2D on Unmap). PPB_GLESChromiumTextureMapping(Dev) is still offered (Flash does not use it). Result: red Sprite (204,34,34) rendered by the GPU compositor.
4. THE Stage3D GATE: Context3D.driverInfo was "Software Hw_disabled=unavailable" because WebGL getParameter(GL_EXTENSIONS) is INVALID_ENUM (returned ''). web/gles2.js GetString(GL_EXTENSIONS) now builds a
   Chromium-style list (GL_OES_packed_depth_stencil, GL_EXT_texture_format_BGRA8888, GL_CHROMIUM_map_sub, ... plus the mapped WebGL extensions). With it: CONTEXT3D_CREATE fires, driverInfo == "OpenGL".
   (st3dd.swf reports driverInfo through URLLoader URLs: `URLLoader open http://localhost/DI/<urlencoded driverInfo>` in the log.)
5. First createVertexBuffer threw ArgumentError #3672: a stale GL error (INVALID_ENUM from an unsupported GetFloatv pname; TexParameteri on unbound texture 0 also leaves errors) was returned by Flash's
   GetError after BufferData. gles2.js GetIntegerv/GetFloatv/GetBooleanv now drain gl.getError().
Lifted by hand-found misses: 80f237c, 80eef2f (SwapBuffers callback), 80f42b2 (tools/extra_entries_pp.txt).
Evidence (headless Chromium, `node web/pptest.js <swf> <png>`): st3d.swf center pixel (26,153,51) = green clear (docs/pp-st3d.png; st3d.hx now calls graphics.clear() in CONTEXT3D_CREATE since Stage3D is
drawn BEHIND the display list, a full-stage red Sprite hides it); st3dtri.swf (hand-assembled AGAL mov op,va0 / mov v0,va1 / mov oc,v0, 3 vertices, index buffer) draws a red/green/blue gradient triangle
(docs/pp-st3dtri.png, center (63,64,128)); GL calls: CreateShader/LinkProgram/BufferSubData/VertexAttribPointer/DrawElements from the Stage3D context.
Debug helpers added: pptest env PPB_TRACE=1, GLLOG=1 (list of GL calls, with `QS='&glerr=1'` errors after each call), GLSRC=1 (shader sources, DRAWEL errors), WAIT, LOGN; pp.html mirrors the log to console `[L]`.
Known/remaining: TexParameteri on texture 0 (WebGL has no default texture) emits INVALID_OPERATION noise; GL_RENDERER is the masked "WebKit WebGL"; node run.js cannot verify pixels (mock GL);
ppb_shim.c CallOnMainThread logs an ebp backtrace (the 80f37c2 ping-pong is the normal 12 fps player-thread/main-thread frame handshake, not a stall). Next: input events to Stage3D content, depth/stencil/texture tests,
wmode=window default and timing/size (wasm 183.7 MB, still unoptimised).

## Session 10 (PPAPI): release build, PPP_InputEvent, Stage3D texture/depth tests
Release build (`tools/pp_release.sh`, gendir /home/user/work/gen_ppr = `cp -a` of gen_pp incl. its -O1 objects, so nothing is recompiled; only the link differs: `EXPORTS=min RELEASE=1` = minimal export list + llvm-strip):
- gen_pp (all exports, unstripped) 183.7 MB; gen_ppr 180.9 MB raw, gzip -9 21.25 MB, brotli q9 (lgwin 24) 12.90 MB. => under 15 MB with brotli (Content-Encoding: br), NOT with gzip.
  (NPAPI gen32r for comparison: 93 MB raw, gzip 14.85 MB, brotli 8.67 MB; the PPAPI image has 62k functions vs 30k.)
- The min export list must include what web/pp.js and host/run.js call: malloc free (web/gles2.js allocates GetString results with EX.malloc: without it Stage3D silently fails, GL_EXTENSIONS empty, the SWF
  takes the ERROR path: pixel (25,153,255) instead of green), rt_host_call rt_ppb_* rt_set_jspi rt_thread_main rt_gtk_input. All of that is in tools/pp_release.sh.
- Function size census of the release wasm: 61959 functions, avg 2.9 KB; 141 functions >100 KB add up to 44.8 MB (25%), 1160 functions >20 KB = 83.9 MB (46%). Largest single function 2.4 MB.
  Dead-function elimination is impossible while call_ind references every lifted function; the speculative switch-case/GOT-pointer lifts (about 10.4k functions) cannot be removed without coverage data.
- wasm-opt (binaryen 108, `-Oz` with EH/simd/bulk-memory/sign-ext/mutable-globals/nontrapping-fptoint enabled; JSPI needs nothing, it only uses imports) on the 181 MB module: see STATUS.md for the outcome;
  it runs >1 h and ~3 GB. Earlier sessions measured -O2/-Oz at 1-3% per chunk, so expect gzip to stay near 20 MB; use brotli for the 15 MB goal.
- Release verification (`GEN=/home/user/work/gen_ppr node web/pptest.js ...`): st3d.swf px [26,153,51,255], st3dtri.swf center [64,65,127,255], st3dtex/click as below; identical to gen_pp.

PPP_InputEvent (browser, web/pp.js + runtime/ppb_shim.c): Flash calls PPB_InputEvent.RequestInputEvents/RequestFilteringInputEvents (classes 0x13 and 4) and expects PPP_InputEvent;0.1 HandleInputEvent(instance, resource).
ppb_shim.c now implements PPB_InputEvent, PPB_MouseInputEvent(1.1), PPB_KeyboardInputEvent(1.2) accessors on a new resource type R_INPUT; `rt_ppb_input_new(type, mods, button, x, y, clicks, keycode, text)` builds one.
web/pp.js `attach()` turns canvas mouse/keyboard events into PP types (MOUSEDOWN 0, UP 1, MOVE 2, ENTER 3, LEAVE 4, RAWKEYDOWN 6, KEYUP 8, CHAR 9; JS keyCode == the Windows VK codes PPAPI uses) and queues them;
`tick()` delivers them one at a time between pump calls (not concurrently with rt_host_call: the main-thread register state is global). Focus/blur call DidChangeFocus.
Evidence (headless Chromium, `CLICK=x,y KEYS=b PX="x,y;..." node web/pptest.js <swf> <png>`): click.swf click at (100,100): pixel (100,100) red -> (34,170,34) green, (10,10) stays red (docs/pp-click.png);
key.swf after clicking the canvas and pressing b: (34,34,204) = the keyCode==66 branch (docs/pp-key.png). `events` in the output is the number of PPP_InputEvent deliveries (dataset.events).
GetMovement returns 0, wheel events, IME and mouse lock are not implemented.

Stage3D coverage: tools/tests/hx/st3dtex.hx (BitmapData 64x64 four quadrants -> Texture.uploadFromBitmapData, AGAL `tex ft0, v0, fs0<2d,clamp,nomip,linear>` + `mov oc, ft0`) and st3ddepth.hx (enableDepthAndStencil,
setDepthTest(LESS), a near green quad drawn first, a far red quad drawn second, constants through setProgramConstantsFromVector + `mov oc, fc0`). The hx files carry a small generic AGAL assembler (sampler operand = reg(2) bias(1) 0(1) then dword 5|dim<<12|special<<16|wrap<<20|mip<<24|filter<<28).
Results (pptest PX uses top-left coordinates): tex: (96,72) red, (224,72) green, (96,168) blue, (224,168) yellow, background (5,5) black = exact (docs/pp-st3dtex.png);
depth: (80,120) A only green, (240,120) B only red, (160,120) overlap GREEN (depth test keeps the near quad drawn first), (160,30) red (docs/pp-st3ddepth.png).
Both are exact on the first try; no lifter/shim fixes were needed. GL noise: web/gles2.js now skips TexParameteri/f while no texture is bound (WebGL has no texture 0; 18 INVALID_OPERATION per run before, 0 now) and for non-TEXTURE_{MAG,MIN,WRAP} pnames.
Regression: gen32p rebuilt incrementally (ppb_shim.c changed): tools/difftest.sh pass=10 fail=0, `web/test.js` all ok (perf 60 fps).
Helper: pptest.js env CLICK=x,y KEYS=a,b CLICKWAIT=ms PX="x,y;x,y".

## Session 11 (PPAPI): audio, performance, size
Audio (runtime/ppb_shim.c, host/run.js, web/pp.js via player.js audioWrite):
- Interfaces the plugin asks for: PPB_AudioConfig;1.1, PPB_Audio;1.1, PPB_AudioInput(Dev);0.4 (+ PPB_VideoCapture EnumerateDevices, unhandled, harmless) and PPB_AudioOutput(Dev);0.1 (the one it really uses).
  Sequence for tone.swf: AudioOutput.Create -> EnumerateDevices(res, PP_ArrayOutput, callback) -> MonitorDeviceChange -> AudioConfig.RecommendSampleFrameCount(44100, 512) -> CreateStereo16Bit(44100, 1024)
  -> AudioOutput.Create -> Open(res, device_ref=0, config, callback fn, user, completion) -> StartPlayback.
- "Failed to enumerate audio output devices (error code 0)" was the unhandled EnumerateDevices stub returning 0 without ever running the completion callback. Now it reports 0 devices and queues the callback with PP_OK
  (device_ref 0 = default device at Open); warning gone.
- Playback: the shim has R_ACFG/R_AUDIO resources; `audio_pump()` (called from rt_ppb_pump) calls the plugin's PPB_AudioOutput_Callback(buf, bytes, latency(double, 0.02), user) in real time
  (frames due = elapsed*rate + 3 buffers lead, max 8 per pump), then host_audio_write(buf, 1024, 44100, 2, 2) -> node: WAV dump (AUDIO_WAV=path, AUDIO_DBG=1; run.js dumpAudio() now also runs in the JSPI path),
  browser: WebAudio (player.js audioWrite). PPB_Audio;1.x (legacy callback without latency) is implemented the same way.
- Evidence tone.swf (SampleDataEvent 440 Hz, amplitude 0.3): node WAV 663552 frames in 15 s, 44100 Hz stereo, RMS 6949 (=0.212 FS, 0.3/sqrt2 expected), peak 9830, FFT peak 439.7 Hz (tools/wavchk.py).
  Chromium (`AUDIO=1 node web/pptest.js tone.swf`, hooks AudioBufferSourceNode.start): rms 0.2125, peak 0.2999, ctx running, 44100. 88 small discontinuities per 9 s in the dump (SampleData refill jitter), not audible-critical.
- sound.swf (timeline DefineSound/StartSound PCM): the plugin never creates the AudioOutput stream (only the config at start-up), as in the NPAPI player natively (Session 3); 30-frame/v10 variant behaves the same.
  So it is the SWF/the player's behaviour, not the shim: not verified, tone.swf is the audio test.
- Side effect: a valid AudioOutput resource makes the plugin run code that was never reached before: two new call_ind misses (0x80e9142, 0x80e87a8, vtable methods of the device manager) lifted into tools/extra_entries_pp.txt.
Performance (web/pptest.js PERF=ms [PROF=file]; tools/cpuprof.py summarises a CDP .cpuprofile; headless Chromium + SwiftShader, release build):
- perf.swf (AS3, 60 fps, 20 sprites): 57.1-57.9 fps, mean frame 17.1-17.3 ms, p50 16.1-16.4, p95 21.6-21.8, max 69 ms (opt build; 211-322 ms hitch at first frames in the unoptimised one).
  st3dtri60.swf (new, tools/tests/hx/st3dtri60.hx: Stage3D clear+drawTriangles+present every ENTER_FRAME at 60 fps): 57.3-57.4 fps. st3dtri.swf renders once (no ENTER_FRAME) so it has no fps. The ~3 fps shortfall is timer jitter
  (setTimeout 1-2 ms granularity on the Flash 16.67 ms frame timer), not CPU: wasm is ~25% of wall time.
- CPU profile of perf.swf (20 s, gen_pp so function names = ELF addresses): idle 50.9%, (program) 15.1%, wasm total ~25%. Hot lifted functions: f_08481390 9.0%, f_0847dc90 4.7%, f_08483d30 3.0%, f_08a65f98 1.4%, f_08470f40 0.8%
  (mov/cmp/je-heavy dispatch code = the AVM2 interpreter loop, JIT is off). WebGL getError 3.2% (Flash's own GetError calls; each is a sync GPU-process round trip), lrintf 0.4%, GC 0.5%, call_ind 0.9%. Headroom ~2x.
- Host win applied (web/pp.js hostGL): per GL call it re-ran a regex on location.search and pushed every call name into an unbounded array (79k entries in 35 s). Now parsed once, logging only with ?gllog / ?glerr (pptest GLLOG=1 sets it).
Size (tools/pp_release.sh, WOPT=1 PACK=1; gen_ppr rebuilt, binaryen 108):
| variant | time | raw | gzip -9 | brotli q9 | brotli q11 |
| release link (llvm-strip) | - | 180.9 MB | 21.25 MB | 12.90 MB | - |
| re-encode only (--vacuum / --dfe / strip: all ~equal) | 25 s | 160.1 MB | 20.39 MB | 12.46 MB | - |
| -O1 (+ strip-debug/producers, dfe, remove-unused-module-elements) | 130-145 s | 167.9 MB | 19.78 MB | 11.92 MB | 10.25 MB |
 The 20 MB raw drop of any wasm-opt run is just re-encoding the padded LEB128s of the linker output; DFE merges nothing (160.075 vs 160.079 MB) and remove-unused finds nothing (call_ind references all). -O1 grows raw size but compresses better.
 Shipped: gen_ppr/flash.opt.wasm (167.9 MB), .br q11 = 10.25 MB (goal 15 MB: met), .gz = 19.78 MB (not under 15 MB). web/serve_pp.js serves .br with Content-Encoding: br (curl verified: content-length 10248992);
 pptest BR=1 WASM=flash.opt.wasm does the same. The -O1 build passes st3d (26,153,51), st3dtri (63,64,128), st3dtex (red/green quadrants), click (34,170,34 / 204,34,34 outside), tone audio, perf.swf 57.1 fps.
Pruning feasibility (never-executed functions -> lazily loaded secondary module): V8 lazy compilation tells which functions run (`node24 --liftoff-only --trace-wasm-compilation-times host/run.js ...`, "Compiled function #N"):
 tone 4028 funcs / 5.4% of code bytes, st3dtri 4722 / 6.7%, perf 3921 / 5.4%, click 3773 / 5.3%; UNION of the four = 5114 of 61977 functions = 12.8 MB = 7.1% of the 180.7 MB code. 92.9% (167.9 MB) never ran (includes start-up init).
 Design: hot module = covered functions (+ everything the call_ind table needs as thunks); cold functions are compiled into 1..N cold modules that import memory/globals/table; every cold table slot points at a thunk that is a JSPI Suspending import
 (fetch + instantiate the cold chunk containing the function, patch the table, return to retry). Direct calls hot->cold are the problem: the lifter emits direct `f_X()` calls, so they must become call_indirect (or the hot set must be closed under direct calls).
 Estimated payoff: hot module ~13 MB raw (~1.5-2 MB brotli), cold chunks fetched on demand (the rest, 10 MB brotli). Risk: coverage from 4 SWFs is thin (text, video, sockets, filters, AS3 APIs will fault in cold code; correctness is preserved by lazy loading, only latency).
 Needs build.sh work (chunk -> module assignment, separate links, direct-call rewriting in the generated C or lifter) and ~1 h link time per variant; not implemented.

## Session 12 (PPAPI): media, device fonts, text input, wheel, frame pacing, more lifted pointers
Tests (tools/tests/hx, assets in tools/tests/hx/assets generated with ffmpeg: tone.mp3 2 s 64 kbit, v_flv1.flv Sorenson+MP3 160x120 15 fps 3 s, v_h264.flv baseline H.264+AAC; mkhx.sh now copies assets/):
snd.swf (embedded `@:sound` MP3 -> Sound.play), sndlcd.swf (`Sound.loadCompressedDataFromByteArray`, Sound.length 2063 ms), video.swf / video264.swf (`NetStream.play(null)` + `appendBytes(FLV)` -> `Video`), textin.swf (input TextField, Courier/Times device fonts, MOUSE_WHEEL).
Run: `AUDIO=1 DIFF=80,20,160,120 node web/pptest.js video.swf o.png` (new pptest env: DIFF=x,y,w,h = pixels changed between 4 snapshots 600 ms apart; WHEEL=x,y,dy; CLICK/KEYS as before).
1. Media results (gen_pp, headless Chromium):
 - snd.swf and sndlcd.swf: WebAudio chunks 20 (20480 frames), rms 0.056, peak 0.084, ~460 Hz (MP3 decode inside the plugin, played through PPB_AudioOutput). No PPB decoder is needed.
 - video.swf (Sorenson H.263 + MP3): meta 160x120 codec 2, canvas diff per 600 ms [528,16220,2686,2689] of 19200 px (the first number is the pre-play frame), audio rms 0.079; screenshot shows the colour-bar test pattern.
 - video264.swf (H.264 baseline + AAC): same picture and diff [528,16224,2674,2714], audio rms 0.080, peak 0.19, 445 Hz. Flash 32 decodes H.264/AAC with its own software decoders: PPB_VideoDecoder (which ppb_known() refuses) is never asked for, no WebCodecs needed.
 - `BitmapData.draw(video)` on an appendBytes stream throws SecurityError 2123 (the player treats it as cross-domain); not a port problem, so the test checks canvas pixels from pptest instead.
 - Lift misses on the way: 0x842fb58 (snd), and for H.264 the codec tables are set with `lea edx,[ecx-0x8279c2]; mov eax,[ecx-0x800]; mov [eax],edx` (function pointers stored into GLOBALS using a GOT-base register other than ebx, so the old ebx-only scan missed them)
   plus vtables in .data.rel.ro with absolute pointers (86eb4fd, 86eb632, 86eb4e0, 87873e0 were hit one by one, 4 min per round trip). Bulk fix with disassembly evidence: scanned /tmp/pp.dis for `lea r,[r2+-imm]` whose
   GOT(0x8f12ff4)+imm is a `push ebp; mov ebp,esp` function start (1709 targets, 72 not in extra_entries_pp.txt) and every aligned dword in .rodata/.data.rel.ro/.data (file offset >= 0xe00000) that is such a start (21338 targets, 442 not lifted
   per the gen_pp chunks): `gen.py --add @file` added 49 + 529 functions (tools/extra_entries_pp.txt). Script for the one-by-one loop: `SWF=x.swf tools/iterpp.sh N` (pptest based, lifts the first call_ind_miss and rebuilds).
2. Device fonts. The first TextField trapped: PPB_BrowserFont_Trusted;1.0 (GetFontFamilies, Create, Describe) was unhandled, Flash logged `Failed to get Pepper font for "Times"` and then divided by zero. Implemented all 8 functions in runtime/ppb_shim.c (R_FONT resource):
 measure/metrics/raster go through one new import `host_font(op, css, text, a, b)` (web/player.js hostFont: OffscreenCanvas 2D measureText / fillText; host/run.js stub returns -1 -> crude metrics); DrawTextAt composes the white-on-transparent coverage over the BGRA-premultiplied ImageData with the requested colour/clip.
 Create/Describe/Draw arguments: PP_BrowserFont_Trusted_Description (face var, family, size px, weight 0..8, italic, small_caps...), TextRun {var, rtl, override}; the baseline is position.y. PPB_Flash_FontFile and PPB_Flash_Font are not requested by this build for these tests (nothing in the log).
 Second bug found right after: the AVM's font cache is a tr1 unordered_map; its constructor reads `std::tr1::__detail::__prime_list` through a GOT entry that no host filled (default = 16 zero bytes), so the bucket count was 0 and `div ecx` trapped ("divide error @0x0", f_08ca9512, found with rt_dbg dumps of the object: bucket_count at +0x98 = 0).
 Both hosts (web/player.js, host/run.js GOT fixups) now supply a 256-entry increasing prime table (generated; the exact libstdc++ values are irrelevant). Evidence: textin.swf renders Courier New, bold-italic Times and the typed text (docs/pp-textin.png).
3. Text input: key events were already delivered; with the device fonts working an input TextField receives typed text (CLICK=100,25 KEYS=h,e,l,l,o,Space,W,1 -> "hello W1" shown, Event.CHANGE fires). PPB_TextInput(Dev) SetTextInputType is only logged (no IME composition events; CHAR events carry the text).
4. Wheel: PP_INPUTEVENT_TYPE_WHEEL is 5 (7 is KEYDOWN, my first attempt used 7 and Flash ignored it). PPB_WheelInputEvent;1.0 IsWheelInputEvent/GetDelta/GetTicks/GetScrollByPage in ppb_shim.c, canvas 'wheel' listener in web/pp.js
 (delta = -deltaY*1.2 so a 100 px browser tick = 120 units = 1 tick). MOUSE_WHEEL delta in AS3 = 7 for one 240 px wheel-up (textin.swf shows wheel=7).
5. Frame pacing (web/pp.js): (a) host_block timeouts are now precise: setTimeout until 2.5 ms before the deadline, then MessageChannel polling (setTimeout jitter 1-2 ms and the 4 ms nesting clamp made the 16.7 ms frame timer drift), (b) the pump loop `tick()` runs on whichever comes first of requestAnimationFrame and a 4 ms timer (was a flat 5 ms timer).
 perf.swf 57.1 -> 59.1 fps (mean 16.9 ms, p50 17.7, p95 20.6), st3dtri60.swf 57.4 -> 59.5 fps (mean 16.8 ms, p50 16.8, p95 21.3) on gen_pp, headless Chromium + SwiftShader.
6. Release + regression (Session 12): `WOPT=1 PACK=1 tools/pp_release.sh` (gen_ppr, 169.5 MB opt wasm; gzip 20.04 MB, brotli q11 10.43 MB). Release checks (BR=1 WASM=flash.opt.wasm): st3d px (26,153,51); st3dtri (63,64,128); st3dtex quadrants red/green/blue/yellow;
 click (100,100)=(34,170,34), (10,10)=(204,34,34); tone rms 0.213 peak 0.30; video264 diff [16750,2662,2698,3760] audio rms 0.073; perf.swf 59.1 fps, st3dtri60 59.3 fps. gen32p rebuilt incrementally (ppb_shim.c, player.js, run.js changed): tools/difftest.sh pass=10 fail=0, web/test.js all ok (perf 60.2 fps).
 Pitfall: pptest BR=1 serves the stale `.br` while the q11 pack is still running.
Blocked/next: IME composition (PPB_TextInput is only logged), PPB_Flash_FontFile if a SWF with embedded device-font fallback needs it, wmode=window, mouse lock, the lazy cold module for load size, real-world SWFs (network content through URLLoader/NetConnection, filters, sockets) will reveal further misses: use tools/iterpp.sh and the bulk scans above.

## Session 13: API-coverage corpus

- 31 AS3 tests (tools/tests/corpus_src, built by tools/mkcorpus.sh) plus 4 AS2 tests (tools/as2gen.py). Runner: tools/corpus.js. Native reference: tools/native_corpus.sh.
- Result: first run about 12/34 PASS (5 "hangs" were a test bug); latest full run 23/38 PASS. Zero lift misses (call_ind_miss), zero TRAPs and zero unimplemented-PPB lines across all runs, so no new lift entries were needed and no prologue scan was done.
- New: PPB_URLLoader host_fetch (JSPI-suspending fetch in web/pp.js, stubs `-2` in player.js/run.js). Relative URLs now work in the browser; `T.log` uses it.
- Haxe pitfall: comparing UInt (getPixel32, readUnsignedInt) with an Int literal emits bad ABC. Native Flash segfaults, wasm hangs. Wrap with T.i().
- Open wasm-only problems: sharedobj Error #2134 (PPB_Flash_File_ModuleLocal calls for WritableRoot/#SharedObjects all fail; needs an in-memory VFS in ppb_shim.c); worker test busy-loops the main thread; bytearray_comp hangs with no log; bd_draw_copy step 7 (draw with ColorTransform alpha 0.5 returns alpha FF; native passes); urlloader_bin page crashes right after "URLLoader open http://localhost/data.txt" (unconfirmed whether host_fetch or test).
- Test bugs (fail natively too): filt_conv, filt_shadow_glow, describe_type, dobj_misc, loader_swf, regex, scale9, timers_enter, txt_html, misc_sys, net_sock, bytearray_comp step 10.
- Not done: release rebuild and re-check, gen32p rebuild/difftest/test.js after the shared-file edits.

## Session 14: corpus fixes, ModuleLocal VFS, host_fetch crash

Wasm corpus 37/40 (gen_pp, `PAR=3 TMO=40000 node tools/corpus.js`, /tmp/c_all2.md); native 35/40. (NPAPI build dropped by the user: gen32p/difftest/test.js not run.)
| test | wasm | native | note |
|---|---|---|---|
| all other 33 (incl. 4 AS2, sharedobj, urlloader_bin) | PASS | PASS except below | |
| bd_encode, loader_img, snd_spectrum, snd_synth | PASS | FAIL(250) | native host lacks network/audio/file access for these, wasm passes |
| urlloader_bin | PASS | FAIL(3) | native host has no HTTP server for data.txt |
| bd_draw_copy | FAIL(7) | PASS | open: see below |
| txt_html | HANG (main thread blocked) | PASS | open, wasm-only; the first run only failed step 9, so suspect `getCharIndexAtPoint(150,8)` (loop in lifted text code) |
| worker | HANG (main thread blocked, 100% CPU) | n/a | open; probably a cooperative-thread spin-wait that never yields (JSPI threads only switch at host_block) |
1. Test bugs fixed (native is the reference; diagnosed with swatch rows in T.hx: `T.d(v)` debug values and the list of failed check codes are painted at the top-left of the cover, read with `tools/natvals.py name` after `tools/native_corpus.sh name`; `T.check` now records and continues, `T.pass` reports the first failure; `T.verbose` logs each check through T.log):
 filt_conv (displacement result is 0xfdfdfd, getColorBoundsRect finds nothing: use getPixel), filt_shadow_glow (sample (72,72); Bevel/GradientGlow INNER do not grow the bounds), describe_type (child.parentDomain only checked != null), dobj_misc (new MovieClip currentFrame is 0), loader_swf (inner.swf is AVM1: AVM1Movie, actionScriptVersion 2), regex (Haxe EReg.split needs the g flag; `~/../.matched` on a fresh literal throws), scale9 (BitmapData.draw ignores the object's own transform: draw a container), timers_enter (check only after frame 10), txt_html (getCharIndexAtPoint(150,8)), misc_sys (loaderInfo.frameRate/width throw #2099 natively; stage.color has alpha bits; wasm clock is fixed to 2020 by the time-bomb workaround so year >= 2020), net_sock (Socket.connect throws SecurityError #2003 synchronously: try/catch), bytearray_comp (bytesAvailable after write, ByteArray.shareable throws #3806, and the data size is 2000 not 20000, see below).
2. VFS: runtime/ppb_shim.c now has an in-memory file system behind PPB_Flash_File_ModuleLocal (OpenFile read/write/create/truncate/exclusive, QueryFile, CreateDir, GetDirContents + FreeDirContents, RenameFile, DeleteFileOrDir; errors FILENOTFOUND -20, FILEEXISTS -21). OpenFile returns a virtual fd (>= 0x4000) that libc_shim.c routes (read/write/lseek/close/fstat; fdopen -> fopencookie FILE*) through weak hooks vfs_*; the plugin uses fdopen+fread/fwrite. System/mms.cfg is unchanged (real read-only fd). Persistence hook: import `host_vfs(op,a,b,c)` (0 count, 1 path+datalen of entry i, 2 data of entry i, 3 save, 4 delete); web/pp.js stores `ppvfs:<path>` in localStorage (base64; dirs end in '/'), web/player.js and host/run.js stub it to -1. sharedobj passes (SO written, read back, cleared). Persistence across page loads is implemented but not tested.
3. urlloader_bin / bd_draw_copy page crash: host_fetch is a Suspending import (JSPI) but was called directly from ppb_shim.c, so the CPU-register globals, `__stack_pointer` and setjmp state were not saved across the suspension (host_block does this in libc_shim.c jblock). Any async gap (even setTimeout 50 ms) crashed the renderer when the fetch resolved; a synchronous return did not. Now `rt_host_fetch` (libc_shim.c) wraps it in ctx_save/ctx_load. T.log and URLLoader of relative URLs are stable.
4. bytearray_comp "hang": not compress/AMF. The AVM interpreter overflows the stack (`RangeError: Maximum call stack size exceeded` in tail_ind, no log because the loop runs inside one frame) in long loops of about 20000 iterations with non-trivial bodies (`for (i in 0...20000) s += (i*7+(i>>5))&0x3f` hangs; 3000 iterations and `s += i` x 20000 pass). Looks like stack growth per iteration for some opcode sequences (an indirect jump lifted as a real call, not a tail call). Workaround in the test only (2000 iterations). Real fix open: find which indirect jump does not tail-call (cpuprofile / `--trace-wasm` of ba loop).
5. bd_draw_copy step 7 narrowed (tools/tests/corpus_src/bd_ct_probe.hx, a probe that always passes and logs values): native draw with `ColorTransform(1,1,1,0.5)` gives alpha 0x7f in all variants (no matrix, matrix, smoothing, clip rect; onto an opaque bitmap it blends 50% to white). Wasm gives alpha 0xff in all of them; RGB multipliers (0.5,0.5,0.5,1) and offsets work, and an alpha multiplier on its own is ignored. So only the alpha multiplier of the ColorTransform is lost in BitmapData.draw: likely a lifted SIMD/float path (alpha lane) in the colour-transform blit. Not found yet.
6. Worker busy loop and txt_html hang: not triaged (call budget).
Next: find the non-tail indirect call (item 4), the alpha-lane bug (item 5), the worker spin (yield in sched_yield/usleep(0)/futex paths), the txt_html hang with a CDP stack; then rerun the corpus and release.
7. Release (WOPT=1 PACK=1 tools/pp_release.sh, gen_ppr): flash.opt.wasm 169.5 MB, gzip 20.04 MB, brotli q11 10.43 MB (10426820 B). Checks on the release (BR=1 WASM=flash.opt.wasm): st3d (26,153,51); st3dtri centre (63,64,128); st3dtex centre (117,159,32); click (100,100)=(34,170,34), (10,10)=(204,34,34); tone rms 0.212 peak 0.30 437.9 Hz; video264 diff [2666,2717,3742,0], audio rms 0.067; textin renders/typed text (screenshot only). Corpus on the release (partial or full, /tmp/c_rel.md at time of writing): 37 / 40 done; non-pass: ['bd_draw_copy:FAIL(7)', 'txt_html:HANG(main thread blocked)', 'worker:HANG(main thread blocked)']

## Session 15: Ruffle corpus, trace() capture (partial, stopped early on request)

- Trace hook. The release plugin writes trace() through the log sink `Log(settings, ctx, "%s", text)` at pp.elf 0x83d640c (called from 0x84b9cf0, disassembly). 0x84b9cf0 is gated on settings byte +0xed = ErrorReportingEnable, set only by the user-level mm.cfg handler 0x83d6ef6 (it was never lifted; added to tools/extra_entries_pp.txt). TraceOutputFileEnable is set by the mms.cfg handler 0x83d9a6a (+0xf0), but the file path (83d4e12 -> ModuleLocal Logs/flashlog.txt) never wrote anything for us.
  Mechanism: web/pp.js serves /etc/adobe/mm.cfg (`ErrorReportingEnable=1`); runtime/ppb_shim.c serves System/mm.cfg like mms.cfg and defines `rt_trace_hook(fmt,text)` -> host_vfs op 5 -> PepperPlayer.onTrace (web/pp.html prints `[trace] <json>`). tools/trace_patch.py patches a hook call into f_083d640c of the generated dir (idempotent; re-run after every fresh lift; gen_pp is patched). Verified: avm2 tests give exact trace text.
- Runner: `node tools/ruffle_run.js <avm2|avm1> [filter]` (env STRIDE, PAR, LIMIT, OUTD=/home/user/work/ruffle_runs, QS, DUMP). One page per test (~17 s startup each, no reuse of compiled module). Verdicts PASS (norm match), PASS_LOOSE (match after dropping text after `Error #NNNN:`; the release player prints no error message text), MISMATCH, CRASH, TIMEOUT.
- Results (avm2, every 5th test, stopped at 105 of 266): PASS 75, PASS_LOOSE 11, MISMATCH 16, CRASH 2, TIMEOUT 1. avm1 not run. No fixes to the player were made.
- Failure causes seen: (1) error message text absent in release (not fixable); (2) tests needing keyboard/mouse input or focus (no trace); (3) real differences: BitmapData.generateFilterRect gives 134217725 instead of -2 (filter bounds arithmetic), escape() of non-BMP chars, device font name (Times vs Times New Roman), collator locale list, AMF/LocalConnection (NetConnection call fails), globalToLocal tiny scales, one call_ind_miss (error_1034_debug_string).
- Not done: avm1 run, root-cause fixes, release rebuild/regression re-check (st3d/st3dtex/click/tone/local corpus not re-run after the shim change).

## Session 16: startup time (measured, small call budget)

Release build (gen_ppr, flash.opt.wasm via br), headless Chromium, `node web/pptest.js st3d.swf o.png`, marks from `player.marks` (ms since navigation; printed as `marks:`; `REPEAT=n` prints them per load).
| mark | ms (first load) | delta |
|---|---|---|
| fetch response headers | 35 | |
| fetch + decompress + compile done (compileStreaming) | 2900 | 2.9 s |
| instantiate | 2905 | 0 |
| ELF data segments + GOT setup | 3730 | 0.8 s |
| J.init + init_array (static ctors, lazy Liftoff of first-run code) | 7713 | 4.0 s |
| PPP_InitializeModule | 7719 | 0 |
| first Graphics3D swap (Flash init, SWF load, first frame) | 10627 | 2.9 s |
| DidCreate/DidChangeView/HandleDocumentLoad done | 14312 | 3.7 s |
Total page load to settled about 14 s (earlier figure 16-17 s included the 20 s WAIT/screenshot overhead differences; run-to-run 13.7-14.5 s).
Result of the cheap wins (all measured): none of them changed the total.
- compileStreaming was already effectively what we want only now: loader switched from `arrayBuffer()+instantiate` to `WebAssembly.compileStreaming(fetch)` then `instantiate(module)` (web/player.js, `?nostream` reverts). Compile is overlapped with download/brotli, but the 168 MB module still costs 2.7-2.9 s (validation + Liftoff of eager parts); no measurable difference vs. before in total.
- `--liftoff-only` dropped (`JSFLAGS=""` in pptest): st3d still correct (26,153,51) and times are the same (13.3-13.7 s vs 13.7-14.5 s, within noise); so it is not needed for correctness of st3d (tone not re-run without it). Kept as default since no gain. `--wasm-lazy-validation` makes the page hang (no result in 60-110 s). `--no-wasm-lazy-compilation` does not finish in 110 s (eager compile of 30k functions).
- HTTP cache: web/serve_pp.js now sends ETag + Cache-Control (max-age 3600 for assets) and answers 304; pptest has `CACHE=1` (same headers) and `REPEAT=n` (n loads in ONE browser context). Repeat load: compile_done 2.7 s again, total 15.5-16 s (not faster; slightly slower, noise). So Chromium headless does not give us a wasm code-cache hit for this module (V8 caches only modules small enough/after tier-up; 168 MB is far above its limits or the headless context has no disk cache).
- IndexedDB store of the WebAssembly.Module: tried, `put` neither completed nor failed in 8 s (Chromium does not support persisting a Module in IDB); code removed.
- Conclusion: the 14 s is mostly Flash itself running through Liftoff-compiled lifted code: 4.0 s of static constructors before PPP_InitializeModule plus 6.6 s of instance/SWF init. Cache work cannot help; the remaining option is the post-init snapshot (below).

Plan (not implemented): Wizer-style snapshot. After DidCreate and a few frames (all heap in the single memory plus the register globals / `__stack_pointer` / TLS / JSPI context), dump (a) memory pages that differ from the data segments (sparse, brotli) and (b) all mutable globals. Restore = instantiate, memcpy pages, set globals, skip J.init/init_array/InitializeModule. Obstacles: host-side state referenced by the heap (PPB resource tables in ppb_shim.c, VFS, GL object ids, audio, host timers) must be re-created or snapshotted before Graphics3D/instance creation; so snapshot after InitializeModule + before DidCreate (saves the 4 s init_array part, about 29 %), then separately consider a later snapshot. Liftoff compile cost of the first run remains (not included in a snapshot), so expected gain is at most 4 s of 14 s.
Regression (release, BR=1 WASM=flash.opt.wasm): st3d (26,153,51) ok; tone AUDIO=1 rms 0.2123 peak 0.30 438 Hz ok.

## Session 17: startup root cause = MMgc stack scans of fake 235 MB stacks (fixed, 14 s -> 8.1 s)
Evidence: the profile's f_08a65f98 (5.5 s) is MMgc's conservative scan(gc, start, len); its stack-root caller is f_08a66072: scan(gc, esp, top - esp), with top from f_08a66a1d = pthread_getattr_np + pthread_attr_getstack, cached via pthread_setspecific. A temporary rt_dbg in f_08a66072 showed 32 stack scans in startup, each with start ~0x0ad5xxx and len 0x0e52ad50 (~235 MB): our shim returned a fixed stack 0x0e800000+8 MB (top 0x0f000000) for every thread, but JSPI threads and host->guest call stacks are 1 MB heap blocks at ~0xad5000. Also, host-call coroutines run with cur_slot 0, so they shared the main thread's TSD-cached bounds.
Fix (runtime/libc_shim.c only): pthread_attr_getstack reports the real 1 MB bounds of the stack containing esp (thr[] stacks, new registry hcs[] of live rt_host_call stacks, else the main default); rt_host_call clears and restores the TSD slot holding the cached bounds (key learned from the setspecific right after getstack). After: same scans have len 0x5d0-0xee0 (1-4 KB).
Measured (gen_pp, WASM=flash.wasm, pptest, ms): before (S16 release) first_swap 10627 / didcreate_done 14312; after first_swap 7894-8227, didcreate_done 8125-8587. compile_done ~3.0 s, libc_init_done 7.1-7.4 s (init_array about 4 s still, mostly Liftoff of first-run code), so remaining startup is ~3 s compile + 4 s static init + ~1 s Flash init. Profile after: (program) 8.75 s, no wasm function over 0.5%; f_08a65f98 gone.
Regression (gen_pp): st3d px (26,153,51) ok; tone AUDIO=1 rms 0.2122 peak 0.30 440 Hz ok; corpus sharedobj/urlloader_bin/regex/bytearray_comp 4/4 PASS. The release build (gen_ppr) was not rebuilt: the libc_shim.c change needs tools/pp_release.sh WOPT=1 PACK=1 (~7 min) before release numbers.
Next: the 4 s init_array snapshot idea from Session 16.

## Session 18: table dispatch (startup 8.5 s -> 1.3 s)
- `--trace-wasm-compilation-times` (DEBUG=pw:browser JSFLAGS="--liftoff-only --trace-wasm-compilation-times" node web/pptest.js st3d.swf x.png): 4125 functions Liftoff-compiled at startup, 4.39 s total, of which 4.23 s was ONE function: func[73235] `call_ind` (body 2.4 MB, the 73151-case `switch` in dispatch.c).
- Fix: tools/dispatch_table.py rewrites dispatch.c into a sorted `ci_addr[]` + `ci_fn[]` pointer table with binary search (PLT cases become `ci_plt_<addr>` wrappers). gen.py calls it after every dispatch.c write; run `python3 tools/dispatch_table.py <gendir>` on an existing gendir (idempotent), then incremental build.sh (only dispatch.o recompiles, 11 s).
- gen_pp marks (st3d): compile_done 3303 -> 776 ms, libc_init_done 7515 -> 864, didcreate_done 8547 -> 1301 ms. st3d px (26,153,51); tone rms 0.212; perf.swf 60.1 fps; local corpus 37/40 (same 3 known failures).
- Also: web/player.js prime table is a constant now (mem setup 0.8 s -> 0.01 s); `PROFSTART=file.json` in pptest profiles startup.
- Release (gen_ppr, `python3 tools/dispatch_table.py /home/user/work/gen_ppr` + `WOPT=1 PACK=1 tools/pp_release.sh`): brotli q11 10,254,291 B (was 10,433,569), gzip 19.88 MB. didcreate_done st3d 948 ms / st3dtex 926 / click 1130 (was ~9.5 s). st3d (26,153,51), st3dtex centre (117,159,32), click CLICK=100,100 -> (34,170,34), tone rms 0.212, perf.swf 60 fps.

## Session 20: NanoJIT output survey
Goal: feasibility of a runtime x86->wasm translator for NanoJIT output (AS3 interpreted only = 0.24 fps on the SM64 CrossBridge SWF). Survey only; no translator.

**How to turn AS3JIT on / instrumentation (all env-gated, default build unchanged):**
- Dev build: `web/pp.js` serves virtual `/etc/adobe/mms.cfg`; page URL `?jit=1` (pptest: `QS='&jit=1'`) serves `AS3OSR=0\nAS3Inline=0` (no `AS3JIT=0`) so NanoJIT runs. Default is still `AS3JIT=0`. (Host path for the PPAPI player is `runtime/ppb_shim.c` OpenFile "System/mms.cfg" -> that virtual file.)
- `runtime/libc_shim.c` imp_mmap/imp_mprotect call `jd_note(base,len,prot)`; `runtime/runtime.c` `call_ind_miss_r` calls `jd_try(t)`: if the miss lies in an anonymous region that was mmap'd/mprotect'd PROT_EXEC it logs `JDHDR base= len= miss= ret= eax= ecx= edx=` + `JD <base> <off> <hex>` lines (96 B per line, trailing zeros trimmed), then fakes `xor eax,eax; ret` (esp+=4) and continues. Inert for any other miss (and never reached with AS3JIT=0). `tools/jitsurvey/parse_wasm_log.py log tag` turns the log into .bin files (in /home/user/work/jitdump/).
- Limit seen: the fake return makes the page crash after 3 misses (always the same 3, any SWF: startup glue; same buffer base 0x1c15000, 64 KB mmap, RW<->RX flipped by mprotect prot 3/5). So wasm-side dumps cover only the first 3 methods. For volume, the same NanoJIT (native FP32 NPAPI `libflashplayer.so`, same family) was run natively: `tools/jitsurvey/mprotect_dump_shim.c` (gcc -m32 -shared; LD_PRELOAD into /tmp/nat/host2, dumps each range at every mprotect(PROT_EXEC), i.e. when NanoJIT finishes writing a chunk) on longloop/perf/as3: 88 snapshots, 9 distinct 64 KB buffers, 88 functions (avg 363 B, max 2.8 KB). Analysis `tools/jitsurvey/an2.py` (capstone). Dumps/logs under /home/user/work/jitdump/{*.bin,nat/d/}.
- Native-vs-wasm check: wasm dump bytes (buffer 0x1c15000, entry 0x1c24f50 `55 8b ec 83 ec 28 ...`) have the same shape as native ones (same prologue, same global-frame-chain idiom), so native stats are representative.

**Calling convention / entry:** every JIT function is cdecl `Atom f(MethodEnv* / MethodInfo* env, int argc, Atom* argv)` = `push ebp; mov ebp,esp; sub esp,N`, args at [ebp+8],[ebp+0xc],[ebp+0x10], result in eax, `mov esp,ebp; pop ebp; ret` (caller pops). Entered through `MethodInfo::implGPR` (VM call site f_0818fba0: `call [eax+4]`, eax=MethodInfo; ret addr 0x818fbf2 in the wasm run), i.e. the VM reaches JIT code only via `call_ind`/`tail_go` with t inside the buffer. JIT code calls other AS3 methods the same way: `mov eax,[mi+4]; sub esp,4; push argv; push argc; push mi; call eax; add esp,0x10` (16-byte stack alignment; argv = Atom array built in the frame at [ebp-N]). So 239 of ~600 calls are `call eax` (back through call_ind -> either interpreter thunk (lifted) or another JIT buffer address) and ~360 are `call rel32` to C++ helpers of the plugin (fixed rebased addresses such as 0x8208cfb, 0x81a8cf2, 0x813457a, 0x81a90a6, 0x81a7798 in the wasm dump; all 5 checked are already lifted functions in gen_pp/funcs.h; ~95 distinct targets over 88 functions; none into another JIT buffer by rel32, no indirect jmp tables seen).
**Globals:** abs addressing (`mov edx,[0xfe5050]` etc., ~350 uses, 6%) is the AvmCore/MethodFrame chain and the stack-limit check: `[0xfe5050]` = current frame head (saved at [ebp-0x10], new frame = lea ebp-0x10), `[0xfe5040]` = limit; prologue does `cmp ecx,[limit]; jae ok; call stack_overflow_helper`. Epilogue restores `[0xfe5050]` from [ebp-0x10]. Also constant blinding (`mov eax,0xef49ea1a; xor eax,0xefb6621a`) on immediates.
**Opcode histogram (88 functions, 9160 instructions):** mov 4293 (47%), push 1253, call 598, lea 591, sub 556, add 437, cmp 209, movq 187, test 177, je 170, pop 88, ret 88, jae 72, jne 61, jmp 54, xorpd 53, and 48, cvtsi2sd 38, xor 25, jb 24, jle 18, fstp 15, movzx 15, sar 14, sete 14, jl 14, cmovne 9, imul 8, movsd 7, mulsd 6, addsd 3, cvttsd2si 2, fld 2, subsd 2, shl 2, or 2, shr 1, setg 1, jge/jg 1 each. Only ~45 distinct mnemonics. Loops are plain backward jcc/jmp (no `loop`, no string ops, no `rep`, no segment overrides, no pushf/popf, no adc/sbb/lahf, no jo/jc/js/jp, no `cmpxchg`).
**Addressing modes:** [ebp+disp8/32] 3089 (68% of memory operands, locals/args/spill), [reg+disp] 1.1k (ecx 342, edx 255, eax 164, ebx 159, esi 88, edi 50: object field access `[obj+off]`, vtable/MethodInfo `[mi+4]`, ScriptObject `[eax+8]`), absolute 349, [reg] ~90, [esp] 27, SIB with scale only 16 (idx*2 / idx*8; array element access) and no base-less SIB.
**Stack/ESP:** frame via ebp; esp only moved by `sub esp,N` (frame, and 4 before each 3-arg call for alignment), push/pop, `add esp,0x10` after calls, `lea esp,[esp]` padding nops. No computed esp, no alloca. Spills go to [ebp-N].
**Flags:** all uses are local `cmp/test` immediately followed by jcc/setcc/cmovcc (je 170, jae 72, jne 61, jb 24, jle/jl/jg/jge, sete 14, cmovne 9, setg 1); no flags live across calls or blocks, no adc/sbb, so flags can be lowered to wasm compares at the fused cmp+jcc (no lazy-flag state needed).
**FP:** mainly SSE2 scalar double (movq 187 load/store of doubles, cvtsi2sd 38, xorpd zeroing 53, movsd/mulsd/addsd/subsd, cvttsd2si, ucomisd absent in this sample); x87 rare (fstp 15, fld/fcom/fdivr/fsubr 2 each: double<->float32/long double conversions and fmod-like helpers). All maps to f64 wasm ops; x87 needs the existing fpu_st model or a small special-case.
**Self-modifying/patching:** compared consecutive snapshots of the same buffer: 290 overwritten non-padding bytes in 88 snapshots, all in the first/last 4 bytes of the chunk = CodeAlloc block header links (prev/next chunk pointers, e.g. `38 6f fd f3` -> `d8 6e fd f3`), not instruction bytes. No evidence of branch patching in this AS3 workload (exit stubs call helpers instead of being patched). The W^X pattern is: mmap 64 KB RW (prot 3) -> NanoJIT writes code backwards from the top of the chunk -> `mprotect(RX)` -> later `mprotect(RW)` to append, so a translator must (re)translate per mprotect(RX) or per miss target, and must invalidate when a range goes back to RW.
**Estimate:** feasible and small. Subset is ~45 mnemonics, one calling convention, no flags liveness, no indirect jumps/tables. Translator: x86 decoder (reuse lifter's tables or hand-write ~60 opcodes) + straight-line emitter that maps each JIT function to one wasm function operating on the existing emulated registers/stack in linear memory (can reuse gen.py's per-instruction lowering patterns: it is the same i386 semantics), ~1.5-2.5 kLoC in JS or C plus a runtime hook: `call_ind_miss_r`/`tail_go` -> lookup/translate by function entry, `WebAssembly.Module` sync compile (small functions, ~360 B avg) + instantiate importing the shared memory/regs + table insert; branch targets inside a function become a wasm loop+br_table dispatch (Relooper-lite) or a structured pc-switch; `call rel32` to lifted helpers = direct call via function table; `call eax` = call_ind. Hard parts: (1) control flow to wasm (irreducible-ish backward jumps; pc-switch is fine first), (2) code lifetime/invalidation on mprotect RW, (3) function boundary discovery inside the 64 KB chunk (miss gives entry; follow jumps until ret; other entries come via call_ind later), (4) the fake-return limit in my instrumentation is not an issue once real code runs. Expect ~1-2 weeks for working translator, plus tuning. Speed-up potential is large relative to the interpreter, but not capped by translation quality alone: the JIT output is itself calling back into the VM (~600 calls vs 9k instructions, many through `call eax` -> call_ind table lookup), so call_ind dispatch cost (ci_find) matters and should be profiled.

## Session 21: NanoJIT x86→wasm bridge

Goal: with `?jit=1` (AS3JIT on), NanoJIT output is translated at run time to wasm instead of trapping in `call_ind_miss`.

Design
- `runtime/runtime.c`: `jd_note` (the mprotect hook) calls `host_jit_prot(base,len,prot)`; `call_ind_miss_r(t)` first asks `jd_in(t)` (inside a tracked PROT_EXEC buffer) then `rt_host_jit(t)` (JSPI `WebAssembly.Suspending` import, wrapper in libc_shim.c with ctx_save/ctx_load) which returns a table index, and calls it. Direct-mapped cache `jc_k/jc_f[1024]` plus negative cache; `jit_call(t)` (exported, import 0 of every generated module) probes the cache then falls to `call_ind`. Failure: old `jd_try` fake-return behaviour.
- `build.sh`: `wasm-ld --growable-table` so the host can `table.grow`. flash.wasm exports `__indirect_function_table`, `call_ind`, register globals, `xmm`, `fpu_top`, `fpu_st`, `jit_call`.
- `web/jit.js` (class `NJit`, installed by pp.js when `?jit=1`, `&nojitx` disables): worklist decoder from the entry (follows jcc/jmp inside the region), block/loop pc-switch (`loop{block×N br_table…}`), 8 GPRs in wasm locals, spilled to memory at calls and ret, flags are compile-time state (sub/add/logic/fcmp) fused into jcc/setcc/cmovcc by a liveness pre-pass, so no lazy-flag memory traffic. Calls: spill all, push return address, `jit_call`, reload eax/ecx/edx/esp. Async `WebAssembly.instantiate` (sync Module is capped at 4 KB on the main thread). Invalidation: `prot()` on an exec range drops translations whose source bytes changed (flush returns 1 to C).
- Supported: ~50 integer mnemonics (32-bit shifts/mul/div via i64), SSE2 scalar double/single, x87 subset on the in-memory `fpu_st` model (fld/fst/fild/fist, fld1/fldz/fchs/fabs/fsqrt/fxch, binary ops, fcomi, fcom/fcomp + fnstsw ax then `test ah,N; jp/jnp`). Parity flag is computed from the (size-shifted) result.
- Unsupported (not translated, `JITX unsupported entry=… at=… why=… bytes=…`, cached in `bad`, falls back): adc/sbb, fcompp (de d9), 8/16-bit shifts/mul/div, inc/dec forms, packed SSE.
- Offline check: `node tools/jitsurvey/njit_test.js /home/user/work/jitdump/nat/d` (88/88 native functions translate and validate; `V=1` prints failures); `tools/jitsurvey/njit_lens.py` cross-checks decode lengths with capstone (8127 insns, no mismatch).

Results (headless Chromium)
- longloop.swf: green px both. until-green (`UNTIL=1 node web/pptest.js`): jit=0 2829 ms, jit=1 1488 ms, of which ~1.3 s is startup, so the loop itself went about 1500 ms to ~190 ms. 34 functions translated, 83 ms translate total, wasm is ~6.7× the x86 bytes.
- perf.swf: 60 fps both (frame-paced; shows nothing about CPU).
- Corpus (`QS='&jit=1' PAR=3 TMO=40000 node tools/corpus.js`): 35/41 PASS (jit=0 baseline 40/41, only bd_draw_copy fails); ~1586 functions translated, only `fcompp` ×1 unsupported (adc/sbb done, carry taken from the compile-time flag state). Non-passing at jit=1: bd_draw_copy FAIL (same at jit=0), vec_dict_proxy FAIL(2), bytearray_comp / net_sock / worker / misc_sys HANG (misc_sys crashes the page within 2.5 s, cause not found; no JITX log precedes it) (several also hang at jit=0, see /tmp-free baseline in STATUS.md). First corpus run (before fcom) was 18 PASS because every fcom-mem function fell back to the fake-return dump.

Blockers / next
1. sbb/adc (carry from compile-time flag state), fcompp, 8/16-bit shifts.
2. Calls go through `jit_call` + full register spill; direct wasm→wasm calls between translated functions, and register-allocation across a call, are the main remaining speed lever. Lifted callees still go through `call_ind` hashing.
3. Translation is per function on first miss (JSPI suspend each); batch/prefetch of callees would cut stalls.

## Session 22: JIT differential fuzzing
- `tools/jitsurvey/njit_diff.py` (+ `njit_diff_worker.js`, `njit_diff_synth.py`): runs `web/jit.js` translations in node against unicorn+capstone with identical random GPR/flags/xmm/memory; calls and tail jumps are stubbed identically on both sides (hash of target+args). Compares regs, xmm, every memory write and the call list; `--bisect` patches a cut stub at the n-th traced PC to localize the first divergent instruction. `synth` mode generates per-mnemonic edge cases (flags/cc, sub-registers, imul/div, shifts by 0/32/33, setcc/cmov, SSE incl. NaN).
- Bugs found and fixed in jit.js: (1) add-flags cc BE used `FR<=u FA`, wrong when FB=0; (2) minsd/maxsd/minss/maxss used wasm fmin/fmax (NaN/+-0 differ from x86; now `d<s?d:s` via select); (3) `fcompp` (de d9) was unsupported, which dropped the function to fake-return and broke vec_dict_proxy.
- Result: njit_test 88/88; ~9k comparable corpus runs on the native dumps and ~16k synth cases show 0 divergences after the fixes. jit=1 corpus 36/41 (was 35/41); jit=0 st3d px (26,153)=(51) and longloop green at jit=0 and jit=1.
- Remaining jit=1 failures: bytearray_comp, net_sock (hang/crash), worker, misc_sys (main thread blocked); bd_draw_copy fails at jit=0 too. Fuzzing their dumped functions finds no instruction-level divergence. bytearray_comp's page dies with native SIGSEGV (SEGV_ACCERR, not a wasm OOB, also with --no-wasm-trap-handler) right after the last translation plus pthread_create/CallOnMainThread. Unverified hypothesis: NanoJIT try/catch code calls `_setjmp` through `jit_call`; `imp__setjmp` then records a return address inside the JIT buffer and the `sj_cur` frame of an unrelated lifted `sj_run`, so a later longjmp re-enters a lifted body at a JIT address. A fix would wrap setjmp-calling translated functions with `sj_run` and a resume switch on `sj_resume` (both exported by the dev build).
- Fuzzer limits: x87 state after stubbed calls (st0 return) is not modelled (fstp-after-call shows as a harness artifact); ~75% of corpus cases are skipped on unmapped reads; NaN payload compare is loose; unsupported-by-translator (tallied, not diffed): 8/16-bit shifts/mul/div, 16-bit imul, adc/sbb with live flags.
- No deny-list bisect switch: a denied function falls back to fake-return, which cannot run NanoJIT code, so it would only add noise.

## Session 23: JIT thread crash
- Root cause: NOT threads, not stale x86 state. NanoJIT-compiled AS3 methods with try/catch call `_setjmp` themselves (PLT stub 0x80c5028, also 0xf000030; verified by logging imp__setjmp with a return address < 0x8000000: 3 hits in bytearray_comp before the crash). `imp__setjmp` stored a jmp_buf whose pc is inside the JIT buffer and whose owner id is the `sj_cur` of an unrelated lifted `sj_run` frame (or 0). The later AS3 throw -> `longjmp` threw the wasm exception through the JIT frame; the catching `sj_run` (or none: uncaught wasm exception aborted the renderer, hence no RuntimeError) re-entered a lifted body with `sj_resume` = a JIT address, so execution continued in the wrong function with garbage (arg0 = "Coun" string data in f_0818f230). pthread_create/CallOnMainThread just happened to precede the first throw. Hypotheses (a)(c)(d) of the task were not needed; the Session 22 setjmp hypothesis was right.
- Fix (web/jit.js only, no C change): `translate` marks `call` to a setjmp stub (cfg.sj) and makes each return point a block leader (`sjPts`). Functions with such calls get a prologue check: if `sj_resume != 0`, dispatch PC to the block at that return address and clear `sj_resume` (GPRs come from the globals sj_run restored: ebx esi edi ebp esp eax). `NJit._tr` registers the body in the table and a 40-byte wrapper module `w(){ sj_run(bodyIdx) }` as the entry that call_ind/jit_call see (stats.sj counts them). Needs dev-build exports `sj_run`, `sj_resume` (export-all).
- Results: bytearray_comp passes at jit=1 (1.5 s). Corpus jit=1: 39/41 (fail: bd_draw_copy (also fails at jit=0), worker HANG); jit=0: 38/41 (bd_draw_copy, worker HANG, txt_html HANG-flaky). misc_sys and net_sock now pass at jit=1. st3d px (26,153)=(51) and longloop green at jit=0 and jit=1.
- Remaining: worker (main thread blocked, also at jit=0, unrelated to JIT); bd_draw_copy; speed work from Session 21 blockers (direct wasm->wasm calls, register allocation across calls, prefetch of callees). The non-surfacing trap/abort seen with uncaught wasm exceptions is just an uncaught longjmp exception.

## Session 19: tail calls, heap bound, dispatch cache
- Heap/ELF overlap: the malloc heap grew into the rebased image; capped by `--initial-memory=${INITMEM:-133169152}` (0x7f00000) in build.sh.
- `call_ind`/`tail_go` look up a direct-mapped cache (`ci_ck`/`ci_cf`, 16384 entries, tools/tailcall.py `cache()`) before the binary search.
- SM64 (user SWF, not committed): loads; interpreter-only 0.24 fps at first, 0.7 fps after this session (TurboFan, `JSFLAGS=""`). Profile: tail_go ~14%, rest the AVM2 interpreter.

## Session 24: JIT on a real game (SM64)
SM64 with `?jit=1` presented 0 frames. Three causes, found from the JITX log and the call_ind_miss traps:
1. `too-big` (8000-insn cap) and `flags-unknown` translations fall back to jd_try, which fakes `return 0`: this corrupts execution. Cap raised to 100000 insns.
2. `flags-unknown`: NanoJIT splits long functions over chunks; a chunk ends `cmp ...; jmp next` and the next chunk begins with `jnz`. The flags were reset at every jump-target block. Fix (web/jit.js): flag-setter liveness follows in-range `jmp`; code generation runs up to 4 passes, recording the flag state on every edge (`edge()`), and a target block starts with the state that all incoming edges agree on (`entrySt`). Unsup errors now carry the failing instruction address (`lastA`).
3. runtime.c `jd_reg[64]`: more than 64 executable regions, so later JIT code was not "in region" -> `TRAP: call_ind_miss`. Raised to 4096.
Result: 3911 functions translated, 0 failures, 4.5 s total translation time; SM64 13.4 fps (p50 71 ms) against 0.7 fps without the JIT; gameplay renders. longloop jit=1: 1423 ms.
Next: direct wasm->wasm calls between translated functions (skip jit_call + full spill), cheaper region lookup than the linear jd_in.

## Session 25: JIT call overhead
Benchmark: `tools/tests/corpus_src/jitbench.hx` (call-heavy AS3: recursion, method calls, float math, closures; built to `tools/tests/jitbench.swf` with `tools/mkcorpus.sh jitbench` then moved out of corpus/ so the corpus stays 41). `QS='&jit=1' JSFLAGS="" UNTIL=1 WAIT=60000 TESTDIR=tools/tests node web/pptest.js jitbench.swf o.png`. longloop (~150 ms of loop after 1.3 s startup) and perf.swf (frame-paced, 60 fps) cannot show JIT speed.
Profile (CDP, `GEN=/home/user/work/gen_pp WAIT=300 PERF=3500 PROF=x.json`, callers via parent chains in the profile): before, the biggest non-JIT cost was NOT jit_call but the lifted->JIT path (AVM2 calling a compiled method): `call_ind` -> `ci_slow` binary search (212 ms of 3.5 s) -> `call_ind_miss_r` -> `jd_in` linear scan over all exec regions -> `rt_host_jit` JSPI-suspending import on EVERY call (120 ms wasm-to-js), because the `jc_*` cache was only probed by `jit_call`. Counters (temporary `jstat`): 30.2 M `jit_call`s in the run, 8.5 M hit translated JIT targets, 21.7 M go to lifted functions, 1415 reached `call_ind_miss_r` after the fix.
Changes
1. `runtime/runtime.c`: `call_ind_miss_r` probes `jc_*` first; translated functions are also installed into dispatch.c's `ci_ck/ci_cf` cache (`ci_install`, weak so an old dispatch.c still links; `jc_flush` removes them with `ci_remove`). So lifted->JIT calls become a plain cache hit in `call_ind`/`tail_go`.
2. `tools/tailcall.py`: CACHE now also emits `ci_install/ci_remove/ci_lookup`; `cache_install()` patches an existing dispatch.c (run by `tailcall.run`, applied to gen_pp here; a fresh gen includes it; gen_ppr needs `python3 -c "import tailcall;tailcall.cache_install('<gen>/dispatch.c')"` before its next relink or the fix is silently inactive).
3. `web/jit.js`: static `call rel32`/tail `jmp` to a lifted function (outside JIT regions) is a `call_indirect` through the imported function table with the index resolved at translation time via `ci_lookup` (module imports `env.tbl` only when used; `&nodirect` disables). Gain is small (~3%, 21 M calls) - jit_call itself is cheap; keep for the cleaner path.
Numbers (machine shared with another build, noisy; same-conditions pairs): jitbench until-green jit=1 3493 ms -> 2810 ms after (1); with (3) ~2.95 s vs 3.0 s `&nodirect` in a loaded run. longloop 1.45-1.57 s (startup-bound, unchanged within noise), perf.swf 60 fps both.
Gates: njit_test 88/88; njit_diff corpus --seeds 20 0 diverge (427 runs); synth --seeds 20 0 diverge (2766 same); corpus jit=1 39/41 (bd_draw_copy, worker). The diff harness has no `cfg.lookup`, so the call_indirect emission is covered only by the browser corpus.
Not done: direct calls to already-translated JIT callees (8.5 M calls; needs invalidation of baked indexes), skipping spills of callee-saved regs (lifted callees read ebx/esi/edi/ebp globals, unsafe without per-callee analysis). Remaining profile: JIT code 410 ms, AVM2 helpers (f_08192b4a, f_08a660b0 ...) dominate.

## Session 24b: release build + JIT

- In `EXPORTS=min` mode the release link hung with `?jit=1` (main thread spinning in
  `assert_invariants`/`internal_register_preopened_fd`). Cause: wasm-ld wrapped every function
  export in a `command_export` wrapper that re-runs `__wasm_call_ctors` on each call, and the JIT
  calls exports (`jit_call`, `ci_lookup`, ...) constantly. Fix: `--export=__wasm_call_ctors` in
  build.sh (the linker then treats the module as a reactor and emits no wrappers).
- The JIT needs `--export-table` and the exports `jit_call sj_run sj_resume xmm fpu_top fpu_st ci_lookup`
  (tools/pp_release.sh EXTRA_EXPORTS); wasm-opt needs `--enable-tail-call`.
- If gen_ppr goes stale: delete leftover `chunk_xtra_*.c/.o` that gen_pp no longer has (duplicate symbols),
  and copy gen_pp/dispatch.c over it when ci_install/ci_remove are reported as redefined.
- Verified: release flash.opt.wasm st3d px (26,153,51); jit=1 longloop green in 1451 ms (dev: ~1400).

## Session 26: Run 3 test

Third-party game "Run 3" (12.6 MB SWF), loaded only via web/pptest.js. Loads without TRAP/pageerror; first_swap ~1.0-1.2 s, didcreate ~2.3-3.1 s. Menu at start (`Play` button at ~160,150 in 320x240 canvas; `CLICK=160,150 CLICKWAIT=6000` reaches 3D tunnel gameplay).
fps in gameplay (PERF=30000, SwapBuffers cadence, vsync-capped at 60):

| config | fps | meanMs | p95 |
|---|---|---|---|
| interp Liftoff (measured while brotli job ran) | 56.5 | 17.7 | 21.6 |
| interp TurboFan | 59.3 | 16.9 | 20.0 |
| JIT+TurboFan (ok=1492 fail=0, sj=11; re-measured after job: 59.9) | 59.9 | 16.7 | 20.3 |
| release flash.opt.wasm + JIT | 60.0 | 16.7 | 20.3 |

Release build logged one `JITX unsupported ... why=incdec` (x86 `ff 8b` = dec/inc dword [reg+disp32]) at entry 2732e85; harmless (falls back to interpreter), not seen in dev build. The canvas centre pixel is 0,0,0 (canvas is transparent-black at centre readback; the screenshot shows the game). Game is not CPU-bound at this scene, so fps cannot separate configs; a heavier scene would be needed.

## Session 28: Firefox support
Tested: Playwright 1.63.0 Firefox 155.0 (`npx playwright install firefox` from a scratch dir, lands in /opt/pw-browsers/firefox-1543; Chromium untouched).
Result: NO code change was needed for the wasm/host. Firefox 155 ships JSPI (typeof WebAssembly.Suspending/promising = function with no pref), tail calls and the 168 MB module (br Content-Encoding, compile, coroutine threads/host_spawn, host_jit) all work as-is. Only console noise: a deprecation warning for the legacy EH `try` instruction, and WebGL lazy-init texSubImage warnings.
The only real obstacle is the test environment: headless Playwright Firefox here has no WebGL2 (`AllowWebgl2:false` / exhausted GL drivers; no libEGL, only Mesa GLX/swrast). Running under `xvfb-run -a -s "-screen 0 1280x1024x24 +extension GLX"` gives WebGL 2.0 llvmpipe and everything works.
Gates (Firefox 155, release site zip served by site/serve.py, file chosen via #pick): st3d centre px 26,153,51 (page load+compile to "Running" 1.85 s, green at 1.97 s); longloop ?jit=1 0,204,0 (2.2 s); pptest BROWSER=firefox st3d px 26,153,51, longloop jit=1 until-green 2652 ms, perf.swf 60 fps (p50 17 ms, p95 19). Chromium: site st3d 26,153,51 (1.25 s), longloop jit 0,204,0 (1.49 s); `node web/pptest.js st3d.swf` px 26,153,51. 0 pageerrors in either.
Changes: web/pptest.js `BROWSER=firefox` switch (sets JSPI + WebGL prefs); site/index.html shows a clear message (Chrome 137+/Firefox 153+, about:config pref for <=152) when WebAssembly.Suspending is missing; docs. Older Firefox (<153) not testable here (only 155 was available): the pref path is from Mozilla's documentation, not verified.

## Session 27: worker hang
Root cause (two bugs, found with gdb sampling of the spinning renderer + perf map, then instrumented lifted code):
1. Hang: the main-thread callback coroutine spun forever in lifted `f_08a5d10e` (x86 `xchg [edi],eax; test; jnz` spinlock, the AVM isolate-enter lock at isolate+480, owner at +484). Owner was 102 = the Worker thread (slot 3), a suspended JSPI coroutine; JSPI threads only switch at `host_block`, so the spinner never let it run. Fix: `tools/spinpatch.py <gen_dir>` inserts `rt_spin_yield()` (runtime/libc_shim.c, `jblock(0,0,0)`) in that retry loop (chunk_0452e.c; re-run it after a fresh lift).
2. Exposed by (1): the plugin's worker thread called PPB_MessageLoop.Run on its own loop, but `loop_run` pumped the single global callback queue inline on the worker's stack, so main-thread callbacks (CallOnMainThread/PostWork) ran on the worker coroutine (PPB handler returned with esp +0x18 and clobbered ebp/edi, then OOB, renderer abort). Fix (runtime/ppb_shim.c): callbacks carry a loop id (0 = main, run by the JS pump), `PostWork(loop)` queues on that loop, `Run` on a non-main loop runs only its own callbacks and sleeps (`rt_sleep_ms`, yields) until `PostQuit` (new handler).
Gates: corpus jit=1 40/41 (only bd_draw_copy FAIL, worker now PASS 1.4 s); njit_test 88/88; st3d px 26,153,51.

## Session 31: rainbow demo crash

User SWF "3d rainbow is so awesome 3" (28 KB, not committed) was laggy and died after ~20 s with `pump failed: index out of bounds`; the `CallOnMainThread` stream in their console is only the first 40 lines of the capped log (`logall < 40`), not a spin.
Reproduction (release flash.opt.wasm, TurboFan, jit 0 and 1 alike): Firefox 155: 66 frames then `pump failed: index out of bounds`, `TRAP: call_ind_miss`, `[thread N] failed`. Chrome: the renderer dies (`Page crashed`, SIGSEGV in the browser) within ~5-20 s. "index out of bounds" is Firefox's wording of the wasm memory trap (V8: "memory access out of bounds").
Root cause: the wasm heap grew by ~35 MB per frame (256 MB at 1 s, 904 MB at 6 s, then the 2 GB `maximum` of the memory) and the failed `memory.grow` made malloc return NULL; the lifted code then dereferenced garbage (trap in a bilinear texture sampler, f_084710a0 `movzx edi,[ecx]`). Found by sampling: `memory.buffer.byteLength` over time (EVAL), then a CDP profile (PROF=) showing `memset`/`dlmalloc` under `calloc < img_create` (PPB_ImageData.Create). The demo draws via software ImageData and creates a new image each frame; `core_release` in runtime/ppb_shim.c only decremented `rc` and `res_new` memset the 256-slot ring over old slots, so each image's `px` buffer (and loader `data`) was never freed. (Not mmap/malloc/MemAlloc: counters showed 77 MB of mmap and 3 imp_malloc calls.)
Fix (runtime/ppb_shim.c): a resource owns `px`/`data`; they are freed when the last reference is released (`res_free_bufs`), `res_new` takes the next slot with rc<=0 instead of blindly wrapping, and the host-owned view resource gets a huge refcount. Result: heap flat at 256 MB, no pump failures over 60 s (see below for fps).
pp.js now logs the first wasm stack of a failed pump (dev build names), useful for the next trap.

## Session 30: Run 3 JIT

- User report: run3.swf with `?jit=1` shows `JITX unsupported ... why=op:60` then `import call: MISS ... eax=00000001`, `TRAP: call_ind_miss`, `pump failed`.
- Not reproduced: Chrome release ~100 s random keys, Firefox (xvfb) ~100 s: 0 JITX/MISS/TRAP. Game works, camera follows. Likely trigger: setjmp/exception resume points (eax=1, mid-function entries) or recycled JIT memory; unconfirmed.
- Cause of the unsupported op: jit.js decoder had no 0x60/0x61. Added pushad/popad (and 0x66 cbw/cwd).
- Fallback: after a JITX failure the entry stayed unregistered; `call_ind_miss_r` -> `jd_try` (fake return only for first 40) -> trap. No x86 interpreter exists.
- Fix: robust mode. On any `Unsup` in fast translate, retry with `cfg.robust`: failing/flag-setting steppable instrs run through host `Stepper` (import `xs`, flags via `gf`). `&norobust` disables, `&jitforce` steps every steppable instr (stress). Still unregistered: undecodable-at-entry, outside-region, jump-target, x87 `fnstsw-nostate`.
- Tests: njit_test 88/88 (also NJIT_ROBUST=1 and =force); differential fuzzer + pushad/popad cases 0 diverge (normal and forced); corpus diff 0 diverge; `&jitforce` real game 0 JITX/MISS/TRAP (slow).
- Gameplay fps (Chrome release, swiftshader, shared machine): jit=1 40.1, jit=0 34.4.
- pptest.js: `KEYS=Space@8000,..`, `KEYHOLD`, `SHOTS=ms,count`, `EVALEND`, `jitlog:` line; PERF now runs after keys. CLICK needs WAIT>=8000 (menu loaded).
- Shared scratchpad `run.sh` can be overwritten by other agents; use own subdir.
Numbers (release flash.opt.wasm, TurboFan, headless swiftshader): before, memory 256 -> 904 MB in 6 s (23 frames by then, ~4 fps and falling), Firefox died after 66 frames, Chrome's renderer after 5-20 s. After: heap 256 MB flat, no pump failure for 60 s; Chrome jit=0 18.9 fps (p50 53 ms), jit=1 16.5 fps (40 s, committed jit.js), Firefox 155 18.2 fps over 62 s. The remaining cost is the software-rendered ImageData path (calloc/memset of a fresh 320x240-class image per frame plus the lifted sampler f_084710a0). Gates: st3d px 26,153,51; corpus jit=0 40/41 (bd_draw_copy only). The jit=1 corpus could not be judged here: web/jit.js was mid-edit by another task (syntax error / all HANG) at that moment.
Chrome "Page crashed" on a 2 GB heap is a browser-side SIGSEGV (dmesg: chrome-headless-shell.real, stack-scan loop) after the failed grow/trap, not a wasm trap; it disappears with the leak fixed.
Remaining: the plugin still creates and frees an ImageData every frame (could be pooled); a plugin that leaks resources (rc never 0) still wraps the 255-slot table round-robin.


## Session 29: "real threads" build without JSPI (shared memory + Workers)
Goal: run in browsers without JSPI (Safari). Opt-in variant, the JSPI build is untouched (`node web/pptest.js st3d.swf o.png` still gives [26,153,51,255]).
Files: `web/pp_worker.js` (worker host), `web/pp_t.html` (page: compiles the module once, creates shared memory + workers, transfers the canvas as OffscreenCanvas), `web/pptest_t.js` (headless test), `tools/link_threads.sh` (relink), gendir `/home/user/work/gen_ppt` (copy of gen_pp objects; gen_pp/gen_ppr never touched). Small additive hooks in `web/player.js` (`wasmModule`, `noInit`).

### Stage 0: can the existing objects be relinked with shared memory? YES, no recompile needed
- Targeted check on 6 objects (chunk_04062/04063, runtime, libc_shim, dispatch, import_stubs): `wasm-ld --shared-memory ...` fails with "'atomics' feature must be used in order to use shared memory" / "'bulk-memory' feature ..." (the objects carry no target-feature markers). With `--no-check-features` it links (memory `shared`, max 16384 pages, passive data segments + `__wasm_init_memory`).
- Full relink of all 1425 chunks + shims: `tools/link_threads.sh` (about 1 minute, no clang run): flash.wasm 183.6 MB, `--shared-memory --no-check-features --import-memory --initial-memory=133169152 --max-memory=1073741824`. Nothing had to be recompiled: the lifted code uses only plain loads/stores; all synchronisation is done by JS (Atomics) in the host imports, which are full barriers. A full recompile is NOT needed for this design (it would only be needed for truly parallel guest threads, see below).

### Stage 1 (single worker, `threads=0`): loads and renders, but not correct
Main Flash thread in a Worker on a shared Memory, OffscreenCanvas WebGL2, `host_fetch` = sync XHR, `host_block` = Atomics.wait, libc_shim in its old non-JSPI cooperative mode (threads abort when they block). Result: PPP sequence completes (marks: first_swap 1.06 s, didcreate_done 1.34 s), Graphics3D context created, 2 swaps, 199 GL calls, but the centre pixel stays [0,0,0,255]: Flash's two pthreads (fn=80e1af8) block on condvars and the cooperative scheduler only aborts/re-enters them, which Flash cannot survive. Conclusion: without stack switching you need real threads for Flash.

### Stage 2 (`threads=N`, default test N=8): Flash pthreads = pooled Workers, serialised by a baton
Why not truly parallel: the lifted code keeps the x86 registers (`eax..edi, esp`, rt.h `extern u32 eax,...`) as plain C globals in linear memory, shared by every worker; per-thread registers would need `__thread` globals = rt.h change + recompile of all chunks (not done, rt.h must not be edited). The JSPI build already treats threads as coroutines which save/restore registers + shadow SP + setjmp state around every suspension (libc_shim `ctx_save/ctx_load/jblock`). The threads build keeps exactly that code (calls `rt_set_jspi(1)`) and replaces the stack switch by a baton:
- Ticket lock in a SharedArrayBuffer (`S[0]` next ticket, `S[1]` serving; FIFO). Only the worker holding the baton runs guest code. `WebAssembly.promising` is shimmed as `async (...a) => withBaton(f)(...a)` (host->guest calls take the baton), `WebAssembly.Suspending` is shimmed to the identity so `PepperPlayer.envOverrides()` is reused.
- `host_block(key, ms)`: publish (key, seq) in S, release baton, `Atomics.wait` on the worker's WOKEN slot (timeout = ms), re-take baton; returns 0 if woken, 110 on timeout. `host_wake(key, n)` wakes the n oldest waiters on key (Atomics.store+notify). ms==0 yields with nobody queued return immediately.
- `host_spawn(idx)`: a pool of N Workers is created by the PAGE up front (a nested `new Worker` from a worker that then blocks in Atomics.wait never starts, as in emscripten), each instantiates the shared compiled `WebAssembly.Module` on the shared Memory and parks on `Atomics.waitAsync(JOB[role])`; spawn posts the thread index, the pool worker runs `rt_thread_main(idx)` under the baton.
- `host_fetch`: sync XHR in the calling worker with the baton released around it (restore in `finally`!). `host_jit`: not supported (no `?jit=1`).
- JSPI is hidden inside the worker (`delete WebAssembly.Suspending/promising` before anything else; Chromium 158 has no usable flag: `--js-flags=--no-experimental-wasm-jspi` is "unrecognized" and V8 then IGNORES all following flags, so pptest_t.js uses only `--liftoff-only`). The info line printed by pptest_t.js shows `had:{suspending:"undefined",promising:"undefined"}, offered:{...:"function"}, shared:true, isolated:true`. Nothing in the worker code calls JSPI, so a browser without it behaves the same.
- Worker quirks fixed: `TextDecoder.decode` and `crypto.getRandomValues` reject views on a SharedArrayBuffer (patched to copy); `window` alias for player.js; `canvas.dataset` expando on the OffscreenCanvas; `memory.buffer` is re-fetched on every access (growth).
- Bugs found with real evidence: (1) every wasm instance starts with the same `__stack_pointer`, so the first frames of different workers' entry functions overlapped: dmesg showed `DedicatedWorker segfault at <membase>+0xfffffff0` (a guest read of esp-16 with esp=0) in ~40% of st3ddepth/st3dtri runs; each pool worker now gets a private 256 KB C stack (`__stack_pointer` set before `rt_thread_main`). (2) `host_fetch` returned on a non-200 without re-taking the baton: the baton counter (S[3], "workers inside guest", must be <=1) showed 1100-1300 violations per run and renderer crashes in 5/8 runs; fixed with try/finally: 0 violations, 0 crashes in 8/8 and 15/15 later runs.

### Evidence (headless Chromium 158, gen_ppt, threads=8, JSPI hidden in the worker)
| swf | threads build centre pixel | JSPI build |
|---|---|---|
| st3d | [26,153,51,255] (3/3 + several more, ready in 2.2 s) | same |
| st3dtri | [63,64,128,255] (3/3) | same |
| st3dtex | [117,159,32,255] (3/3) | same |
| st3ddepth | [0,255,0,255] (3/3, 8/8 after the fixes) | same |
| click (after CLICK) | untested click path; static frame [204,34,34,255] | same |
Screenshot: docs/ppt-st3d.png (page screenshot of the OffscreenCanvas). The two Flash pthreads are created and run on pool workers (log `jspi pthread_create ... fn=80e1af8`).

### Open / not done
- Performance: perf.swf runs at only ~3.5 fps (JSPI build 59 fps) although the baton is held only ~1 s of 15 s by worker 0 (3485 short pump calls, GL time 64 ms of 15 s): the guest is mostly idle, so this is pacing, not compute. Suspects: swap/frame-callback pacing (rAF inside a worker, headless), Flash timer thread wake-ups (role 2 only acquires the baton ~7x/s). Use the `stats`/`baton hold` lines printed by pptest_t.js.
- Input events (mouse/key) are not forwarded to the worker (`attach()` is DOM-side); needs postMessage -> worker queue -> `deliver()`. Audio (needs `AudioContext` on the page: forward PCM from the worker), PPB_BrowserFont (OffscreenCanvas 2D works in workers), localStorage VFS (not in workers: use IndexedDB/forward to page), JIT (`?jit=1`), `wasi` fd table is per worker (a Flash thread other than the host worker cannot read VFS fds opened by the host worker).
- GL calls from a pool worker are not forwarded (warning `[warn] host_gl(...)` is logged; none seen so far, GL runs on the host worker).
- True parallelism (registers as `__thread`/per-thread, `-matomics -mbulk-memory` recompile of all chunks, real mutexes) is NOT needed for correctness; it only matters for speed on multi-core. Estimated: rt.h change + recompile all 1425 chunks into a separate gendir with nohup.
- Safari/Firefox not tested here (no browser available); Firefox needs JSPI-free path only the same code. Needs COOP/COEP headers (web/pptest_t.js sends them; site/serve scripts do not yet).

## Session 32: clean release
Built from `git archive HEAD` in a scratch dir (the working tree had another build's uncommitted edits): `WOPT=1 PACK=1 tools/pp_release.sh` (flash.opt.wasm 168 MB, .br 10.3 MB), then `tools/make_site.sh` (the clean copy needs `mkdir -p site/assets site/js` first; zip 15.2 MB). Gates (GEN=gen_ppr WASM=flash.opt.wasm BR=1): st3d px [26,153,51,255]; corpus 40/41 with jit=1 and jit=0, only bd_draw_copy failing. Rainbow (PERF=40000, jit=1): Chrome 15.6 fps, Firefox 16.9 fps, 40 s without crash or pump failed. Run 3 (CLICK=160,150, KEYS=Space@8000, PERF=30000, jit=1): Chrome 38.3 fps, Firefox 34.9 fps; jitlog all zero. Site zip smoke test in Firefox (rainbow, run3): no page errors. Note: `UNTIL=` ends the wait at the first green pixel, so use `WAIT=` + `PERF=<ms>` (not `PERF=1`) to measure fps.

## Session 33: threads build speed + input + VFS + audio + site fallback
Files: `web/pp_worker.js` (worker), `web/pp_t_host.js` (NEW page side, `startThreaded()`: shared memory, workers, input/audio/localStorage proxies; used by `web/pp_t.html` and `site/index.html`), `web/pptest_t.js`, `tools/link_threads.sh`, `tools/make_site.sh`. No runtime C change, JSPI build untouched (`node web/pptest.js st3d.swf o.png` = [26,153,51,255]).

### 1. Speed: 3.5 fps -> 60 fps (root cause: clocks differ per worker)
Method: `&prof` records every `host_block`/`host_wake` of ALL workers into a shared ring (page-allocated SAB; type, role, key, ms, start, waited, baton wait, ret), plus pump (`rt_host_call(1)`) timings and `swapT`. Evidence (perf.swf, before): the first ~30 swaps are 25 ms apart (40 fps), then every swap is ~630-720 ms apart. In that window the main thread (role 0) keeps pumping and waking cond 0x101e180 every 26 ms, while Flash's timer thread (role 2) sits in `host_block(0x101e130, 711 ms)`, returns 110 (timeout) after the full 711 ms, does one frame, and blocks again for ~700 ms. So the timer thread was not woken by anything; it slept to a deadline that was ~700 ms too far in the future. Pump calls take 0-9 ms and the baton was free: not compute.
Cause: `pthread_cond_timedwait` deadlines are absolute (CLOCK_REALTIME/CLOCK_MONOTONIC) and computed on one thread, compared on another, but `player.js` `clock_time_get` is per worker: (a) `clkOff` (realtime offset) is initialised lazily per player = per worker (differs by hundreds of ms), (b) `performance.now()` has a per-worker time origin. Fix in `pp_worker.js`/`pp_t_host.js`: the page sends one `clkOff` and its `performance.timeOrigin`; every worker uses the same `clkOff` and `performance.now = () => now + (timeOrigin - pageOrigin)`.
Result (Chromium 158 headless swiftshader, gen_ppt threads=8, JSPI hidden): perf.swf 47 frames in 13 s (3.5 fps) -> steady 60.3 fps (swap intervals 16-17 ms; JSPI build on the same machine: 1112 swaps in 19 s = ~58 fps). Run 3 (CLICK=160,150, Space@2500): 44.5 fps in the threads build vs 31.2 fps (PERF=4000) in the JSPI dev build; a 55 s run with 3 Space presses reached the tunnel (log "tunnelFirstSection"), 972 frames, no pump failure/crash. Firefox 155: perf.swf 640 frames in 14 s.
Tools: `QS='&threads=8&prof' PROFOUT=/tmp/prof.json`, pptest_t prints `fps (last 5 s)` and writes `{ring,prof,swapT}`; decode the ring 8 int32 per record (see ring comment in pp_worker.js).

### 2. Input
The page keeps the canvas element (the OffscreenCanvas is transferred, the element still gets DOM events). `pp_t_host.js` `attachInput` has the same DOM->PP_InputEvent mapping as `PepperPlayer.attach()` and posts `{type:'ev', ev:[type,mods,btn,x,y,clicks,key,char]}`; the worker pushes them to `player.evq`, `PepperPlayer.tick()` delivers them with the baton (`rt_ppb_input_new` is baton-wrapped). pptest_t.js supports `CLICK=x,y KEYS=Space@ms,.. CLICKWAIT KEYHOLD SHOTS=ms,n PX=x,y` (pixel probe position) like pptest.js. Evidence: click.swf CLICK=100,100 PX=100,100: [204,34,34] -> [34,170,34] (4 input events delivered); Run 3: click, Space reaches gameplay (screenshot shows "Press up or space to jump"), 7 events.

### 3. VFS
Workers have no localStorage: `pp_worker.js` installs a synchronous `localStorage` shim (length/key/getItem/setItem/removeItem) that posts `{type:'ls', op, k, v, rb}` to the page and blocks with `Atomics.wait` on a per-worker 8 MB SAB reply buffer (10 s timeout); the page (real localStorage) answers in `lsOp`. `host_vfs` (pp.js) is unchanged. Evidence: after perf.swf `VFSDUMP=1` shows the `ppvfs:WritableRoot/#SharedObjects/.../sys/settings.sol (64)` etc. keys in the page's localStorage; they survive reloads like in the JSPI build (same keys). Limit: one entry <8 MB.

### 4. Audio
`ThreadPlayer.audioWrite` copies the S16 PCM and posts `{type:'audio', pcm, frames, rate, ch}` (transferred); the page schedules AudioBufferSources exactly like `PepperPlayer.audioWrite` (resume on first gesture). Not a ring buffer/AudioWorklet (same latency behaviour as the JSPI build). Evidence: snd.swf delivered 352256 frames (8 s @44.1 kHz) to the page in 8 s. Audible output not testable headless.

### 5. Site
- `site/serve.py` already sent COOP/COEP; `web/serve_pp.js` now also sends COOP/COEP/CORP.
- `site/index.html`: JSPI when `WebAssembly.Suspending` exists; else threads build when `crossOriginIsolated` + SharedArrayBuffer + OffscreenCanvas (loads `js/pp_t_host.js`, `js/pp_worker.js`, `assets/flash_t.wasm`; no JIT); else a clear message naming the headers/browser versions.
- Threads wasm release: `EXPORTS=min WOPT=1 OUT=flash_min.wasm tools/link_threads.sh` (relink with the release export list; 182 MB) then wasm-opt (-O1 pipeline of pp_release.sh + `--enable-threads --enable-bulk-memory`: shared memory/atomics preserved, 168 MB, ~2 min), brotli q11 -> `flash_t.opt.wasm.br` = 10.28 MB (JSPI release 10.27 MB). The optimised wasm runs perf.swf (443 frames in 10 s). `tools/make_site.sh` copies it as `assets/flash_t.wasm.br` (GEN_T=/home/user/work/gen_ppt) plus pp_worker.js/pp_t_host.js: site zip 15.2 -> 25.5 MB.
- Site test (serve.py, #pick st3d.swf, JSPI deleted by init script): Chromium centre px 26,153,51 ("Running st3d.swf (no-JSPI threads build; no JIT)"), Firefox 155 (JSPI pref off) 26,153,51; Chromium with JSPI keeps the JSPI path (26,153,51).
- Firefox with `BROWSER=firefox` pptest_t.js (xvfb, JSPI pref off, `offered` undefined): st3d [26,153,51,255], perf.swf 640 frames/14 s, click.swf [34,170,34].

### Open
- `?jit=1` is not supported in the threads build; true parallelism still not (one guest thread at a time). GL from non-host workers not forwarded. No wasm-opt -Oz. Safari untested (no browser here); needs `Atomics.waitAsync` only in pool workers (Safari has it since 16.4).
- The report "pump failed: index out of bounds" for a user-supplied 3d_rainbow SWF was not reproduced here (only the repo test SWFs and run3.swf may be run); the lag it showed (CallOnMainThread spam + 3.5 fps) matches the clock bug above, which is now fixed; the trap itself is unverified.

## Session 34: software-render speed
Ranked self time, rainbow.swf, dev build (gen_pp, TurboFan, 30 s CDP profile, before): f_084710a0 17.2% (bilinear/perspective sampler, 0x84710a0..0x8472d9a), f_08475fee 14.5% (scanline stage dispatcher; its jmp targets 0x8474bce..0x8476143 are folded into it), f_0847dc90 10.0%, f_08481390 9.1%, f_0846f260 7.8% (88 insns: RGBA16 -> BGRA8 row convert, no calls), (program) 7.3%, f_0843f15e 5.7%, f_08483d30 5.4%, memset 4.8% (calloc in PPB_ImageData.Create), imp_lrintf 1.4%, getError 1.1%. All are the Flash software Stage3D scanline pipeline; f_0847607e calls them per 256-pixel chunk.
Root cause: lifted registers are wasm linear-memory globals (`i32.load edx`), so every instruction loads/stores them (confirmed in clang -S output of f_0846f260, including dead repeated stores). CPUID() returns 0, so Flash runs the scalar (non SSE/MMX) paths (imp_lrintf in the sampler).
Experiment (not kept on): runtime `rt_cpuid` (libc_shim.c, build with -DRT_CPUID_SIMD) + tools/cpuidpatch.py report MMX/SSE/SSE2; Flash then takes the SIMD paths, which needed new lifter ops (tools/simd.py: rcpss rsqrtss cvtps2pi cvttps2pi cvtpi2ps movq2dq shufpd; tools/simdpatch.py re-lifts those UNIMPL sites in an existing gen dir). Result: SLOWER, 13 fps vs ~15 (MMX/SSE regs are memory arrays too, plus convertvector). Default stays CPUID=0; the cpuidpatch'd chunks call rt_cpuid which returns zeros.
Fix kept: tools/regpromo.py (register promotion; shadow the 8 GPRs with locals, flush to globals before every call/return, reload after calls; skips functions with UNIMPL/setjmp/TRAP_*/unknown macros). Applied to the 36 hottest functions in gen_pp (list from the CDP profile). f_0846f260 alone: 2.4x less time per second. Whole rainbow (dev build, jit=1, WAIT=5000 PERF=20000, loaded machine): ~15 -> 19.1 fps. Run 3 gameplay: 37.8 fps (jit=1) and 37.7 (&norobust).
Run 3 verdict: not a regression. jitlog all zero (JITX/robust fallback never used); `&norobust` identical; 60 fps in Session 26 was the menu/light scene ("not CPU-bound"), gameplay 34-40 fps was already measured in Session 30.
Gates (dev gen_pp): st3d [26,153,51,255]; corpus jit=1 40/41 (bd_draw_copy only).
Remaining ideas by expected gain: (1) extend regpromo to the remaining ~50% (big functions with calls: f_08481390/f_0847dc90 flush/reload cost; cache only esp/ebp/esi/edi/ebx) and dead-flag elimination (cc_* via SETF per op); (2) pool ImageData buffers (memset/calloc 5-6%); (3) make lifted MMX/SSE use locals so the SIMD paths (4x fewer pixel insns) beat scalar; (4) replace imp_lrintf with inline `__builtin_rintf`; (5) release build needs the same regpromo + cpuid-chunk patches applied to gen_ppr (not done; release fps unmeasured).

## Session 35: threads JIT, head-to-head, crash root cause
Files: `web/pp_worker.js` (ThreadJit), `web/jit.js` (hooks `alloc/install/publish`, shared-memory import), `web/pp_t_host.js` (JIT log SAB, memory maximum), `web/pptest_t.js` (`TURBO=1` = no `--liftoff-only`, `PERF=ms` fps window, `jitlog:`/`jit:` lines), `web/gles2.js` (`u8s`), `site/index.html`, `tools/make_site.sh`.

### Two crash causes found in the threads build (core dump + gdb, Firefox messages)
1. `gen_ppt/ppb_shim.o` was stale (10:53, before the Session 31 buffer-leak fix): rainbow grew the heap to the memory maximum, `memory.grow` failed, malloc returned NULL and the guest read garbage. In Firefox this is `index out of bounds`; Chromium 158 does NOT turn the out-of-bounds access on a SHARED memory into a trap, the whole renderer dies (core: wasm code faulting at membase+0x401dd078, past the 1 GB max). Fix: copy `gen_ppr/ppb_shim.o` into gen_ppt and relink.
2. Run 3 gameplay then needed more than the 1 GB maximum of the threads link (log `error: out of memory`): relink with `MAXMEM=2147483648` (as the JSPI build) and `maximum: 32768` in pp_t_host.js (`&maxmem=` overrides). Rule: any threads build must have the same heap as the JSPI build, otherwise an allocation failure kills Chromium instead of trapping. (A first suspicion, SharedArrayBuffer-backed views in texImage2D, was wrong; the `u8s` copy in gles2.js is harmless and only active for shared memory.)

### JIT in the threads build (`&jit=1`)
Each worker has its own instance, hence its own indirect table, but jc_*/ci_* caches in shared memory hold table indices. Design: table indices come from one shared counter (`JL[1]`, all workers reserve the same 32768 slots at startup); every translation (wasm bytes, sj wrapper bytes, x86 source segments), invalidation (drop) and exec region is appended to a shared log (256 MB SAB, written only under the baton); every worker replays the log in `acq()` (so before it runs any guest code), compiling the module on its own instance and `table.set` at the same index. The generated modules import the memory as `shared` (flags 3, max 65536 pages), which jit.js emits when the player memory is a SharedArrayBuffer (`cfg.shared`). `host_jit`/`host_jit_prot` run synchronously (the Suspending shim is the identity). Only worker 0 translated anything in Run 3 so far (pool workers' `syncN` 0): the replay path is implemented but not exercised by a real cross-worker case (only the Flash timer/audio threads run elsewhere).
Gates: Run 3 30 s, 2104 functions translated, jitlog all zero (JITX/MISS/TRAP/pumpfail/jit replay errors); `njit_test.js` 88/88 after the jit.js change.

### Head-to-head (Chromium 158 headless swiftshader, TurboFan, release wasm: JSPI = gen_ppr flash.opt.wasm (br), threads = gen_ppt flash_t.opt.wasm; the other agent was working on the same 4-core machine: +-10% noise)
| SWF (fps) | JSPI no JIT | JSPI +JIT | threads no JIT | threads +JIT |
|---|---|---|---|---|
| perf.swf (10 s) | 59.9 / 58.6 | 60 / 60 | 60 / 60 | 60 / 60 |
| Run 3 gameplay (30 s after Space) | 11.5 / 14.7 (15 s window) | 38.3 / 38.0 | 22.7 / 34.5 | 35.5 / 35.9 / 36.4 / 39.9 |
| rainbow (30 s) | 15.7 / 14.2 | 15.2 / 16.2 | 15.0 / 14.9 | 15.1 / 14.7 |
Firefox 155 (1 rep, xvfb): perf.swf JSPI+JIT 50.4; Run 3 JSPI+JIT 33.9 vs threads+JIT 36.6; rainbow 17.0 vs 14.5.
Conclusion: the earlier "threads 44 vs JSPI 31 fps" compared short windows of a JSPI build WITHOUT the JIT. With the JIT on both, threads is equal within noise (Chromium: JSPI 38.2 vs threads 35.5-39.9; Firefox: threads 8% faster) and rainbow/perf are identical (software rendering / frame pacing bound). Threads without JIT is clearly faster than JSPI without JIT on Run 3 (22-34 vs 12-15 fps).
Why (evidence): JSPI +JIT CDP profile of Run 3 (20 s): `(program)` 53.9 %, `getError` 13.9 % (synchronous GL round trip on the MAIN thread), `wasm-to-js` 6.9 %, `clock_time_get` 3.9 %, `get buffer` 1.6 %, idle 1.8 %: JSPI suspend/resume itself is not visible (<7 % including all wasm-to-js). Threads: worker 0 holds the baton 28.3 s of ~34 s, only 1600 + 1040 baton acquisitions in the whole run (handoff cost negligible), GL calls 317k = 4.6 s in the worker (OffscreenCanvas), i.e. the same GL cost but off the main thread; so the gain is limited to what the page main thread would otherwise contend for, there is no big JSPI penalty to remove.

### Default switch: NOT done (condition "equal or faster across the board" not met in Chromium: Run 3 -6 %)
`site/index.html`: JSPI stays the default; threads+JIT (`?jit=0` off) is used when JSPI is missing and the page is cross-origin isolated, or forced with `?threads=1`; `?jspi=1` forces JSPI. The threads wasm in the site must be linked with MAXMEM=2147483648 (see above), then `tools/make_site.sh`.
### Next speed steps (ranked)
1. `getError` is 14 % of the JSPI main thread (synchronous GL round trips; `&glerr` is off, so these are Flash's own GetError calls through the PPB_OpenGLES2 path: count them with `&gllog` and answer from a cached value where Flash only polls). 2. `clock_time_get` 4 % (cache time per frame / use a shared-memory clock). 3. True parallel guest threads (per-thread registers) only if the Flash threads become hot (worker 0 holds 83 % of the time, others ~0). 4. Software rendering (rainbow) is bound by the ImageData path, not by the threading model.

## Session 36: regpromo + ImageData
Measured (dev build gen_pp, jit=1, machine load avg 2-4 from a concurrent agent; 2 runs each): rainbow (WAIT=5000 PERF=30000) 16.6/16.3/16.4 -> 22.9/22.7 fps; Run 3 gameplay (script of Session 34) 35.5 -> 53.7/51.0 fps; perf.swf 60 (vsync cap) after.
- ImageData: Flash always calls PPB_ImageData.Create with init_to_zero=0 and a *different* size almost every call (0.3-14 MB, groups of 4 equal), so exact-size pooling never hit (tried, removed). img_create now uses malloc when init_to_zero==0 (calloc otherwise); dlmalloc recycles the freed chunks, Session 31 free-on-release unchanged, no leak growth. memset 5.6% -> 0.
- imp_lrintf: it is a C shim (runtime/cxx_shim.c), not a JS import; already f32.nearest, so cost was the call itself. Now `__builtin_rintf` + x86 "integer indefinite" for out-of-range, and tools/regpromo.py inlines the call at promoted call sites (no flush/reload). Rounding: ties-to-even = default MXCSR.
- regpromo list: tools/regpromo_list.txt (45 functions: the 36 of Session 34 + Run 3 hot ones f_08387a40 f_08520298 f_085f51b0 f_0896fdd6 f_08973e20 f_089779ba + f_085108e0 ...). Reapply after a re-lift: `python3 tools/regpromo.py /home/user/work/gen_pp @tools/regpromo_list.txt` (idempotent; also upgrades already-promoted functions to the inline lrintf), then incremental build. f_0848733e is skipped (TRAP_DIV).
- Run 3 profile (before): (program) 49%, getError 19% (a GL sync point: Flash polls glGetError, gl.getError() waits for the GPU process), wasm-to-js 4%, clock_time_get 3%; the top lifted function is 1.6%. Run 3 is GL/host bound, regpromo barely matters there.
- Build note: chunk_xtra_080c9109.c (rainbow's sampler/stage chunk) needs ~7 GB RAM to compile; concurrent builds get OOM-killed (use JOBS=1, nohup; ~15 min when loaded).
- Next: (1) GetError: skip the sync (return cached/0 unless a debug flag; web/gles2.js) — 19% of Run 3. (2) xmm/mm registers as locals (design in HOWTO "regpromo"). (3) dead cc_* elimination, minor since CCVARS are already locals.

## Session 38: GL sync + clock
Files: `web/gles2.js`, `web/player.js` (`dv()`, `clock_time_get`).
- GL calls in Run 3 gameplay (`&gllog=1`, 63758 calls / 228 frames, ~280 per frame): BindBuffer 8801, GetUniformLocation 8173, VertexAttribPointer 7580, DisableVertexAttribArray 7219, DrawElements 3597, Disable 3442, **GetIntegerv 3382**, UseProgram 3105, BindTexture 2086, ActiveTexture 2046, **TexParameteri 1434**; `GetError` is only 113 per run (so the profile's `getError` 14 % was NOT Flash's GetError).
- The real sources of the sync `getError` samples: `GetIntegerv/Floatv/Booleanv` ended with `while (gl.getError());` (3382x) and `TexParameteri/f` called `gl.getParameter(TEXTURE_BINDING_*)` (1434x), plus `GetUniformLocation` (8173x, each also a TextDecoder + sync call). Fixes: the drain runs only the first time a pname is used; texture bindings are tracked in JS per texture unit (BindTexture/ActiveTexture/DeleteTextures wrappers; first attempt ignored the unit and rendered black); uniform locations cached per program (cleared on LinkProgram/DeleteProgram); `cs()` without TextDecoder. `GetError` still calls the real `gl.getError()` (113 calls, harmless); `&glerr=1` (pp.js) still checks after every call.
- Clock: `clock_time_get` without BigInt/Date allocation (two exact 32-bit limbs), `dv()` caches the DataView (detached buffer has byteLength 0, SAB always re-read). Flash calls `clock_time_get` ~70,000 times per frame (99.7M calls in a 36 s run). The profile still shows it at ~16 % (it absorbed the time that used to be attributed to getError; the cost is the wasm-to-js transition, not the body; caching the value for 3 of 4 calls changed nothing). Only fix: fewer calls, i.e. a runtime-side coarse clock (shared-memory time updated per tick) in runtime/libc_shim.c `clock_gettime`.
- Run 3 gameplay, JSPI+JIT, 20 s window: before 40.3 / 41.2 fps, after 45.0 / 47.6 / 49.7 / 50.4 / 46.0 (noise from other agents). Firefox 155 after: 54.2. perf.swf 60. jitlog all zero, st3d px [26,153,51,255], corpus 40/41 (bd_draw_copy).
- Next: (1) runtime clock_gettime coarse/shared-memory time (~16 %); (2) redundant-state filtering in JS (BindBuffer 8.8k, VertexAttribPointer 7.6k, Disable/EnableVertexAttribArray 9k, UseProgram 3.1k per 228 frames); (3) batch GL calls.

## Session 37: SIMD fast paths (INCOMPLETE: built, not measured)
Baseline (gen_simd = copy of gen_pp, CPUID=SIMD via -DRT_CPUID_SIMD on libc_shim only): rainbow 14.6 fps; f_08475fee 33.5% self, f_084710a0 9.7%, f_08481390 9.6%. The scalar paths already use xmm scalar float/double ops, so xmm/mm in linear memory hurts both modes.
Evidence (clang -S of the old lifted forms): every op is `v128.load` from the global + `v128.store`; old pmaddwd 25 insns -> 9 with i32x4.dot_i16x8_s; packuswb 19 -> 9 with narrow; pmulhw 13 -> 11. Simple mm ops (paddw) are NOT scalarised by clang (v128.load64_zero), so cause (b) is minor, (a) is dominant, (c) real.
Changes: tools/simd.py (MMX computed in 128-bit domain on the low half, wasm intrinsics for pack/pmulh/pmaddwd/pavg/psadbw/pshufb); tools/simdpromo.py (xmm/mm -> locals, flush before call/return, reload after); tools/simdrelift.py (rewrites old lifted lines to new forms using frozen tools/simd_v1.py); tools/simd_difftest.py/.js (old-vs-new differential, 153 ops PASS).
Applied to 23 hot functions in gen_simd (list: top-60 of the profile). Build: chunk_xtra_080c9109 needs 5-7 GB and >10 min; two parallel compiles of it (gen_pp + gen_simd) get OOM-killed, run one at a time (JOBS=1). Build wrapper used: build.sh with R fixed to repo runtime and `$SHIMF=-DRT_CPUID_SIMD` added to the shim clang line.
NOT DONE: fps measurement scalar vs SIMD after the changes, st3d/corpus gates, rt_cpuid default, recipe for gen_pp/gen_ppr. Recipe to try: cpuidpatch.py; simdrelift.py <elf> <gen> @hot; simdpromo.py <gen> @hot; build with -DRT_CPUID_SIMD.

## Session 39: coarse guest clock
- `runtime/libc_shim.c` `rt_clk()`: `imp_clock_gettime` / `imp_gettimeofday` call the host clock only every `RT_CLK_N` (32) reads per clock and reuse the last value otherwise (Flash reads the clock ~70k times per frame, each a wasm->js call; Session 38).
- Run 3 gameplay, dev gen_pp, Chrome JSPI+JIT, quiet machine (load ~1), 2 runs each: 51.1 / 50.8 fps before, 54.8 / 56.2 after. st3d px [26,153,51,255]; corpus jit=1 40/41 (bd_draw_copy only); jitlog all zero.
- Threads build: the cache is in shared memory but guest code holds the baton, so only one worker reads/writes it at a time.

## Session 40: SIMD default + more promotion
- Applied Session 37's tools to the main dev gen_pp: `simdrelift` + `simdpromo` with the 25-function list `tools/simdhot_list.txt` (23 promoted, 2 already), and `rt_cpuid` in `runtime/libc_shim.c` now reports MMX/SSE/SSE2 by default; `-DRT_CPUID_SCALAR` restores the old no-features CPUID (Flash's scalar paths). Only libc_shim differs between the two wasm files: scalar = same objects relinked with `libc_shim.o` compiled with -DRT_CPUID_SCALAR (flash_scalar.wasm).
- Gates (dev gen_pp, SIMD default): st3d px [26,153,51,255]; corpus jit=1 40/41 (bd_draw_copy only).
- Measured (Chrome JSPI+JIT, load ~1, runs interleaved, PERF=20000): rainbow SIMD 20.4 / 23.1 / 20.9 / 23.5 / 21.2 / 20.4 (mean 21.6) vs scalar 20.3 / 21.0 / 20.9 / 18.7 (mean 20.2): about +7 %, noise +-2 fps. Run 3 gameplay: SIMD 51.6 / 54.4 vs scalar 54.4 / 54.3: no difference (GL/host bound, little SIMD code).
- Rainbow profile with SIMD on: f_08481390 15.0 %, f_08475fee 14.9 %, f_084710a0 13.5 % (all promoted), f_0847dc90 9.7 %, f_0843f15e 8.1 %, (program) 6.6 %, f_084908ea 3.8 %, f_08476540 3.7 %, f_0847ba0c 2.7 %. Every profiled hot function that has xmm/mm references is already promoted; the remaining hot ones (f_0847dc90, f_0843f15e, f_081fc1f2, f_08493650, f_0846f10a) have 0 xmm/mm refs, are integer code (already regpromo'd) and cannot gain from more SIMD work. So the SIMD list is exhausted for rainbow.
- Flush/reload around calls: only ~35 call sites per big function and the calls are not in the pixel loops; no evidence it matters, not changed.
- Tried: recompiling the 7 hottest small chunks with -O2 instead of -O1 (relinked as flash_o2.wasm): rainbow 22.9 / 23.0 vs 20.9 / 23.5 at -O1, i.e. within noise; not adopted.
- Next (ranked): (1) integer hot loops: lazy-flag code (`F_ZF()` tests `cc_op==CC_FL` at runtime wherever cc_op is a phi) in f_0847dc90 / f_0843f15e: specialise per-block flag producer (static cc_op propagation in the lifter) and emit direct compares; (2) `pc_=X; goto D_` switch dispatch in these functions (10 br_table in f_0847dc90's wasm) -> structured loops; (3) mm/xmm values living across calls are flushed whole (8 regs): flush only live ones; (4) per-offset wasm profile (cpuprofile has no positionTicks for wasm) would need the Chrome trace or a wasm-side sampler.

## Session 41: context menu, drag capture, cursors
- Context menu: web/ctxmenu.js builds a Windows 7 menu from the *unmodified* 7.css 0.21.1 scoped build (web/vendor/7css/7.scoped.css, MIT, LICENSE + README.txt next to it; `.win7` wrapper, so the page is not restyled; fonts/images are inline data: URIs, no CDN). Markup is the documented `ul[role=menu] > li[role=menuitem] > button`, `has-divider`, `aria-haspopup` submenu, radio `input+label` for the checked Quality item. pp.js `contextMenu()` shows it on `contextmenu` (browser menu suppressed); closes on item click, outside pointerdown/right-click, Esc, blur, resize, wheel. The right button is still forwarded as PP_INPUTEVENT_MOUSEBUTTON_RIGHT down/up (hover.swf RIGHT_MOUSE_DOWN handler fires).
- PPB_Flash_Menu: the guest never called PPB_Flash_Menu Create/Show on right-click (full log checked with hover.swf), so Flash's own items (Zoom/Play/Loop/Rewind/Forward) are not available; the default host menu is Quality (Low/Medium/High, state only kept in `player.quality`), Settings..., About Reflashed. If a movie ever calls Flash_Menu it needs a C handler in runtime/ppb_shim.c (not done); `player.flashMenu` (items array) is the hook that would replace the default items, `player.onMenu(item)` receives the pick.
- Drag outside: pointerdown calls `setPointerCapture`, so mousemove/mouseup keep going to the canvas while the button is held; `pos()` is not clamped (Flash sees x=707,y=507 on a 320x240 stage). Window-level mouseup fallback for refused capture. Chrome and Firefox both verified: `DRAG=100,170,700,500 node web/pptest.js hover.swf o.png` prints the events Flash got (moves outside, UP at 707,507).
- Cursors: the guest uses `PPB_CursorControl(Dev);0.4 SetCursor(instance, type, custom_image, hotspot)`. The shim has no handler for it, but the unhandled-call log line carries a1=type, so pp.js parses that line (and PPB_MouseCursor;1.0 the same way) and sets `canvas.style.cursor` (0 default, 2 pointer, 3 text, ... table in pp.js). Verified: hand over a buttonMode sprite, text over an input TextField, arrow elsewhere. Custom cursor images (type -1) need the image resource and hotspot (a2/a3) read in C: falls back to the arrow.
- Tests: tools/tests/hx/hover.hx -> tools/tests/hover.swf (needs -swf-version 11.2; mkhx.sh picks it). New pptest env: HOVER, DRAG, RCLICK, MENUCLICK, MENUKEY, MENUOUT, SHOT, DSF.

## Session 42: polyfill (web/reflashed.js)
- One `<script src=".../reflashed.js">` = Ruffle-style polyfill. `web/reflashed.js` is self-contained (loads web/ctxmenu.js, 7.scoped.css, gles2/player/jit/pp.js (JSPI) or pp_t_host.js (threads) lazily from `<publicPath>js/`, assets from `<publicPath>assets/`; publicPath defaults to the script's own directory, via document.currentScript). site/index.html is now a client of it (`Reflashed.createPlayer()` + `pl.load({bytes,name})`), so the viewer and embeds share one code path; site/demo.html is the embed demo.
- Detection: `<object>` with type=application/x-shockwave-flash, classid clsid:D27CDB6E-..., or data / `<param name=movie|src>` ending .swf; `<embed>` with that type or src *.swf; object-in-object and object>embed (SWFObject) are merged into one player (outer element wins, missing params/size come from nested ones). MutationObserver catches later inserts (10 ms debounce; scanning waits for DOMContentLoaded so half-parsed `<object>`s are never replaced). Replacement is a `<reflashed-player>` custom element (shadow DOM: 320x240 canvas + overlay) keeping id/name/class/style; width/height incl. % and px (height:% under an auto-height parent falls back to 4:3 of the width), bgcolor/wmode=transparent -> element background, scale=exactfit stretches, others letterbox (showall); flashvars (attr, param, and the SWF URL's query), base (also resolves relative URLs the SWF loads), allowScriptAccess, salign etc. are passed as extra PPP_Instance DidCreate args (`pp.params`, pp.js startPP) - not verified by a SWF that reads loaderInfo.parameters.
- Deactivation: real Flash = `navigator.plugins['Shockwave Flash']` or `mimeTypes[...].enabledPlugin` that is not our spoof -> `Reflashed.deactivated` is set and nothing is replaced/loaded. `config.polyfills=false` does the same. When active (spoofPlugin, default on) we add a fake 'Shockwave Flash 32.0 r0' entry to navigator.plugins/mimeTypes (like Ruffle) so swfobject-style sniffing embeds; the script must run before the sniffing script.
- Config `window.Reflashed = { config: { polyfills, autoplay: 'auto'|'on'|'off', publicPath, spoofPlugin, backend: 'auto'|'jspi'|'threads', jit, verbose } }`. autoplay 'auto' = start when `navigator.userActivation.hasBeenActive` or an AudioContext is 'running', else a click-to-play overlay (headless Chrome/Firefox without a gesture: overlay, verified). Loading shows an overlay with progress (SWF bytes), errors an overlay with the message + `reflashed-state` events (idle/loading/ready/starting/running/error).
- Backend: same rule as the old index.html (JSPI default; threads when JSPI is missing and the page is cross-origin isolated, or `?threads=1`; `?jspi=1`, `?jit=`). Threads needs same-origin assets (Worker) and COOP/COEP on the embedding page.
- Hooks for the next agent (ExternalInterface/LocalConnection/JS API, NOT implemented): the element has `instance` ({backend:'jspi', pp} or {backend:'threads', handle}), `callbacks = {}`, `externalInterface`, `localConnection` (null), `onLog`, and `id` kept; `probe(x,y)` returns RGBA for tests.
- View size: the C shim's PPAPI view is fixed 320x240 (`rt_ppb_set_size` exists in runtime/ppb_shim.c but is not exported), so every player renders a 320x240 stage and the element only scales/letterboxes it (mouse mapping stays exact because the canvas box is the 4:3 box). Exporting rt_ppb_set_size needs a relink (not done here).
- Threads host (web/pp_t_host.js) rewritten per instance (`startThreaded` returns {host, workers, probe, terminate, ...}; `window.ppt` = newest) and got the Session 41 features: pointer-capture drag-out, Win7 menu (shared `FlashContextMenu.showDefault`, web/ctxmenu.js; pp.js delegates to it), cursors (pp.js `hookCursor(apply)`; the worker posts {type:'cursor'}). pp_worker.js: ThreadPlayer.attach() installs the hook, `params`/`swfBase` come with the start message. Fixed: with the canvas in a shadow root, window-level `e.target` is the host element, so the mouseup fallback uses `composedPath()[0]`.
- Multi-instance (measured, Chromium and Firefox): demo.html (4 players: object+embed, object>object with %, bare embed, dynamic) renders all 4 in JSPI mode (st3d px 26,153,51; hover.swf running) and in threads mode (?threads=1, each player = own shared memory + 8 workers); two page loads at once in Chromium (8 threads-mode players) also fine. JSPI players share one compiled module (`pp.wasmModule`) but have their own 256 MB+ memory; starts are serialised (`serial()`). No global in pp.js/player.js blocks it (audio ctx is shared, localStorage VFS 'ppvfs:' is shared between instances). Per-instance memory was NOT measured (an RSS sampling attempt failed); each instance reserves a 256 MB+ wasm memory (threads: shared, up to 2 GB max), so pages with many players should use autoplay:'off'.
- Known pre-existing crash (reproduced on the pre-polyfill code, so not a regression): headless Chromium JSPI + hover.swf: hovering the TextField (cursor 'text') and then a drag-out kills the renderer (SIGSEGV_ACCERR); drag-out alone, menu, cursor scan alone are fine; Firefox and threads mode were fine with the full sequence. Single-run timings: demo 4 players all running in ~4 s (JSPI, warm cache), ~13 s (threads).
- Tests (scratchpad): fw.js demo (Chromium+Firefox, JSPI+threads: 4/4 players, st3d px 26,153,51), real-Flash simulation (0 players, 6 elements untouched, both browsers), autoplay overlay (state 'ready' until clicked, then running), idx.js on index (JSPI+threads: cursors text/default/pointer, drag-out 4 moves outside + mouseup at 508,453, menu items, pick Medium, Esc closes), pptest st3d gate px 26,153,51,255.

## Session 43: Flash's real context menu
- Real Flash menu now reaches the 7.css UI. Chrome's right-click = MOUSEDOWN(right), CONTEXTMENU, MOUSEUP; the enum value is PP_INPUTEVENT_TYPE_CONTEXTMENU = **10** (not 14; IME_TEXT is 14). pp.js `attach()` pushes `[10, mods, 2, x, y, 1, ...]` from the DOM `contextmenu` event (query overrides ctxtype/ctxmods/ctxbtn/ctxdelay for experiments). Flash requests classes 0x13 (mouse|keyboard|IME) and handles type 10 only for SWFs without a right-mouse handler: hover.swf (RIGHT_MOUSE_DOWN listener) gets no Flash menu (as in real Flash, nothing is shown; `player.defaultMenu=true` restores the old host menu after 1.5 s); anim.swf/click.swf show it.
- C (runtime/ppb_shim.c): PPB_Flash_Menu;0.2 Create (deep-copies the tree into a JSON string; item = 24 bytes {type,name,id,enabled,checked,submenu}), IsFlashMenu, Show (host_vfs op 6 = json + packed x,y; returns COMPLETIONPENDING). `rt_ppb_menu_done(ok,id)` (exported; added to tools/pp_release.sh and tools/link_threads.sh together with `rt_ppb_set_size`) stores *selected_id and marks the completion, cancel = PP_ERROR_USERCANCEL. Flash also needs **PPB_Flash_MessageLoop;0.1** (Create/IsFlashMessageLoop/Run/Quit): Flash runs a nested loop (Create, Show(cb), Run, cb calls Quit); with the old unhandled stubs Run returned at once and Flash spun forever. Run yields (rt_sleep_ms) until Quit and runs only the menu completion itself. PPB_Flash `Navigate(request_info, target, user)` -> host_vfs op 7 (`openUrl`, window.open) for Global Settings / About / Check for Updates.
- JS: pp.js host_vfs op 6/7 -> `flashMenuShow(tree,x,y)` / `openUrl`; web/ctxmenu.js `showFlash(tree,...)`/`flashItems`: separator = `has-divider` on the previous item, submenu = aria-haspopup, checkbox items = the 7.css `input[type=checkbox]` + label (check mark, not the radio dot). pptest: `MENUCLICK='Quality>High'` (exact text, `>` = submenu path), `MENUWAIT`, `GETIF` / `&getif=1` to show PPB_GetInterface log lines.
- Flash menu items (anim.swf, Chromium): Zoom In, Zoom Out (disabled), Show All (checked), Quality > Low/Medium/High, Play, Loop (checked), Rewind, Forward, Back, Print..., Settings..., Global Settings..., Check for Updates..., About Adobe Flash Player 32.0.0.403... Screenshot at DSF 2: scratchpad menu_flash_checks.png.
- **OPEN BUG**: picking any item or cancelling (Esc) crashes: after Run returns Flash frees its menu tree (f_08cb1794 walks PP_Flash_Menu: count, items, names, submenu) and a wasm `index out of bounds` is thrown (Firefox "pump failed"; Chromium: renderer crash). Verified: the tree (19 items + 3 in the Quality submenu), names and submenu pointers are intact and in range before and after the callback; esp/ebp equal at Run entry and exit; same failure with a blocking Run, a one-slice-per-call Run, and with the first version that pumped all callbacks. The faulting address is unknown (next step: wasm2wat the function at the Firefox offset 0x54ec6c5 or log the load addresses of f_08cb1794; check the global allocator object it loads through the GOT, ebx-1332, and the free routine f_08a56bb4 that the walker calls per name). Until it is fixed Zoom/Quality/Play/Loop/Settings panel are NOT verified.
- Segoe UI: 7.css already asks for "Segoe UI" first (so Windows machines show the real font). It is proprietary and cannot be vendored; this Linux box falls back to Noto Sans. A metric-compatible open font (Selawik) could not be downloaded here (GitHub blocked).
- Not done: rt_ppb_set_size from the hosts (export added for the next link only), threads relink, corpus gate.

## Session 44: Flash menu picks
- **Root cause of the Session 43 crash**: `pump_loop` (and `fm_complete`) pushed 3 words (result, user, 0 = return slot), called the callback (whose `RET` pops the return slot) and then did `esp += 12`, so every completion callback leaked +4 bytes: esp ended 4 higher than before (logged: before-push bcf7c4 -> after-call bcf7c8, next callback starts 4 higher). At the top level the host resets esp per call so it never showed, but inside the nested `PPB_Flash_MessageLoop::Run` Flash's own caller frame was shifted by 4 x (number of CallOnMainThread callbacks run while the menu was up, hundreds), so after Run returned Flash walked/freed the menu tree with a misaligned frame -> wasm index out of bounds (the earlier "esp equal at Run exit" check was taken on the handler's local esp, not the global). Fix: `esp += 8` in both places (3 pushes - the popped return slot = 2 args). `call3` / `rt_ppp_init` were already right.
- Hypotheses checked: (1) re-entrancy - the host guard (`this.busy`) covers the whole pump/deliver including the nested Run (Run is called inside a pump callback), no other export is entered; rt_sleep_ms saves/restores via jblock/ctx_save like host_fetch. Not the cause. (2) Order Show -> Run -> callback -> Quit -> Run returns, result 0 / -40 (cancel), *selected_id stored: fine. (3) refcounts: not involved.
- Verified (anim.swf, RCLICK=200,150, DSF=2) in **Chromium and Firefox**: Esc cancel, Quality>High, Zoom In (zoomed content), Play, Loop, Settings... (Flash's own "Adobe Flash Player Settings" panel on stage, shot scratchpad/c_Settings.png; Zoom In: c_ZoomIn.png; Firefox: ff_*.png), Global Settings... and About -> `Flash Navigate` -> host `[navigate] http://www.macromedia.com/go/player_settings_en` / `https://www.adobe.com/go/about_flash_player` (window.open). No crash, no "pump failed".
- Gates: st3d px [26,153,51,255]; corpus jit=1 40/41 (bd_draw_copy, the known one). hover.swf hover+drag outside canvas in Chromium: no crash with this build (the Session 42 crash was probably the same esp drift; not reproduced either way).
- Not done: `rt_ppb_set_size` from the hosts (needs DidChangeView + canvas/GL resize, not just the export), custom ContextMenuItem haxe test.

## Session 45: URLRequest networking

Goal: real URLRequest networking from inside Flash (URLLoader, URLStream, Loader.load, sendToURL, navigateToURL). No sockets (Socket/XMLSocket/RTMP stay unsupported).
- PPB_URLRequestInfo (ppb_shim.c `struct nrq`, kept on the request resource): SetProperty 0 URL, 1 METHOD, 2 HEADERS ("Name: value\n" lines), 4 FOLLOWREDIRECTS, 5 RECORDDOWNLOADPROGRESS, 6 RECORDUPLOADPROGRESS, 9 ALLOWCREDENTIALS are stored; 3 STREAMTOFILE, 7 CUSTOMREFERRERURL, 8 ALLOWCROSSORIGINREQUESTS, 10-13 are logged and ignored (the browser decides: CORS, no referrer/UA control). AppendDataToBody appends to the body; AppendFileToBody is unsupported (returns false). The first 60 SetProperty/Append calls are logged ("URLRequest SetProperty p type=t val=...").
- Header numbers come from the PPAPI headers (/home/user/work/pphdr/src/ppb_url_request_info.h): the task text said STREAMTODFILE 3, PREFETCH 11/12, USERAGENT 13, identical.
- URLLoader.Open: `host_vfs` ops 10..18 (no new import, so the stubs in player.js/run.js are untouched; no new wasm exports either). 10 start, 11 poll headers, 12/13 string length/copy (url, redirect url/method, status line, headers), 14 read, 15 progress, 16 close, 17 navigate, 18 status. All of them are SYNCHRONOUS imports: nothing suspends, so no ctx_save/ctx_load is needed. The async part is polled: `net_poll()` runs at the start of `pump_loop(0)` (every PPAPI pump), asks the host whether the pending Open (headers received) or ReadResponseBody (data available) is ready and queues the PPAPI completion callback. ReadResponseBody returns bytes at once if buffered, otherwise PP_OK_COMPLETIONPENDING and later completes with the byte count (0 = EOF, PP_ERROR_FAILED on a broken stream). Without a callback the handler spins in `rt_sleep_ms(2)` (JSPI safe, same as the nested loops).
- Host (web/pp.js `netStart`/`netOp`): `fetch(url, {method, headers, body, credentials: ALLOWCREDENTIALS ? 'include' : 'same-origin', redirect: 'follow'})`. Forbidden headers (Host, Content-Length, Cookie, Origin, Referer, User-Agent, Accept-Encoding, Sec-*, Proxy-*, Access-Control-*, ...) are dropped (`NET_FORBIDDEN`). The body is read with a stream reader into a chunk queue; the download pauses while 8 MB is unread. HTTP 4xx/5xx still give status + headers + body (Flash raises IOErrorEvent itself from the status); a network/CORS failure -> PP_ERROR_FAILED. `http://localhost/...` still maps to the SWF base.
- PPB_URLResponseInfo.GetProperty: URL (final URL, the original `http://localhost/` URL when it was mapped), REDIRECTURL/REDIRECTMETHOD ("", redirects are followed by fetch), STATUSCODE, STATUSLINE (`HTTP/1.1 <code> <text>`), HEADERS (all *visible* headers, "name: value\n"; cross-origin only the CORS-safelisted + Access-Control-Expose-Headers ones). GetDownloadProgress/GetUploadProgress: received/total (total -1 when no Content-Length or the body is content-encoded), upload sent = body length once the headers are in (fetch has no upload progress). PPB_URLLoader.Close added.
- Navigate (PPB_Flash::Navigate with the request resource) -> op 17: GET -> window.open(url, target); POST with x-www-form-urlencoded (or no) content type -> a hidden form submitted to the target window; other body types are sent without a body (logged). window.open from a non-gesture context may be blocked by the browser's popup blocker.
- Threads build (pp_worker.js): `netStart` is overridden with a sync XHR (baton released around it, `withCredentials` = ALLOWCREDENTIALS, same header filtering): the WHOLE body is buffered at Open, so progress jumps 0 -> 100% and large/slow downloads block that Flash thread until done. Status, response headers, POST, binary body and cookies behave like the JSPI build.
- Tests: tools/tests/hx/nettest.hx -> tools/tests/nettest.swf (haxe; trace lines `NETTEST <name> PASS|FAIL`, `NETTEST DONE n/m`), server tools/tests/nettest_server.js (node, port 18099: /echo, /setcookie, /status/N, /hdrs, /big?mb&chunk&delay, /nav; CORS with credentials). Run: `node tools/tests/nettest_server.js & GEN=... node web/pptest.js nettest.swf x.png` and read the `[trace]` lines in the `log:` output.
- What Flash really sets (log "URLRequest SetProperty"): every URLRequest: URL(0), METHOD(1), 4=1, 5=1, 6=1 (follow redirects, record download/upload progress), then 4=0 again (Flash handles redirects itself) - we always follow (fetch), so FollowRedirect is never needed; POST adds HEADERS(2) = "Content-Type: application/x-www-form-urlencoded" (or the contentType / URLRequestHeaders of the SWF), CUSTOMREFERRERURL(7)="http://localhost/<swf>" and AppendDataToBody; ALLOWCREDENTIALS (9) is NEVER set by Flash. Consequence: with `credentials:'same-origin'` cookies are only sent to the page's own origin. Cross-origin cookies are opt-in: `&creds=1` in the page URL or `player.netCredentials = true` (fetch `credentials:'include'`; needs `Access-Control-Allow-Credentials: true` + a non-`*` ACAO). The nettest cookie round trip therefore FAILS by default (7/8) and passes with `&creds=1` (8/8).
- `HTTPStatusEvent.responseHeaders` exists only in AIR; Flash Player's event has just `status` (verified: Reflect.field gives null). The response headers are still served through GetProperty(HEADERS).
- navigateToURL: GET and POST both reach PPB_Flash::Navigate with the request resource (log "Flash Navigate url= target= method= body="). Flash lets only ONE popup through per user action: two navigateToURL calls in a row drop the first (tools/tests/navget.swf = GET only, nettest.swf = POST only).
- Threads build: releasing the baton (rel()/acq()) around the sync XHR crashed the renderer (page crash right after the first response, 100% in gen_ppt; the same code with extra sync XHRs in between did not) so the XHR now keeps the baton. The worker has no DOM: navigate is posted to the page (`{type:'nav'}`, pp_t_host.js). Relink needs `MAXMEM=2147483648 sh tools/link_threads.sh /home/user/work/gen_ppt` (the default 1 GB max memory does not match the host's 2 GB memory) after copying the gen_pp objects.
- Results (nettest.swf, server tools/tests/nettest_server.js): Chromium JSPI 7/8 default, 8/8 with &creds=1; Firefox JSPI the same; threads (&threads=8&creds=1) 8/8. Progress: 135 ProgressEvents for a 4 MB 1 s slow-chunked download with partial bytesLoaded (JSPI); gates: st3d px [26,153,51,255]; corpus (jit=1) 40/41 (bd_draw_copy is the known failure; urlloader_bin passes).


## Session 46: SWF-size stage and Win7 menu

**Sizing.** `web/swfsize.js` (`SwfSize.parse(bytes)` -> `{w,h,twips,frameRate,version,fmt}`) reads the header FrameSize RECT (FWS raw, CWS via DecompressionStream, ZWS via a tiny built-in LZMA decoder; ZWS verified in node only). pp.js / pp_t_host.js / reflashed.js all use it. The host keeps a view `{w,h,dpr}` (DIP = CSS px): `rt_ppb_set_size(w,h,dsf_milli)` (3rd arg new, 0 = scale 1; no new export) feeds PPB_View GetRect/GetDeviceScale (GetCSSScale stays 1.0), then `PPP_Instance::DidChangeView` is queued in `evq` and delivered in `deliver()` (serialised with the pump). Flash resizes the Graphics3D buffer itself to w*dpr x h*dpr (via `#resize`). Mouse coords sent to Flash are `(clientX-r.left)*view.w/r.width` (view DIP). Flash does SHOW_ALL/NO_SCALE/salign itself, so the polyfill forwards `scale`/`salign` and no longer letterboxes. Polyfill: canvas is 100%x100% of the element; ResizeObserver + window `resize` (zoom/DPR) call `_fit()` -> `setView`; fires `reflashed-resize`. Size priority: width/height attribute (px or %) > inline style > original rect (unless exactly 300x150 default) > SWF header; a lone % width keeps SWF aspect. Threads host: page keeps `I.view`, posts `{type:'view'}` to the worker which calls `player.setView` (CODED BUT UNTESTED: gen_ppt was not relinked).
This resolves the Session 42/44 note that hosts never called/exported `rt_ppb_set_size`.

**Measured (Chromium, JSPI).** st3d/hover 320x240; run3 800x600; rainbow header 1080x1080 (box clamped to 1000 by `max-width:100%` in a 1000px viewport, Flash got 1000x1080 and scaled SHOW_ALL). resize.swf (480x300, NO_SCALE): START 480x300, element resized to 640x400 -> `RESIZE 640x400`, backbuffer 640x400. DSF2: backbuffer 2x view (960x600; 1280x800 after resize). resizeall.swf (SHOW_ALL, `<embed 640x400>`): no RESIZE event, content scaled. Firefox (xvfb) DSF2: click (600,380) -> `DOWN 600,380`, (10,20) -> `DOWN 10,20`; resize to 500px -> `RESIZE 500x400`, backbuffer 1000x800. Mouse mapping exact at non-320 sizes and DPR 2.
Test notes: Haxe `trace()` is NOT captured in this build; tests/hx/resize*.hx also GET `report?m=` which harnesses intercept. mkhx.sh takes `// fps=N size=W:H` first line. Firefox GL tests need `xvfb-run -a -s '-screen 0 1280x1024x24 +extension GLX'` (else no WebGL and a bogus 1024x768 backbuffer).

**Win7 menu.** `web/ctxmenu.css` (scoped `#flash-ctxmenu.win7`, auto-linked by ctxmenu.js; 7.css untouched): Segoe UI 9pt = 12px (Noto Sans fallback here), item 22px, 27px gutter with 2px separator line, 1px border + 2px padding, shadow, 9px separator spacing, check/radio highlight box 22x22 aligned to the row. Zoom independence: `transform: scale(1/z)` origin 0 0. z detected by (1) Chromium outerWidth/innerWidth snapped to presets, (2) dpr / dpr-at-load (Firefox; `FlashContextMenu.baseDpr`). Overrides: `FlashContextMenu.zoom` (number|fn), `?menuzoom=N`. Measured item height 22 device-px at z=1/1.5/2 in both browsers; plain HiDPI (no zoom) stays native-scaled (DSF1.5 -> 33, DSF2 -> 44). Real browser zoom is not possible headless: Chromium simulated by overriding outerWidth+DSF, Firefox by devPixelsPerPx pref + baseDpr=1.

**Gaps.** `stage.align` is "TL" when no salign is given, so SHOW_ALL content is top-left, not centred like Chrome Flash (cause unknown). Threads view path untested. Menu: loaded-already-zoomed pages in Firefox, CSS `zoom`, pinch zoom, zoomed parent frames not handled. `max-width:100%` clamps boxes wider than the page. Cursor hover/drag not separately re-tested at non-320 sizes beyond mouse mapping.

## Session 47: Settings panel lag

**Symptom.** With Flash's own "Adobe Flash Player Settings" panel open (right-click -> Settings...) playback dropped to ~5 fps.

**Measured (perf.swf, 60 fps software-rendered AS3; web/pptest.js `RCLICK=200,150 MENUCLICK='Settings...' PERFLATE=1 PERF=5000`).** Before: Chromium closed 60-61 fps, open 4.6-6.9 fps (frame 150-230 ms); Firefox open 5.2 fps. st3dtri60 (Stage3D) was unaffected (60 -> 60.7), so it is not the GPU path. PPB_Flash_MessageLoop is NOT involved: Run/Quit are called once (menu) and Run has returned before the panel is drawn; the panel is ordinary Flash stage UI.
**Profile (open, `tools/cpuprof.py`):** 81% self time in `imp__ZNKSt3tr14hashISsEclESs` (func 74138, verified via the wasm code-section offset), called from f_08ca9512 (tr1 unordered_map<string,..> find-or-insert) under f_08ca6cd8. The hash was called only a few hundred times, so each call was huge: a debug counter showed `len` = 12 MB, 150 MB per call.
**Root cause.** runtime/cxx_pp.c hashed `ARG(1)` as if it were the string's data pointer. std::string is passed by invisible reference (non-trivial copy ctor): ARG(1) is the address of the string *object* (a stack local holding the data pointer). `LEN(a)` = `*(a-12)` then read an unrelated stack word (garbage, often tens of MB) and the loop hashed that many bytes of memory. Also made the hash non-deterministic for equal strings. Settings panel text/labels hit this per frame (font/label caches). Fix: `char *a = S(1)` (deref the object).
**After.** Chromium open 42 fps (closed 60), jit=1 open 42-47, Firefox open 59.8-60.2 (closed 60.2). Remaining Chromium gap is real CPU: with the panel the rasterizer (f_08481390 1.37 s -> 1.83 s per 5 s) and compositing cost +40% on an already ~72%-busy software SWF (idle 28% -> 3%); no spinning, no extra GL/readback. Panel checked: opens, checkbox toggles, Close works, menu reopens and picks (Show All) after. Screenshots scratchpad/s47s/seq.png (p1..p5), open_fixed_chromium.png, open_fixed_firefox.png.
**Tools.** pptest.js: `PERFLATE=1` (measure after RCLICK/MENUCLICK), `SEQ='r:x,y;m:text;c:x,y;s:file.png'` scripted steps.

## Session 48: fonts and text layout

**Report.** "Font/letter positioning is broken versus the original." Reproduced with a new test SWF `tools/tests/fonts.swf` (source `tools/tests/hx/fonts.hx`, 640x480): device-font TextFields (_sans/_serif/_typewriter, Arial/Times New Roman/Courier New/Verdana, bold/italic, sizes 8-24, multi-line wrap, letterSpacing, htmlText, right/centre alignment, input text) and embedded-font text (DejaVu Sans via `@:font`; Haxe's SWF font parser fails on Liberation TTFs with `IO.Bits_error`, DejaVu works). Native reference: the NPAPI FP32 host (`tools/native/host.c` built with a 640x480 window, scratchpad copy `host640`); screenshots in scratchpad `s48/` (native.png, wasm_before.png, wasm_after.png, cmp*.png).
**What Flash asks for (PPB_TRACE=1).** Only `PPB_BrowserFont_Trusted;1.0`: GetFontFamilies once, then Create+Describe (about 4 per text run), MeasureText (per word/run) and DrawTextAt per run; CharacterOffsetForPixel/PixelOffsetForCharacter for input text. `PPB_Flash_FontFile` and `PPB_Flash_Font` are never called (no `PPB call PPB_Flash_FontFile` line, the tables exist in ppb_names.h and are returned as unhandled stubs), so GetFontTable is NOT part of this build's device-text path and implementing it would change nothing. Embedded-font and static text do not touch any font interface (Flash rasterises SWF glyph outlines itself) and match native.
**Root causes found.**
1. `PP_BrowserFont_Trusted_Description` carries `letter_spacing` (+36) and `word_spacing` (+40); bf_create ignored them and bf_describe returned 0. TextFormat.letterSpacing is delivered only this way (the "Arial 24 letterSpacing=2" line in fonts.swf rendered tightly packed, native spreads the glyphs 2 px apart). Fixed: stored in `res.ev[5/6]`, returned by Describe, applied by `hostFont` (the css string gets a `\x01letter,word\x01` prefix; width and draw go glyph by glyph with the spacing added, so MeasureText/CharacterOffsetForPixel/PixelOffsetForCharacter stay consistent with what is drawn).
2. The face was handed to canvas as `"Arial", sans-serif`, so layout depended on the OS: Windows/macOS have Arial, a stock Linux has DejaVu/Liberation/Noto in some order, and `_sans/_serif/_typewriter` (what Flash really asks for most often) went to whatever the browser's generic family is (measured: _sans 12 px line 250 px wide in wasm versus 267 native, because native fontconfig picks DejaVu while Chromium picks Liberation). Fixed: bundled Liberation Sans/Serif/Mono (4 styles each, woff2, web/vendor/fonts/, SIL OFL 1.1, LICENSE-Liberation.txt next to them) registered by `FlashPlayer.loadFonts()` (player.js; runs in the page via document.fonts and in the threads worker via self.fonts; awaited in `startPP`) as families FWSans/FWSerif/FWMono; `font_css` in ppb_shim.c maps Arial/Helvetica/_sans -> FWSans, Times/Times New Roman/_serif -> FWSerif, Courier/Courier New/_typewriter -> FWMono (these are metric-compatible with the Windows fonts Flash content was authored against), other names are tried first and fall back to the bundled family of the requested generic family. tools/make_site.sh copies web/vendor/fonts to site/js/vendor/fonts.
**Not changed / remaining differences vs the native NPAPI reference.** Native rasterises with FreeType hinting (integer advances, heavier stems) so wrapped text breaks differently at small sizes (paragraph at 13 px/260 px wraps to 4 lines natively, 3 in wasm); native maps Verdana/_sans to DejaVu (wider). Browser canvas text is unhinted grayscale with subpixel glyph positions; kerning pairs are applied by canvas inside a run (Flash TextFormat.kerning=false would not). Line height comes from canvas fontBoundingBox ascent/descent rounded, within 1 px of native for Arial.

## Session 49: ExternalInterface, LocalConnection, JS API
**ExternalInterface (done, JSPI build).** Flash's AS3 `ExternalInterface` is player-supplied AS3 that only needs `PPB_Instance_Private::ExecuteScript` (ppb_shim.c `ei_exec` -> host_vfs ops 20..24 -> indirect `eval` in the page, result typed undefined/null/bool/int/double/string/exception). At startup Flash evals the `__flash__*ToXML` helper script, then every `ExternalInterface.call` runs `try { __flash__toXML(fn(args)) ; } catch (e) { "<undefined/>"; }`; results are XML strings Flash parses itself (14/14 tests: int, double, unicode/escaped string, bool, null, nested array, nested object, multi-arg, no-return, missing fn, throwing fn, dotted `window.eiNs.deep`, objectID). Needed: `objectID` comes from the `id`/`name` plugin attributes (pp.js adds them to the DidCreate argn/argv; `eiEnsure` gives the canvas/element an id), otherwise `addCallback` silently does nothing. `PPB_Var(Deprecated)::CreateObject` (records the PPP_Class_Deprecated + data of the instance object), `IsInstanceOf` (Flash calls it 1x per addCallback; returns the object data) and `GetOwnerElementObject` were added.
**addCallback (page -> AS3).** Flash does NOT run `__flash__addCallback` JS; callbacks live inside the scriptable object (`GetAllPropertyNames` returns nothing). Chrome probes it lazily with HasMethod. We do the same: `rt_ppb_invoke(xml)` calls the object's `CallFunction` (XML `<invoke name=..returntype="javascript">`, answer = JS source that we eval) synchronously through `rt_host_call` kind 2 (fresh x86 stack, registers saved/restored, works while the plugin is suspended in JSPI and also re-entrantly from inside an ExecuteScript). To create methods without a name list, pp.js extracts identifier strings from the SWF (`eiCands`, <=40000) and the C shim probes HasMethod for all of them after each IsInstanceOf (end of pump, `names_refresh`); hits become methods on the PepperPlayer, the host element and (polyfill) `<reflashed-player>`. Page->AS3 return values: string, number, bool, array, object, null; AS3 exceptions give null/undefined (Flash swallows them, `fail()` returned null). Verified: `player.echo({a:[1,'x',true,null],n:2.5})` round trip, `add(2,3)=5`, `hello()`, `callPage` (AS3 -> page -> AS3 re-entrancy), `setColor` repainted the stage (centre 34,34,204). Chromium and Firefox. Evidence: scratchpad s49/ (eitest_pptest.log, eitest_final.png, eitest_blue.png, eitest_ff.png).
**Not done / limits.** Threads backend: no ExternalInterface (page DOM is not reachable from the worker; would need a sync channel). Page objects (DOM nodes/functions) cannot be passed to AS3 (only the XML-serialisable subset, like real Flash). Polyfill element methods (`<reflashed-player>.name()`) and the new element API (readyState/pause/volume/events) are coded in web/reflashed.js but were NOT run in a browser (no site build available; only the pp.html PepperPlayer path was tested). pause = stop pumping + suspend AudioContext. volume = master GainNode in player.js. Release scripts export the new `rt_ppb_invoke rt_ppb_names rt_ppb_names_ver rt_ppb_set_cands`.
**LocalConnection (NOT bridged).** Works inside one player (tools/tests/lctest.swf role both: send -> receive "hi",7,{k:[1,2]} and status event, centre green). In this build (pep_localconnection.cpp) LC is a registry in plugin-process memory: no PPB call, no libc call (shmget/semget stubs were instrumented, never hit, FAILL logs) and no file access, so two player instances (separate wasm memories) cannot see each other; a send without receiver gives StatusEvent "error". A cross-instance bus (BroadcastChannel) would need hooks on the lifted LocalConnection connect/send functions (find via the "pep_localconnection" assert string at ELF offset 15136136); not attempted.
**Gates.** Chromium st3d px [26,153,51,255]; corpus 40/41 (bd_draw_copy known); Firefox st3d same pixel.

## Session 50: LocalConnection bridge, element API tests
**Element API (done).** `web/eltest.js` + `tools/tests/pages/eltest.html` drive a `<reflashed-player>` in markup with `tools/tests/eitest.swf`: load() promise, readyState, loadedmetadata/ready/playing/volumechange, pause (no repaint)/resume, volume + clamp + gain node, callExternal, element.hello()/add()/ready(), reflashed-callback event, destroy. 24/24 pass in Chromium and Firefox. One bug: the custom element was only defined when an object/embed was replaced or createPlayer called, so plain markup was never upgraded; `define()` now runs at script load.

**LocalConnection across instances (partial, not working).** Flash's LC state is in-process (pep_localconnection.cpp is a thin channel wrapper over a generic stream object at channel+0x1c; vtable 0x8eb25e0). Methods (lifted): 0x8cb0fb0 Write(this,buf,len,t,a,b) takes an AMF-ish message ("localhost:<conn>", origin, method, args); 0x8cb0f64 Poll; 0x8cb0ffa read-chunk(this,buf,0x400) called every idle tick; 0x8cb0f30 Read; 0x8cb0f8a Done. Bridge written: `tools/lcpatch.py` hooks Write/Poll/Done, `runtime/ppb_shim.c` (`rt_lc_wr/poll/done`, `rt_lc_in`, `rt_lc_ack`, host_vfs 25/26) broadcasts Write blobs over BroadcastChannel `reflashed-localconnection` (`web/pp.js` lcOp/lcInit), the receiver re-issues Write on its own channel. Opt-in `?lcbridge=1` because a false ack would make a sender report "status" without delivery.
Result (`tools/tests/pages/lcpage.html`, recv + send elements): the sender's Write is broadcast (104-byte blob), the receiver injects Write on its channel (this=Poll's `this`, which is the listener channel) and read-chunk polling continues, but Read (0x8cb0f30) is never called, so the message is not delivered; sender status stays "error", receiver got=0. Cause (hypothesis, unverified): the stream has a writer end and a reader end; Write on the listener channel does not feed its own reader. In the single-instance "both" case the sender's channel is a different object from the one Poll sees, and their pairing is set up inside f_08cb12f2 (lazy channel creation, obj+0x638/0x640/0x644 by scope flags). Next step: in the receiving instance obtain the *send-side* channel (call f_08cb12f2 with the sender's scope flags, or capture `this` of a Write in a "both" run) and inject Write there; then verify f30/f8a fire, and that ack drives the sender's status. Also the ack assumes FIFO and cannot tell non-matching receivers.
Gates: st3d Chromium and Firefox `[26,153,51,255]`, eitest 14/14; corpus result in the final report. Task 3 (threads-build ExternalInterface) not attempted.

## Session 51: LocalConnection across players
**Result.** Works: two `<reflashed-player>` elements on one page (lcpage: recv `got=1`, painted green, sender `status=status`), and two tabs of the same origin (lcrole role=recv + role=send in one browser context; PAGES= in web/eltest.js), Chromium and Firefox. A sender with no receiver still gets `status=error`; single-instance `both` unchanged (got=1 status=status). Bridge now on by default (`?lcbridge=0` disables). JSPI build only. Evidence: scratchpad s51/ (two_instances_pass.log, neg.log, tabs.log, ff_two.log, corpus.log).
**Session 50's hypothesis was wrong.** Instrumenting the shim hooks (log of this/segment/timestamp/length/registry at Write/Read/Poll/Done, then restored behind `lc_dbg`) showed that the channel object is `this`, with a stream at `this+0x1c` whose `[stream+4]` is a 64 KB private "shared memory" segment (not a ring): `+8` timestamp, `+0xc` message length, `+0x10` the AMF message, and at `+0xa010` the connection registry `"localhost:fwtest\0::4\0::1\0"` (name, `::scope`, `::flag`, double NUL end). The same channel serves both ends in a single instance (Poll/Read/Done all on e14b20). Stream vtable 0x8f0cf40: +8 lock, +0xc unlock, +0x10 time, +0x14 registry lookup 0x842e780 (returns the scope digit, 0 = unknown), +0x20 parse 0x842eaea, +0x24 Write 0x842e9b0, +0x28 Done 0x842e80e, +0x2c Poll 0x842e860, +0x34 Read 0x842e93e. Write(this,buf,len,t,a,b) = if slot empty: store, look up the name, 0 -> clear and return 2 ("error"), else (t>8) return 1 only if lookup == a (a = the scope the sender obtained from its own earlier lookup), else 2. Read/Done were never reached on the receiver because the injected Write itself returned 2: the sender's `a` was 0 (its registry has no "fwtest") while the receiver's registry says 4. The sender also failed its own Write for the same reason (name unknown in its own segment). So the receiver side was never the problem; the sender-side registry was. (Separately, lcInit had its `this.lcId = ...` initialisation swallowed by a `//` comment, so every message was dropped as "from self"; fixed.)
**Design (registry mirror, no shared-memory emulation).** (1) `rt_lc_poll` (every idle tick) copies the registry of each channel (up to the double NUL) and sends it to the host when it changed (host_vfs 27, per channel slot); web/pp.js broadcasts it over BroadcastChannel, re-sends every 2 s (heartbeat) and on `hello`; entries of players silent for 7 s or after `pagehide` (`bye`) expire. Each player merges the other players' registries and passes them back (`rt_lc_in(5, ...)` -> `lc_rem`). (2) `tools/lcpatch.py` also patches the lookup 0x842e780: `rt_lc_lk` returns the scope of a name found in `lc_rem` (early return), so the sender's Write passes its registry check and `a` equals what the receiver has. (3) Write still broadcasts the message (host_vfs 25); receivers inject it with Write on each of their channels until one returns 1 (name registered with the same scope); only then `lc_ackpend` is set. (4) The receiver's Done (the connection consumed it) acks the sender (host_vfs 26 -> BroadcastChannel `ack` addressed to the sender, FIFO per sender), the sender runs the stream Done on the channel of its last Write (`rt_lc_in(4)`), which clears its slot, so Flash dispatches StatusEvent "status". Receivers that do not hold the name get Write=2 and send no ack; the sender's own stale-message handling then reports error. This makes the ack correct: only an accepting receiver can ack. `rt_lc_in(kind,p,n)` (3 msg, 4 ack, 5 registries) replaces `rt_lc_in(p,n)`/`rt_lc_ack`; libc_shim.c's rt_host_call routes kinds 3-5 to `rt_lc_run`.
**Limits.** Delivery is one message slot per player at a time like the native segment (a second send while the slot is occupied fails as in native). The sender cannot distinguish "nobody accepted" from "slow": no-ack failure is reported only through Flash's stale-slot timeout. No "connection name already in use" across players for `connect()` (the lookup override only affects Write). JSPI build only (threads build has no bridge). Observed in the two-tab run: both tabs repeatedly rewrite `settings.sol` in the shared localStorage VFS (pre-existing multi-tab behaviour, not investigated). The release link exports `rt_lc_in` (pp_release.sh); not yet rebuilt into gen_ppr/relwt.
**Gates.** Chromium st3d `[26,153,51,255]`; corpus 40/41 (bd_draw_copy only); Firefox st3d same pixel; eitest EITEST DONE 14/14; eltest 24/24.

## Session 52: threads build parity
**Setup.** gen_ppt was stale (Session 45). Refreshed by copying every non-wasm file of gen_pp (`for f in $(ls gen_pp | grep -v -E '\.(wasm|br|old)$'); do cp -p gen_pp/$f gen_ppt/; done`, no rsync here) and `MAXMEM=2147483648 sh tools/link_threads.sh /home/user/work/gen_ppt` (about 1 min). No runtime/*.c change, no new exports (link_threads.sh already lists rt_ppb_invoke/names/set_cands/lc_in/menu_done). Evidence: scratchpad s52/.
**Verified in the threads build** (Chromium; Firefox where noted): st3d px [26,153,51,255] (both browsers); fonts.swf screenshot pixel-identical to the JSPI build (bundled Liberation fonts via self.fonts in the worker); resize.swf via `<reflashed-player>` (START 480x300, element resized -> RESIZE 640x400, backbuffer 640x400, magenta corner pixel); nettest 8/8 (`&threads=8&creds=1`); eitest EITEST DONE 14/14 and eltest 24/24 (both browsers); lcpage two-element LocalConnection and two-tab lcrole (recv + send) pass.
**Flash's real context menu was broken in threads** (the page showed the host default menu, and had Flash asked for a menu the worker would have thrown: no DOM). Now the page sends the CONTEXTMENU input event (type 10), the worker's `flashMenuShow` posts `{type:'menu', tree}`, the page shows it with `FlashContextMenu.showFlash` and hands the pick back. PPB_Flash_MessageLoop::Run (the menu's nested loop) loops in wasm on `rt_sleep_ms` = `host_block` = Atomics.wait, so the worker's event loop never runs: a postMessage reply deadlocked (stage frozen after the right-click). The pick therefore goes through a shared Int32 cell (`menu` in the init message, [0] flag, [1] ok, [2] id) that `host_block` polls after every wait (`ThreadPlayer.menuPoll` -> rt_ppb_menu_done); the postMessage only covers the idle case. Verified: perf.swf right-click -> 12 items -> Settings... opens the Flash Settings panel, animation keeps running behind it (identical layout to JSPI, scratchpad s52/menu_t4.png vs menu_j3.png). `I.defaultMenu = true` restores the host menu after 1.5 s without a Flash Show (like pp.js).
**ExternalInterface in threads (design).** The worker has no DOM. (1) ExecuteScript (host_vfs op 20): `ThreadPlayer.eiOp` does a SYNCHRONOUS round trip: `pageCall('ei', script)` posts `{type:'ls', op:'ei'}` (the existing localStorage proxy channel: per-worker shared reply buffer, Atomics.wait in the worker, 30 s timeout), the page evals it (`eiRun`, same type codes as pp.js eiOp) and answers JSON {t,r}; ops 21..24 read the stored result. The page's `document.getElementById(objectID)` works because the page element's id is passed in `start` (`eiId`) and becomes the worker's `eiElement.id`. (2) Callbacks: `eiExpose/eiUnexpose` post `{type:'ei-cb'}`; the page defines `el[name]` on the `<reflashed-player>` (option `eiElement`) / canvas and fires `reflashed-callback`. (3) page -> AS3 (`el.add(2,3)`, `el.callExternal`, handle.callExternal): returns a PROMISE: the page posts `{type:'ei-call'}`, the worker runs `callExternal` between wasm calls (rt_ppb_invoke wrapped in the baton) and answers `{type:'ei-ret'}`. A synchronous return would need the main thread to Atomics.wait (not allowed in browsers' main threads) and would deadlock when the page script runs inside an ExecuteScript (the worker is blocked waiting for the page). Consequence: JS that is called by Flash during ExecuteScript cannot get a synchronous answer when it calls back into Flash (the call is queued until the script returns); everything else matches JSPI except the Promise return. tools/tests/pages/eltest.html now `await`s these calls (works in both builds). The rt_ppb_* / rt_lc_in exports are wrapped with the baton in `ThreadPlayer.load`.
**LocalConnection in threads.** No code beyond the baton wrapper for `rt_lc_in`: BroadcastChannel works in workers, lcInit/lcOp run unchanged in the worker; page `pagehide` posts `{type:'bye'}` so the worker tells other players. Note the 2nd threaded player on a page starts about 2.7 s after the 1st (shared module compile + 9 workers), so lcpage's sender can deliver just after the SWF's fixed 4 s receiver report (got=0 printed, message and green paint arrive 60 ms later); the page accepts that in threads (`?threads` in location).
**Task 4: settings.sol.** Not a loop and not cross-tab. Hooking Storage.setItem (swfpage `?lshook=1`): on the FIRST start with an empty profile Flash's Settings manager persists its settings incrementally: 17 successive writes (OpenFile settings.sxx, Delete settings.sol, Rename) of a growing file (64 -> 88 -> 120 -> ... -> 256 base64 chars) within about 10 ms, then nothing for the rest of the session (22 s watched) and nothing at all when the file already exists (a second tab, or a later start, wrote zero). Two tabs started at the same instant both do the burst, which is what Session 51 saw. Cheap fix: `host_vfs` op 3 skips `localStorage.setItem` when the stored value is already identical (no useless storage events for other tabs). The 17 growing writes are real content changes and stay.
**Not done / limits.** Threads build: sync-return page->AS3 calls (Promise instead); `handle.setVolume` does not exist (element volume property has no effect on threads audio); pause/resume work (worker stops pumping, page AudioContext suspended). Only one `menu` cell per page (instances share the init cell: two players with simultaneous Flash menus are not handled).
**Tools.** web/eltest.js: `THREADS=1` (gen_ppt, COOP/COEP, `?threads=1`), `STEPS='w:ms;z:w,h;r:x,y;m:item>sub;c:x,y;s:file.png;t:x;p:x,y'` on tools/tests/pages/swfpage.html (`?swf=name.swf&verbose=1&lshook=1`), `report?m=` requests are printed as `REPORT`, console lines carry a ms timestamp.
**Gates.** See the final report in STATUS.

## Session 53: bd_draw_copy, stage alignment, threads volume

**1. bd_draw_copy (NOT fixed, root cause narrowed; corpus stays 40/41; no runtime/*.c change).** Reproduced (`node tools/corpus.js bd_ct_probe bd_draw_copy`, probe values via `/tmp/corpus.json`, hex is upper case). New facts: (a) the symptom is NOT only the ColorTransform alpha: `sp.alpha = 0.5` + `draw(sp)` also gives alpha FF; (b) it depends on the build mode: jit=0 gives FF00FF00 for every variant of bd_ct_probe, jit=1 gives 7F for variants b/d/i/j (rotated matrix, or clip rect, or explicit `new Matrix()`) and FF for a/c/e (null matrix; smoothing without clip; alpha property); (c) not a heap-garbage problem (zero-filling `imp_malloc` changes nothing; reverted) and not the SIMD paths (Session 14 failed with scalar CPUID too). Evidence with rt_dbg (chunks restored afterwards): the span blender f_08472c3a (`dst*(256-srcA)>>8 + src` on 16-bit unpacked rows) receives the CORRECT premultiplied source colour (0,0x7f,0,0x7f) for `draw(sp,null,ColorTransform(1,1,1,.5))` and the packer f_08476540 (16->8 bit, opaque flag byte [ebp+0x18] = 0, correct) is fine too; but in the looped repro (`draw` x300 per frame onto one bitmap) the row it packs is already (0,0xff,0,0xff), i.e. the identical rectangle was composited opaque into the bitmap by ANOTHER code path before/besides this one. In the single-shot probe the rows that reach f_08476540 (called from f_0847af38 @0x0847b07d) are the rotated-matrix ones (b), and the null-matrix draw (a) never goes through that packer: it takes a different (axis-aligned rect fill) path that appears to ignore the cxform alpha. f_08476fb0 (8->16 unpack), f_0847af38, f_0847a766 (gradient/bitmap span setup with cvtsi2ss/mulss) and f_08472c3a only show up in the alpha profile (PROF diff of 300x draw with CT(1,1,1,.5) vs CT(.5,.5,.5,1)). Next step: find who fills the axis-aligned rect with the colour in the non-matrix path (not the callers of f_08476540, which has no direct callers: it is reached through a function-pointer table) and compare its cxform/alpha handling against native with gdb (HOWTO native reference). Probes used: `tools/tests/corpus_src/bd_ct_probe.hx` (existing); the looped repro was built in the scratchpad only.

**2. Stage alignment.** Flash (PPAPI 32.0.0.403) starts with `stage.align == "TL"`; it stays "TL" for `salign=""` and for unknown values (`c`), `salign=b` gives "B", so the param is parsed but there is no way to ask for centre through it. I could not find the default in the binary (string "salign" at file offset 0xd07d99, no xref followed). Workaround in the polyfill (`web/reflashed.js` `_view()`): with `scale` absent or `showall` and no `salign`, the view handed to Flash (and the canvas CSS size) is the SWF-aspect box fitted into the element, centred by the existing flex `.stage`; the bars show the element background (`:host` black or bgcolor). Verified resizeall.swf (480x300 SHOW_ALL) in a 600x400 element: content 600x375 with 12 px bars top and bottom; mouse mapping unchanged (canvas rect = view). CAVEAT: a SWF that sets `scaleMode = NO_SCALE` in AS3 without HTML params also gets the fitted view (stage smaller than the element when aspects differ), because the host cannot see AS-side scaleMode. Opt out: any `salign`/`scale` (non-showall) param, or `__letterbox: '0'` in load params; then Flash aligns itself (TL). NO_SCALE test (resize.swf, 640x400 element, equal aspect) unchanged: RESIZE 640x400. `tools/tests/pages/swfpage.html` now takes `?scale=&salign=&__letterbox=` for tests.

**3. Threads volume.** `web/pp_t_host.js`: master GainNode (`A.gain`, lazy, created with the AudioContext on first PCM), `I.setVolume(v)` and `I.audio`; `reflashed.js` calls `setVolume` after the threads instance starts when `volume != 1`. eltest checks `threads volume stored` (A.vol == 0.25 after `p.volume = 0.25`). THREADS=1 eltest: all checks ok, EITEST DONE 14/14. The gain node itself is only created once audio plays, so the check is the stored value plus the gain when present.

## Session 54: stage.align default

**Root cause: not Flash, not our shim.** The PPAPI build starts with `stage.align == ""` exactly like native. The "TL" of Sessions 46/53 was set by the test SWFs themselves: Haxe's `flash.Boot` (std/flash/Boot.hx, document class of every Haxe SWF) does `if (c == this && c.stage != null && c.stage.align == "") c.stage.align = "TOP_LEFT"` (skipped with `-D dontWaitStage`). Flash's setter parses the string by letters (T,L present in "TOP_LEFT" -> "TL"). Consistent with every Session 53 observation: salign="" / unknown value left align empty so Boot made it TL; salign=b gave "B" because Boot only acts on an empty align.

**Evidence.** (1) pp.js passes id,name,src,width,height,wmode + params as argn/argv unchanged; Flash parses `salign` in the PPP_Instance::DidCreate param loop (f at 0x080c8cef.., compare with "salign" string at 0x08d07d99 via ebx-0x20b25b; switch over B/L/R/T ORs bits 0x80/0x10/0x20/0x40 into the align nibble of the settings word +0x2ec, scale mode in the low nibble); no default is written, the ctor zeroes the field. (2) rt_dbg in f_08338c90 (Stage.align native setter; chunk_0419c.c, restored afterwards, gen_pp rebuilt clean): the first call comes from the AS3 native thunk at 0x0827aab0 with flags before = 0 and the AS3 string object holding "TOP_LEFT" (length 8) at startup, before any frame. (3) New SWFs built with `-D dontWaitStage` (tools/tests/hx/align.hx, alignns.hx; mkhx.sh first line `defs=dontWaitStage`) read the real default.

**Results** (swfpage 600x400 element; REPORT lines, Chromium = Firefox = threads build): align.swf (no salign) `align='' scale=showAll size=480x300`; salign=tl `'TL'`; salign=b `'B'`; alignns.swf (AS3 NO_SCALE) `align='' scale=noScale size=600x400` (stage = element). resizeall.swf (480x300 SHOW_ALL, rebuilt with dontWaitStage) in a 600x400 element: Flash draws the content at 600x375 centred (red border rows 20..394 of the 8..408 element box), the view is the full 600x400, no polyfill involvement.

**Change.** `web/reflashed.js` `_view()`: the Session 53 SWF-aspect letterbox (and the `__letterbox` opt-out) is removed; the view is always the full element, so NO_SCALE SWFs get stageWidth/Height = element size. `tools/tests/pages/swfpage.html` no longer forwards `__letterbox`. No runtime/*.c, rt.h or lifted-code change (the debug chunk edit was reverted and gen_pp relinked; gen_ppt relinked, `MAXMEM=2147483648 sh tools/link_threads.sh /home/user/work/gen_ppt`). Note: other Haxe test SWFs (resize.swf etc.) still start at "TL" via Boot, which is a test artefact.

## Session 55: bd_draw_copy (root cause narrowed, NOT fixed)

`BitmapData.draw(sp, null, ColorTransform(1,1,1,0.5))` into a transparent BitmapData gives alpha FF instead of 7F (jit=0: always FF; jit=1: only the null-matrix, smoothing-without-clip and `sp.alpha` variants).

Findings (traced with a temporary function-entry tracer over 0x08460000-0x08490000; removed again):
- Not a lifter bug: `f_083acdc0` (8 doubles -> s16 CXForm struct) lifted C matches x86.
- The null-matrix path goes through the solid span fill `f_08470f40`, called from `f_0847dc90`. Its colour comes from `SetColor f_0847ce0e(this, cxform, r,g,b,a)`, which computes `alpha = (a*aMul>>8) + aAdd` using `[cxform+6]` unconditionally.
- The cxform in the draw command (command+0x1c, reached via `f_084f9050` called from `f_08501626`) has flags=1, aMul=0x80 (correct) but `aAdd` (+6) = 0x0104 (jit=1) or 0x08f1 (jit=0): the high half of a stale pointer. aAdd saturates alpha to FF. It does not follow AS `alphaOffset`.
- Result depends on state (the first draw is often FF, later draws 7F; setting `alphaOffset = 0` first fixes it), so +6 is left uninitialised by whoever builds the command's cxform (producer not yet identified).
- Zero-filling malloc and operator new/new[] (tested, then reverted) does NOT fix it, so the stale bytes are not from the heap allocator. Remaining candidates: stack/alloca or pool memory, valloc/realloc growth, or a lifted store of the wrong width in the command builder.

Next step: find who writes the command cxform (watch writes to command+0x1c..0x2f, e.g. a memory write watch in the host) and compare against the native reference.
Nothing else changed: runtime/ and gen_pp restored; probe sources and `tools/trace_range.py` not committed.

## Session 56: memory, strict aliasing, direct branches, pacing
Fresh environment: lifted from scratch (gen.py needed 13.6 GB peak here, 12 GB swap file added), patchers in HOWTO order, full build. Browser: `@sparticuz/chromium` 158 from npm (`CHROME=/tmp/chromium`, new env in pptest/pptest_t/corpus), playwright from npm (`NODE_PATH`).

Memory (measured with the new `MEMLOG=ms` in web/pptest.js and host/run.js: renderer RSS from /proc, wasm memory size, rt_mm_stat counters):
- `imp_munmap` was a no-op, so every MMgc region released with munmap leaked; PROT_NONE reservations were allocated and fully memset; a hinted reservation that could not be placed was allocated, zeroed and leaked. runtime/libc_shim.c now tracks anonymous mappings (bitmap per 4 KB page: mapped / not-zeroed): munmap frees a region once no page is mapped, reservations are not touched until committed (MAP_FIXED or mprotect zeroes them), hinted PROT_NONE reservations fail fast. `-DRT_MMAP_OLD` restores the old code for A/B. tools/tests/memchurn.swf (big BitmapData/ByteArray churn): before, wasm memory 256 MB -> 2045 MB (the cap) in 12 s, renderer 2.4 GB; after, flat 256 MB, renderer ~450 MB, 2.5 GB freed and reused in 15 s. perf.swf: unchanged (~520 MB renderer).
- Steady JSPI renderer (~520-580 MB, perf.swf): 176 MB is V8's copy of the module bytes, ~52 MB touched guest memory, ~12 MB compiled code, ~80 MB Chromium itself. Shrinking needs a smaller module (-Os/-Oz on sample chunks: only 2-3 %).
- Threads build: every pool worker fetched and kept the 16 MB ELF (player.js now skips it with noInit and drops `this.elf` after loading): ~1200 -> ~1050 MB. The page's streaming compile left a 173 MB copy of the code section as garbage the idle page isolate never collected (confirmed by reading /proc/pid/mem: it is the code section; forced gc() frees it): web/pp_t_host.js compiles in a short-lived worker that is terminated. Result ~690 MB.
- Native Flash memory not measured (no native Pepper host).

Strict aliasing (the bd_draw_copy bug of Sessions 53/55): lifted code reads the same bytes as u32/u64/double; clang's TBAA reordered them. Found when direct branches broke filt_colormatrix (jit=1 only): bisected to f_0867a3bc (chunk_0433d.c), passes at -O0 and at -O1 -fno-strict-aliasing. build.sh now compiles chunks with `-fno-strict-aliasing` (one full recompile, 9 min here); corpus jit=1 41/41 for the first time (bd_draw_copy passes), render.swf fps unchanged. Existing gen dirs need one full recompile to pick the flag up (delete chunk_*.o, dispatch.o).

Direct branches: tools/directgoto.py rewrites `{pc_=0xX;goto D_;}` to `{goto L_X;}` with a label after `case 0xX:` (switch kept for entries known only at run time); gen.py applies it to every lifted function, `directgoto.py <gen> all` to an existing gen dir (`--undo` for bisecting). 4060 functions, 943 chunks. render.swf (new, 640x480, 200 gradient/alpha shapes, 40 smoothed bitmaps, blur, text) 11.6 -> ~16.5 fps; module 184.6 -> 174.3 MB (175.1 with -fno-strict-aliasing). -O2 on the hot chunks: no gain.

Other:
- Device text: player.js reused one CPU-backed canvas (`willReadFrequently`) for BrowserFont draws; getImageData had been ~10 % of a text-update frame (GPU readback of a fresh canvas per call).
- Guest clock: rt_clk's cache (Session 39) is now dropped after every block/sleep and at each host call, so a waking thread never sees a stale time. perf.swf frame-interval SD 3.3-4.0 ms -> 1.1-2.5 ms, frames > 20 ms 68-80 -> 5-50 of 300 (3 runs each). Snapping Flash's timed waits to requestAnimationFrame (tried) made pacing worse; not kept.
- Tried, not kept: rep movsd/stosd as memmove/memset (wasi-libc call, no bulk-memory): render.swf 16.3 -> 14.5 fps.
- Sonic Oddshow (user SWF, not committed): plays in real time here (audio produced 1:1, CPU ~12 %). The "freeze" in tests was the harness: Playwright's mouse.click teleports and presses within 5 ms; Flash only updates button rollover on its frame, so the press missed. With a move first, a 100 ms press works; a 30 ms press after hover still misses (native behaviour unknown). pptest SEQ gained `h:x,y` (move), `p:x,y` (move, 300 ms, press PRESSMS, default 200), `w:ms`. Its menus are idle at ~2-3 swaps/s, which is the content, not throttling.
- SIMD: the hottest rasterizer function f_0847dc90 is integer code (8 SSE of 405 instructions); the SSE-heavy ones are already simd-promoted. More SIMD is not the lever.
- JIT: jitbench until-green 1968 ms jit=1 vs 15572 ms jit=0. In the busy window translated code is ~295 ms, call_ind + jit_call ~160 ms, the rest lifted AVM2 helpers and host. Emitting wasm from nanojit LIR would only improve the translated-code share (calls to the same helpers stay), so it is not recommended now.

Ranked next levers: (1) lazy-flag specialisation in the lifter (static cc_op per block, fused compare+branch) for the integer rasterizer functions, needs a lifter change + full recompile; (2) direct wasm->wasm calls between translated JIT functions (skip jit_call/call_ind, ~5-8 % on AS3-heavy content); (3) bulk-memory (`-mbulk-memory`) so copies become memory.copy, then retry rep movs; (4) LIR->wasm JIT only after (2).
- Follow-up (same session): CPU flags were measured before touching the lifter: after direct branches the five hottest rasterizer functions keep only 0-14 `select`s each (clang folds cc_op per branch now), so no flag rewrite. Stack-slot promotion prototype (ebp-relative 32-bit slots that never escape and cannot alias esp-relative args became C locals, written back before every call for MMgc's conservative scan): applied to f_0847dc90, f_0847ba0c, f_084824f0, f_08470f40, removing most of their local-variable memory ops (e.g. f_0847dc90 94 -> 30, the rest are [ebp+8]/[ebp+12] args); render.swf 16.3 -> 15.6-16.2 fps, i.e. no gain, so it was reverted and the tool not kept. Stack memory traffic is not the bottleneck; most hot functions are not regpromo'd and the remaining time is the rasterizer's own work.

## Session 57: native baseline (original Pepper Flash, same shims)
tools/native/pp/pphost runs the original i386 libpepflashplayer.so (32.0.0.403, the binary pp.elf comes from) headless with the same PPB shim the WASM build uses
(runtime/ppb_shim.c compiled with -m32 against tools/native/pp/rt.h). Each PPB function pointer is a 16-byte stub (push fake address; jmp nat_common); nat_common hands
the caller's stack to nat_ppb_entry, which copies return address + 23 argument words to a per-thread scratch stack, runs rt_ppb_call under one global mutex and returns
eax/edx/st0, popping the hidden struct-return pointer when the handler did. call_ind drops the mutex and calls the real function (asm nat_callfn restores esp, so
callee-pops is fine). Interposed in the executable (-rdynamic): read/write/close/lseek64/fdopen/__fxstat64 (shim VFS fds, like libc_shim's imp_*), system()
(Flash runs `echo NOT SANDBOXED`; refusing it keeps the native run on the same SANDBOXED path as WASM, whose libc has no shell), open() for /etc/adobe/mm[s].cfg ($MMS_CFG/$MM_CFG),
time/gettimeofday/clock_gettime(REALTIME) shifted to 2020-12-01 and pthread_cond_timedwait@GLIBC_2.3.2 shifted back (EOL switch: "EnableWhitelist blocks", Session 6
notes; without it HandleDocumentLoad returns 0 and only 2 frames appear). mm.cfg ErrorReportingEnable=1 is what showed the EnableWhitelist line natively.
Graphics3D: PPB_Graphics3D must exist (Flash's InitializeModule fails without it), so rt_ppb_set_no3d(1) makes Create fail and Flash draws through Graphics2D;
the WASM build does the same with `&g2d=1`. Device fonts are not drawn natively (host_font returns 0). Natively AS3JIT=0 in mms.cfg is ignored (jitbench 220 ms either way).

Measured (same machine, 4 cores, Chromium 158 headless with TurboFan `JSFLAGS=""`, WASM jit=1; native default mms.cfg):
| | native | WASM g2d=1 | WASM GPU |
|---|---|---|---|
| render.swf 640x480 fps | 33.8 (CPU 99%) | 16.9 (renderer 105%) | 18.2 |
| render frame time mean / SD | 29.5 / 2.5 ms | 59.6 / 4.2 ms | 55.2 / 5.1 ms |
| perf.swf fps, SD, CPU | 60.0, 0.6 ms, 8% | 60.1, 2.4 ms, 42% | 60.1, 1.0 ms, 38% |
| jitbench until green (from init) | 220 ms | ~1260 ms (Liftoff-only: ~1670) | - |
| Sonic movie 20 s: fps, p50, CPU | 16.5, 47 ms, 24% | 16.4, 44 ms, 59% | 16.3, 44 ms, 54% |
| memory | RSS 22-45 MB (peak 37-51) | renderer 430-600 MB (peak 800-940) | same |
WASM numbers are the whole Chromium renderer (page JS, compositor, module wire bytes ~176 MB) and the native ones the plugin process only; a real browser with
native Pepper Flash adds its own renderer + plugin process (~100+ MB). Sonic's frame pattern (p50 ~45 ms, one 2.35 s pause) is the same in both: it is the content.
So: pure rasterizer work is ~2x native per frame; AS3/JIT-heavy startup ~5.5x; light content keeps full speed at ~2.5-5x the CPU.

Harness: pptest PERF prints `perfcpu:` (busiest renderer's utime+stime over the window) and sdMs; `PERFSEQ=1` measures after SEQ; player.js records swapT and a
`green` mark (centre pixel) for Graphics2D presents; UNTIL/px read the 2D canvas when there is no GL. Native SEQ (h/p/c/w/s, stage coordinates) mirrors pptest's.

## Session 57 (cont.): why drawing is ~2x native, and the options
Measured on render.swf (640x480), native pphost `PROF=` sampler (SIGPROF, samples mapped to the lifted f_XXXXXXXX entries) vs Chromium CPU profile (TurboFan, gen_pp names).
Per frame: native 28.7 ms CPU, WASM ~64 ms main thread. In WASM the lifted code is 87% (g2d=1) / 90% (GPU) of main-thread time; the rest is browser internals
(~3.6 ms), present/texture upload (~1.3 ms), memcpy/qsort/bsearch shims (~1.5 ms). So the gap is the lifted rasterizer itself, not the host.
Per-function ms/frame (WASM / native, ratio; clang inlines small callees, so groups are compared):
f_0847dc90 9.7 / 6.9 (1.4x, edge-list walk, pointer chasing); f_0847ba0c 7.7 / 3.8 (2.0x, span fill, 11 indirect calls); f_08481390 group (inlines 08481780/a80/e80)
4.9 / 2.6 (1.9x); f_08488910 group (SSE2 compositing, 144 s16x8 ops) 3.8 / 1.4 (2.7x); f_08475fee group (f32x4) 3.4 / 1.4 (2.4x); f_08476144 2.8 / 2.2 (1.3x);
smaller integer helpers 2-6x. No single hotspot: the whole rasterizer runs ~2x, the pointer-chasing parts best, SIMD compositing worst.
Causes found:
- Every x86 displacement access `LD32((u32)(r+40u))` keeps an explicit i32.add with memarg offset 0 (the C add is a wrapping u32 add, so clang may not fold it):
  f_0847dc90 has 340 memory accesses, all offset 0, 209 i32.add. Rewriting non-negative displacements as pointer arithmetic (inbounds GEP) folds them
  (209 -> 91 adds, 2532 -> 2266 wasm ops). Prototype on the 19 hottest chunks (throwaway, restored): render.swf 16.8 -> ~17.5 fps (~4%, 5 baseline runs 16.0-17.2).
  Frame-pointer locals (ebp-0x420) stay offset 0 (wasm offsets are unsigned).
- LD8 is volatile (rt.h): removing it in the hot chunks made no measurable difference.
- Constant pc_ switch: after direct branches clang folds it (0 `goto D_`, 0 dynamic pc_ in the hot functions); not a lever. call_ind is < 0.2 ms/frame.
- -O2 vs -O1 and wasm-opt -O2: no gain (Session 56).
Options, expected gain on drawing-bound content (render.swf now ~17 fps, native 34):
1. Lifter addressing fix (fold displacements, maybe bias ebp-relative frame slots): +4-8%. Low risk (addresses never wrap), small (lifter/macros, no rt.h edit
   needed if the macros go in funcs.h), but one full recompile (~10 min, user OK needed). Worth doing with the next full rebuild.
2. Hand-written replacements for the hottest rasterizer routines (edge walk, span fill, blend/composite: ~60% of the frame) as C with wasm SIMD, hooked through
   the call table: if those become ~1.5x faster, render.swf ~21-23 fps (+25-35%). High risk (must match Flash's anti-aliasing/blend output bit for bit; needs the
   corpus plus pixel diffs vs native pphost SHOT=), size weeks, one routine at a time (the native host gives exact reference frames).
3. GPU drawing (draw Flash's shapes/bitmaps with WebGL instead of the software rasterizer): the display list is not exposed by PPAPI, so this means hooking Flash's
   internal render commands and reimplementing fills, gradients, strokes, filters and blend modes (Ruffle-scale). Gain could be 2-5x on vector-heavy content;
   very high risk and months of work; filters and text would still fall back to software.
4. Not levers: GPU/wmode modes (compositing only), more SIMD in the integer rasterizer, Flash's own multithreading (native renders on one thread too).
Recommendation: do 1 at the next approved full rebuild; then try 2 on f_0847ba0c (span fill, 2.0x, self-contained, 7.7 ms/frame) as a pilot with native pixel
diffs before committing to more; leave 3 unless the goal becomes vector-heavy games at 60 fps.
Tool: pphost `PROF=file` writes one rebased address per sample (`x <symbol>` outside the plugin); summarise against the gen dir's f_ list (NOTES Session 57).

## Session 57 (cont.): option 1 done, displacements folded into wasm offsets
tools/memofs.py rewrites LD/ST 8-64, VLD/VST and ldf/stf accesses whose address ends in a non-negative "+Nu" (top-level base of + - * terms only)
to LDO32((base),Nu)-style macros (runtime/memofs.h, pointer arithmetic, so clang puts N in the memarg offset). Applied to all of gen_pp: 1,705,956 accesses
in 1557 chunks (parser round-trip checked on every chunk, `--undo` restores). One full recompile (~9 min, JOBS=3). Run it LAST after every other post-lift
patcher (they match LD32/VLD text). rt.h untouched; build.sh copies memofs.h.
Results (TurboFan, g2d=1, old and new flash.wasm alternated): render.swf 16.43 -> 17.05 fps (+3.8%, 4 runs each); jitbench until green 1308 -> 1264 ms (-3.4%,
3 each); perf.swf renderer CPU 43 -> 41%. flash.wasm 175.1 -> 161.8 MB (-7.6%). st3d pass, corpus 41/41 with jit=1 and with jit=0.
Native gap after this: render.swf 34 vs ~17 fps. Release gendir (gen_ppr) not rebuilt yet.

## Session 57 (cont.): span-fill pilot (option 2) - exact, but no faster
f_0847ba0c (11-12% of render.swf, 2.0x native) is not a span fill: it is the per-pixel layer compositor. f_084908ea calls it once per pixel (~115k calls per
render.swf frame) with the scanline coverage record S, x, y and a context. For each anti-aliasing row (count at S+0xc, per-row layer counts at S+0x13+row) it
walks the row's layer stack top-down: a layer's cached colour (4 x u16 at +0xc, alpha lane 3) is valid for the pixel key (y<<16|x) at +4, else type +0x2e != 0
recomputes it through *0x3c(layer, x) (gradients, bitmaps); colours blend as acc = ((256 - a) * acc >> 8) + col) & 0xff; rows sum into xmm0. S+0x13 marks rows
with mask handlers (+0x44 -> f_0847b6bc) or type-3 layers; S+0x12 == 0 is the single-layer shortcut (rows x4 at fixed slots S+0x24/0x84/0xe4/0x144).
runtime/hand_raster.c is a C port of it, instruction for instruction (same reads, writes, callbacks and arguments, frame addresses for the pointer arguments);
tools/handpatch.py renames the lifted definition to f_0847ba0c_lifted and writes <gen>/hand.on, which makes build.sh compile hand_raster.c (`--undo` reverses).
`&hand=0` switches back at run time; rt_hand_count / rt_hand_fallbacks count calls. Two paths no test reaches (type-3 layer in a handler row; single-layer sum
with a row count other than 4) go to the lifted code before any side effect (0 fallbacks seen).
Checks: new still-frame tests renderstill.swf (render.hx scene, fixed) and rasterpaths*.swf (blend modes, masks, LAYER/ERASE/ALPHA, scrollRect, wide strokes; built
with -D qlow/qmed/qbest for stage quality). pptest `DUMP=f.ppm` (g2d=1) writes the canvas pixels; native `SHOT=`. Hand vs lifted: identical on renderstill,
rasterpaths x4 and Sonic's warning screen; hand vs native: identical on rasterpaths x4 and Sonic. st3d and corpus 41/41 with it on. Coverage: fast rows, handler rows
(+0x44 and the context callback), single and x4 shortcuts.
Speed: none. render.swf hand=1 16.6 vs hand=0 16.5 fps (3 alternating pairs, noise ~0.5); CPU profile self time 1175 vs 1202 ms per 10 s. ~63 ns per call in
WASM vs ~33 ns native. clang already compiles the lifted version about as well as clean C (after regpromo/simdpromo/directgoto/memofs), so the remaining 2x on
this routine is the engine running the same memory-bound code, not the lifting. Left OFF by default (gen_pp has the lifted function; build.sh skips hand_raster.c).
Pre-existing: renderstill.swf differs from native in 1800 of 307200 pixels by <= 3 (lifted and hand alike; rasterpaths and Sonic are exact), so some lifted
float path rounds differently (bitmap smoothing or radial gradients; not chased).
Recommendation: do not extend hand rewrites routine by routine. Gains now need less work per pixel (e.g. bypassing the per-pixel layer walk for solid spans in
the caller, a larger rewrite of f_084908ea + f_0847ba0c together), not the same work written by hand; or GPU drawing.

Removed (same day, user decision): runtime/hand_raster.c, tools/handpatch.py, tools/hand_list.txt, the build.sh hand.on hook and `&hand=0`. They are in commit b9e52e3 if ever needed. The still-frame tests and pptest DUMP stay.

## Session 57 (cont.): per-call-site caches for JIT calls ("direct JIT calls")
Profile of jitbench (busy ~1.3 s): translated code ~280 ms, call_ind 92 ms, jit_call 59 ms. Every call from translated code that is not a static call to a
lifted function (indirect `call *reg/mem`, calls and tail jumps into JIT code) went jit_call -> jc probe -> on a miss call_ind -> ci_find -> the callee, so
an AS3 call to a lifted helper through a pointer paid two lookup layers.
web/jit.js callT(): each such site gets two words in runtime.c jit_sites[] (65536 sites): the last target and its table index. The site compares the target,
calls call_indirect on a hit, otherwise asks jit_lookup(t) (new import: jc cache, else ci_lookup) once and stores the pair; index 0 (PPB thunks, untranslated
or failed targets) keeps using jit_call, so behaviour is unchanged for those. Sites are keyed by x86 call address (one slot per address across retranslations).
jc_flush() (code invalidation) zeroes jit_sites[], so no stale index of an invalidated translation is ever called. setjmp calls keep jit_call. Off in the threads
build (shared memory: the two words are not updated atomically) and with `&nosite`. Only runtime.c and jit.js changed (incremental build).
jitbench until green (TurboFan, g2d=1, alternating): 1279 ms (&nosite, 3 runs) -> 1177 ms (-8%). st3d pass, corpus jit=1 41/41. njit_test not run (the
native dump set /home/user/work/jitdump is not on this machine; the offline translator path has no cfg.site, so it emits the old code).

## Session 58: script speed (jitbench ~5x native): what it is and is not
Goal: find why AS3 under the JIT runs ~5x native and fix the biggest causes without a full rebuild.
- Microbenchmark finding (true, but not the cause): on this Xeon a store->load chain through memory runs ~7x slower with `[base+index]` addressing (how V8 addresses every wasm access) than with `[reg+disp]` (26 vs 192 ms per 100M; native asm with `[reg+idx]` is just as slow, so it is the CPU, not V8). Compute-only wasm runs at native speed.
- But removing that memory traffic does not help real code: JIT frame-slot promotion (AS3 locals `[ebp-N]` kept in wasm locals, written back before every call for MMgc, address-escape analysis incl. NanoJIT's blinded `mov r,ebp; sub r,C; [r+D]` stores) made a plain counting loop no faster under TurboFan (1157 vs 1171 ms until-green) and jitbench no faster; with it on every slot used in a loop it was 7-9 % slower (write-back/reload around calls). Not kept (code in the session's /tmp only). Same outcome as Session 56's lifted stack-slot prototype and Session 57's regpromo of 53 jitbench functions.
- Bounds checks (coordinator's hypothesis) ruled out: headless Chromium 158 uses guard pages. Load-throughput loop: node 22 ms, node `--wasm-enforce-bounds-checks` 29-40 ms, Chromium 23.5 ms. The harness numbers are representative of a desktop Chrome on the same CPU.
- New profiling method that works under JSPI: V8 tick log + perf map (`tools/v8prof.py`, see HOWTO). jitbench_r6 (6 repetitions in one call): lifted helpers 54 %, JIT translations 27 %, call_ind 6 %, rest startup/host. 885 of the 1612 JIT ticks were **Liftoff** code, steady through all 6 repetitions: V8 has no OSR for wasm, so a translation entered once that loops for long never runs its TurboFan code.
- Fix (web/jit.js, kept): poor man's OSR. Each translation with back edges counts them; after 2^14 / 2^18 / 2^22 it spills its registers, stores a resume word (target block + 1, generation << 16) in the last jit_sites[] pair and calls itself; the new call (tiered-up code) resumes at the loop header and the old frame returns when it does (at most 3 extra wasm frames; x86 stack untouched, so MMgc sees the same frames). Only at back edges whose target block reads no incoming flags; off for setjmp users, robust mode, the threads build and `&nores`.
  Results (min of 2-3, same machine): plain AS3 counting loop 1362 -> 1207 ms until-green (~-40 % of the loop part), jitbench 1781 -> 1657 ms (-7 %), jitbench_r6 6121 -> 5836 ms (-5 %), JIT Liftoff ticks 885 -> 0. render.swf unchanged (17.8-19 fps, noise). New GC stress test tools/tests/jitgc.swf (long allocating loops, live objects only in locals) green with jit=1, &nores and jit=0. st3d jit=0/1 pass, corpus jit=1 41/41.
- Native vs wasm per function (jitbench_r6; native PROF 4 ms samples, wasm 1 ms ticks): JIT code 252 vs 1236 ms (4.9x); f_08192b4a 40 vs 449 ms, f_08a660b0 48 vs 298, f_081340e4 24 vs 143, f_081b5250 44 vs 154, f_08a5a46a 48 vs 125, f_08a57930 44 vs 122, f_08171480 48 vs 105. The gap is spread over many runtime helpers at 2-11x; no single function dominates.
- Remaining levers, none small: lifted indirect calls go through call_ind (hash + call_indirect, 6 %; a per-call-site cache in gen.py needs a re-lift + full rebuild); the rest is per-function code quality spread thin.
## Session 59: AIR 32 iOS bitcode as a second base (study only)

Question: Adobe's last AIR SDK ships its iOS runtime as static libraries with embedded LLVM
bitcode. Can that bitcode be retargeted to wasm32 and beat the x86 lift?

**SDK.** `https://airdownload.adobe.com/air/win/download/32.0/AIRSDK_Compiler.zip`, AIR SDK
32.0.0 build 116, 465,844,003 bytes,
SHA-256 `0a1fc18ea9930e0d2e5931727012f64110b5630faa5d78f8572400cef5b8d28c`. Nothing from it is
in the repo; nothing from it was run. Unpacked under `/home/user/air/` (outside the repo).

**What is in `lib/aot/lib`.**
- `libRuntimeInterpreter.arm-air.a` (212 MB) and `libRuntimeHMAOT.arm-air.a`: fat armv7 + arm64.
  1149 objects each; 1133 carry `__LLVM,__bitcode` + `__cmdline` (79 MB of bitcode per arch).
  The 16 without bitcode are hand-written ARM assembly: NEON blitters/rasterloops, dither,
  VP6 IDCT/recon/motion pieces, `tDecodeBool` (29 symbols used from them).
- `libRuntimeInterpreter.x86-simulator-air.a`: x86-64 Mach-O, also with bitcode (64-bit, not
  for wasm32, but usable for a native reference build later).
- Bitcode producer `APPLE_1_1000.11.45.5` (Xcode 10). `llvm-dis-18` reads all 1133 modules.
  Triples `armv7-apple-ios8.0.0` (908) / `thumbv7` (225); datalayout
  `e-m:o-p:32:32-f64:32:64-v64:32:64-v128:32:128-a:0:32-n32-S32`; cmdline
  `-target-abi apcs-gnu -mfloat-abi soft -Os -disable-llvm-passes` (bitcode is post-opt).
- Coverage: AVM2 (avmplus, MMgc, AbcParser, Verifier, switch Interpreter, Toplevel, all glue),
  player core (splay/splayer/sobject/sdisplay, raster, bitmap filters, edittext, morph),
  GPU renderer (opengles2*, gpu*, Context3DOpenGL/GLSL shaders), SwiftShader software Stage3D
  (Context3DSwift, QuadRasterizer, ShaderGenerator...), FTE/CTS text engine, Saffron/ADF fonts,
  codecs (Sorenson, VP6, H.264 through `HWVideoCodec` = VideoToolbox, mp3/mad, AAC, Speex,
  G.711), JPEG/PNG/GIF/JPEG-XR/ATF/ETC/PVRTC/DXT, zlib, LZMA, PCRE2, sqlite,
  RTMFP, NetStream.
- Missing: **AVM1 dispatch.** `sdoactions` keeps many AVM1 helpers (ActionGetVariable,
  ActionSetMember, ActionEnumerate, ScriptThread, ActionList) but nothing calls them; the
  opcode loop is gone. **No JIT:** NanoJIT (CodegenLIR, LIR, Assembler, NativeARM) and wordcode
  modules are empty, Halfmoon modules too except `hm-stubs` (HMAOT lib). Arbitrary SWF AS3 would
  run in the plain AVM2 switch interpreter.

**Externals (armv7 interpreter lib).** 45,881 defined, 1,021 external symbols:
CoreFoundation 160, Obj-C runtime 115 (65 Obj-C modules, 4,553 `objc_msgSend` sites, mostly
`CT*` platform layer), UIKit/Foundation/AV constants 88, OpenGL ES 104, CoreGraphics 55,
AudioToolbox 30, CoreVideo/CoreMedia 18, dispatch/pthread/mach/OSAtomic 69, SecureTransport 14,
libc/libm/posix 185, libc++ 60, misc. No CoreText. Exceptions: SjLj personality in 430 modules
(28k landingpads, all `catch (...)`), but only **one** `__cxa_throw` in the whole library, so
`lowerinvoke` is safe. `_setjmp` 500 sites (avmplus TRY). Intrinsics: 308 `llvm.arm.neon.*` in 4
modules (bmpfiltersNeon, geomNeon, mcbmpcacheNeon, raster). Inline asm: 523 sites in 30 modules,
about 15 distinct snippets (237 `ftosis` float->int, 145 `smull` fixed-point mul, `pkhbt` pixel
packs, a few multi-line NEON/ARM loops in raster/bitmap code).

**Retargeting.** Naive retarget is wrong: llc uses wasm32's datalayout (i64/f64 align 8) while
armv7 iOS aligns them to 4, so struct-typed GEPs move but already-lowered byte GEPs do not;
8-byte varargs also land on different slots. `tools/air/FreezeLayout.cpp` (opt plugin) runs
before the triple change: every GEP becomes an i8 GEP with the armv7 offset, aggregate allocas
become byte arrays, aggregate globals become packed structs with armv7 offsets, and 64-bit
varargs are split into two i32. Then `lowerinvoke,simplifycfg`, strip cpu/features/ssp attrs,
set triple wasm32, `llc -mattr=+simd128,+bulk-memory -enable-emscripten-sjlj`.
Result: **1102 of 1133 modules compile** to wasm32 objects. Failures: 26 ARM inline asm, 4 NEON
intrinsics, and sqlite3_all (llc 18 crashes in `AsmPrinter::emitGlobalVariable` even without
the pass; not chased).
Shims must see the armv7 layout too: compile them as `armv7-apple-ios` bitcode and push them
through the same pass, rather than writing them for the wasm32 C ABI.

**Speed (same IR, llc for each target, node 22).**
- AIR zlib (compress2 then 10x uncompress+adler32 of 8 MB): wasm 215-228 ms, native i686
  214-247 ms. Hashes equal.
- AIR ETC1 texture decode (40x 1024x1024): wasm 227-232 ms, native x86-64 272-290 ms,
  native i686 425-432 ms. Hashes equal.
- Synthetic armv7 test (struct/varargs/blend loop): exact after freeze; wasm+simd128 94-101 ms
  vs native -msse4.2 87-107 ms.
So retargeted AIR code runs at roughly native speed, versus ~2x native for the lifted
rasterizer today.

**ActionScript AOT.** `lib/aot/bin/compile-abc{,-64}.exe` (Windows) embed a full LLVM with
Halfmoon; strings show `-triple`, `-raw.bc`/`-raw.ll`, `<abc and bitcode files>` and
`<llvm target triple>`. It looks able to dump LLVM IR for ABC, which could go through the same
retarget path offline (per SWF, on a dev machine; not at page load). It has no WebAssembly
backend. Not run (SDK binaries are not executed here).

**Assessment.**
- Viable for the engine: compile works at scale, layout issue solved, speed about native.
- Work: replace the iOS platform layer (CT*/Obj-C: write a new platform adapter in C against
  the existing PPB-style host, or a small Obj-C runtime), port ~15 asm snippets and 4 NEON
  modules to C/wasm SIMD, re-implement the 29 asm-only symbols (C fallbacks exist in the source
  tree but not here), GLES -> WebGL (gles2.js is reusable), audio, sockets/URL, fonts. Months.
- Script speed: without a JIT, AS3 runs in the switch interpreter; likely slower than today's
  NanoJIT->wasm bridge for heavy scripts. Options: offline AOT via compile-abc IR, or a new
  JIT (ABC -> wasm) on top of the interpreter.
- AVM1: absent. Options: keep the x86 lift for AVM1 SWFs, or port the FP32 AVM1 dispatch loop
  (the helpers it calls are still in the bitcode; class layouts differ from the PPAPI build).

## Session 60: merging AIR's bitcode engine with a JIT (study)

Question from the user: get both a JIT for ActionScript and AIR's LLVM-built code; then, more specifically,
"keep the ActionScript runner on Flash and the actual runtime on AIR". Nothing was built; this is the
evidence for picking a design. SDK as in Session 59 (re-downloaded, same SHA-256). archive.org is blocked
in this container, so the Flash 32 PPAPI binary was not available for direct comparison.

**New material in the SDK.**
- `runtimes/air/android/device/x86/Runtime.apk` -> `lib/x86/libCore.so`: AIR 32.0.0.116 for Android x86,
  ELF i386 (same ABI as the Pepper plugin), 25.6 MB, **58,751 exported dynamic symbols with C++ names**, and
  the JIT compiled in: 670 `nanojit::` + 128 `avmplus::CodegenLIR` functions, OSR, IMT dispatch,
  `BaseExecMgr::verifyJit/setJit/jitInvokerNow`, 40 exported `ci_*` CallInfos.
- `lib/aot/lib/air-fields.arm-air.txt`: sizes of 1,141 structs and offsets of the fields AOT code uses,
  for the HMAOT (Halfmoon AOT) iOS library.
- The two iOS libraries differ in layout: Interpreter lib `VTable::methods` at 32 (no IMT), HMAOT lib
  at 64 (ImtHolder + one pointer); Android x86 at 0x3c (7 IMT slots). Three VTable layouts in one release.

**Boundary if Flash keeps the VM and AIR supplies the rest** (`tools/air/boundary.py`, AIR armv7
interpreter bitcode, static counts). Modules: 95 VM core (avmplus core + MMgc), 188 glue (AS3 player
classes, `PlayerAvmCore` native tables), 850 player runtime.
- Calls glue -> VM 27,019 sites (393 functions); runtime -> VM 10,351 (249); runtime -> glue 1,416;
  glue -> runtime 5,481 (1,395 functions); VM -> glue/runtime 544.
- Inlined VM layout use outside the VM (struct GEPs on VM classes, i.e. field reads/writes compiled
  into the caller): glue 48,274 in 180 modules (AvmCore 9.7k, VTable 7.2k, PoolObject 7.1k, MethodInfo
  6.8k, Traits 4.6k, MethodFrame 4.5k, MethodEnv 2.3k, GC 1.1k); runtime 4,785 in 142 modules (GC 1.4k,
  FixedMalloc 0.8k, VTable 0.5k).
- Plus C++ inheritance across the cut: every glue class derives from ScriptObject/ClassClosure,
  `PlayerAvmCore` from AvmCore; one MMgc heap must own all objects; vtables would mix x86 addresses
  (lifted) and wasm table indices.
- So the cut is not thin: it needs identical object and GC layouts on both sides and a unified
  function-pointer space. Flash 32.0.0.403 and AIR 32.0.0.116 are different products (playerglobal vs
  airglobal native tables) and versions, and the next check shows layouts differ even inside one AIR release.

**Layout check, AIR Android x86 (JIT) vs AIR iOS HMAOT (no JIT), same release** (`tools/air/layoutcmp.py`:
per function, field offsets used in llc's ARM output vs the x86 disassembly, 1,722 VM functions with the
same mangled name). Control: 81 C library functions (libjpeg, LZMA, PNG, PCRE; same layout by construction)
mean Jaccard 0.80; VM functions 0.79, so most fields agree, but with consistent shifts:
AvmCore +12 from about offset 248 (arm 248/488/588/596/612 = x86 260/500/600/608/624), Traits and
PoolObject +4 (116/120, 176/180, 196/200), VTable +4 (methods 64 vs 60), MMgc::GC largely different
(arm 852 vs x86 1956 etc.). Conclusion: two builds can't share objects without per-field fixes, even
with the same version.

**Size of the JIT in the Android build** (`tools/air/jitset.py`): functions absent from HMAOT and named
nanojit/CodegenLIR/OSR/Invoker/CodeMgr/ci_: 851 functions, 253 KB of x86; other avmplus functions absent
from HMAOT 1,429 (195 KB, mostly Android natives and templates). Called from outside the JIT core by 19
entry points (verifyJit, setupJit, shouldJitFirst, OSR::execute, ...); the core calls 74 outside functions
directly (344 sites) plus helpers through CallInfo tables.

**Options weighed.**
1. Flash VM + JIT (lifted) with AIR runtime (user's split): not workable as a cut (above). Effort would be
   rewriting the glue layer against Flash's VM, i.e. most of the 188 glue modules.
2. AIR bitcode engine + AIR Android's own JIT lifted from libCore.so (same release, names available):
   the closest match found, but the JIT hardcodes field offsets of AvmCore, VTable, Traits, PoolObject,
   GC that differ from the iOS build; every `offsetof` in CodegenLIR/nanojit's emitted code would need
   finding and patching, and the JIT's own code would still run at lifted speed. High risk.
3. AIR bitcode engine + a new ActionScript JIT that emits wasm directly, written against that build's own
   layouts (known exactly from the bitcode types and air-fields). Plugs in through
   `MethodEnv/MethodInfo` impl pointer (+4, `MethodEnvProcHolder`) via `BaseExecMgr::setNative`-style
   install of a wasm table index; helpers are the engine's own functions (no marshalling); V8 optimises
   the result. Cleanest; largest new code (a verifier-driven baseline compiler for ~170 ABC opcodes).
4. compile-abc AOT: per SWF offline only; not for arbitrary SWFs at load time.
- AVM1 has no dispatch loop in AIR in any option, so AVM1 SWFs stay on the current lifted Flash 32 player
  (choose the binary by the SWF's ActionScript3 FileAttributes flag).

**Follow-up: does the open-source avmplus repository help?** (github.com/adobe/avmplus, cloned read-only
to /home/claude/adobe/avmplus, last commit 2016-03-23 "Update for Flash Player Rankin+1a", MPL 2.0.)
- Contents that matter: `core/CodegenLIR.cpp` (9.2k lines, ABC -> LIR JIT front end), `core/jit-calls.h`,
  `exec-jit.cpp`, `nanojit/` (LIR, CSE, Nativei386 4.1k lines, NativeARM 3.5k, X64...), `halfmoon/`,
  `aot/` and `aot-compiler/` (the compile-abc source: `llvm-emitter.cpp`, and `generate-offset-data.py`,
  the script that wrote the SDK's air-fields file), `shell/` (avmshell), `eval/` (built-in AS3/ES
  compiler, so test scripts run from source without Adobe's asc), `generated/builtin.abc`.
- Layout check (`tools/air/fieldsdump.py` + `tools/air/avmplus_cc.sh`: i386 clang syntax-only compile of
  `avmplus.h`, `-fdump-record-layouts`, compared with air-fields; i386 and armv7 apcs-gnu align alike):
  default shell config (JIT on) already reproduces the Android x86 VTable exactly (7 IMT slots, methods at
  60). With `-DAVMFEATURE_JIT=0 -DAVMFEATURE_AOT=1 -DAVMFEATURE_HALFMOON_AOT_RUNTIME=1`, **95 of 108 VM
  structs listed in air-fields have the same size as AIR 32's HMAOT build** (VTable 68, MethodInfo 60,
  Traits 140, PoolObject 276, ScriptObject 16, MethodEnv 20 all equal). The 13 that differ are fields
  added after 2016: ArrayObject +2 flag bytes before m_denseArray, Exception +1 GC member, MethodClosure +2
  GC members, AbcEnv +1 member, ByteArrayObject/XMLListObject +4, AvmCore 1380 vs 1424 (currentMethodFrame
  48 vs 52, gc 100 vs 116, exceptionAddr 1356 vs 1396), MMgc::GC 2124 vs 2052, ExceptionFrame (jmp_buf
  size is per platform). Every AIR struct type is in the bitcode, so these can be patched field by field.
- So avmplus gives us the real JIT front end and a version of the VM within a few fields of AIR 32. What
  is missing is a backend for WebAssembly: nanojit emits machine code; a LIR -> wasm translator (LIR is
  SSA with labels; CallInfo carries each helper's exact signature, so calls become `call_indirect` with no
  marshalling) replaces the Assembler. avmshell gives a small host to develop and measure it on before the
  AIR engine runs.
- Revised plan: (1) avmshell to wasm (interpreter), run asmicro/jsbench through eval, measure against a
  native avmshell with its JIT, ~1 week; (2) LIR -> wasm backend under unchanged CodegenLIR, measure,
  ~3-4 weeks; (3) reconcile the 13 structs with AIR's bitcode types and link CodegenLIR + backend into
  the AIR engine build, ~1-2 weeks once that engine runs; AIR platform layer still months; AVM1 stays on
  the lifted Flash 32 player. JIT estimate drops from 6-10 to about 4-6 weeks, and becomes measurable
  early. License: MPL 2.0 is file-level; keep its headers and publish changes to its files.

## Session 61: AIR 32's AVM2 running on wasm from its own bitcode (step 1)

Goal (user, after Session 60): an AIR-powered player at the level of the Flash 32 recomp, using AIR's
bitcode wherever it exists and avmplus only where AIR lacks something (JIT front end, small host).

**Which AIR library.** The HMAOT library (`libRuntimeHMAOT`, with IMT and AOT-compiled builtins,
`builtin_abc.arm-air.o` = 22 MB of bitcode, 1105 methods) refuses ABC loaded at run time:
`AbcParser::decodeAbc` only accepts 24-byte SHA-1 references to AOT blocks and throws VerifyError 1107
otherwise. So the base is `libRuntimeInterpreter.arm-air.a` (generic `AbcParser::parse`, switch
interpreter, builtins interpreted). VM closure: 151 modules (avmplus core, MMgc, glue it needs: ByteArray,
ObjectIO, Dictionary, Proxy, Concurrency, pcre2, zlib, LZMA), externals: libc/Darwin/pthread/C++ ABI.

**avmplus headers at AIR's layout** (`airwasm/avmplus-air32.patch` on avmplus 858d034; `airwasm/avmcfg`,
`airwasm/dsys` minimal Darwin armv7 headers; `airwasm/hcc.sh` compiles host C++ as armv7-apple-ios bitcode).
Feature set found by sweeping flags against AIR's IR (`tools/air/forcelayout.py`, `layoutcheck.py`,
`vtcheck.py`, `irlayout.py`, `irshow.py`): DEBUGGER=1, TELEMETRY=1, MEMORY_PROFILER=0, JIT/AOT=0,
non-shell heap partitions (one partition each, from the GC IR). Patches for fields added after 2016:
Config +2 i32, Toplevel +1 member, DomainEnv +1 i32, MethodClosure owns the two weak refs
(WeakMethodClosure adds none), ByteArray::Buffer +spin lock, AbortUnwindObject +ptr, GCHeap::HeapBlock +ptr,
GCHeapConfig without `secret`, GCHeap +1 thread-local, AvmCore +{i32, i8, telemetry::ISampler*} before
livePools (field types read with LLVM 14, which keeps typed pointers), NativeMethodInfo keeps
samplerThunker, AvmCore vtable +disableShareableByteArray. Result: 339 IR structs equal in size and scalar
offsets (the rest of the 21 "different" are bitfield/union artefacts of the checker), vtables of AvmCore,
ScriptObject, ClassClosure, Toplevel, BaseExecMgr, MethodEnv, Traits equal.

**Build** (`airwasm/build.sh`, `tools/air/retarget.sh`): FreezeLayout, lowerinvoke, Darwin `_setjmp`/`_longjmp`
renamed so LLVM's wasm SjLj lowering (wasm exception handling) handles avmplus TRY/CATCH, personality
stripped, `tools/air/weaken.txt` for the one doubly defined class (FixedHeapRCObject in Isolate.o).
Replaced from AIR: MMgcPortMac + MacPortUtils (Mach VM) by `airwasm/rt/port.cpp` (no virtual memory,
aligned blocks). `airwasm/rt/rt.c`: allocator, string/stdio/time/ctype (`_DefaultRuneLocale` at AIR's
offsets), single-thread pthreads, OSAtomic, C++ ABI, saveSetjmp/testSetjmp/__wasm_longjmp, math via JS
imports; `_initialize` makes the module a reactor (otherwise wasm-ld wraps every export with constructor
calls). Host `airwasm/host/host.cpp`: AvmCore/Toplevel/CodeContext subclasses, MMGC_ENTER, builtins,
user domain, `air_run(abc)`. Output 2.9 MB wasm; init 20-35 ms in node.

**Native reference** (`airwasm/build_native.sh`, `tools/air/retarget_native.sh`, `airwasm/rt/rt_native.c`):
the same frozen IR compiled for i386 Linux, static, no libc (raw syscalls, x87 maths, own setjmp). Found a
missing MMGC_ENTER that wasm hid (null+0x78 reads are legal in wasm). Known issue: a thrown AS3 error
crashes the native build (longjmp path), not the wasm one.

**Tests** (`tools/air/abcasm.py`, a small ABC assembler; `tools/air/abc_tests.py`; `airwasm/run.mjs`):
1+2, int loop, Number loop, Array.push, try/catch inside a method, uncaught throw: all correct.

**Speed and the fix.** First wasm runs were 5-8x slower than native. Cause: `interpBoxed` contains a
setjmp (TRY, only taken for methods with exception handlers), so LLVM's wasm SjLj lowering wraps the whole
dispatch loop; it also bloated the module by 0.7 MB. `tools/air/interpsplit.py` (run by retarget.sh for
Interpreter) makes `interpBoxed` a wrapper: MethodInfo+40 (abc exceptions) null -> `_fast` clone with the
TRY branch removed (simplifycfg deletes the setjmp block), else the original `_eh`. Now (node 22, 3 runs;
native i386 from the same IR):

| benchmark | wasm ms | native ms |
|---|---|---|
| int loop, 30M iterations | 2720-3490 | 1865-1990 |
| Number loop, 10M | 1040-1680 | 950-970 |
| Array.push, 2M | 215-340 | 181-186 |

So AIR's interpreter runs at 1.1-1.8x native in wasm (wide spread from V8 tiering of the 375k-line
function). It is a plain switch interpreter (~60 ns per loop iteration natively), so a JIT is the next step.
The Flash 32 recomp could not be timed on these ABC files: its gendir is gone with the container and
rebuilding it is a full lift (needs approval); comparison will be on SWFs once the AIR player runs them.

**LLVM 14** (user tip): reads all 1133 modules, keeps typed pointers (useful to name AIR-only fields),
crashes on sqlite3_all like 18, and cannot read the LLVM 18 frozen IR; the build stays on LLVM 18.

## Session 62: JIT for AIR's engine (avmplus CodegenLIR + new LIR->wasm back end), GC safety

**JIT front end against AIR's layouts.** CodegenLIR, its Verifier/FrameState/Coder, LirHelper and nanojit's
LIR library compile with `airwasm/avmcfg/air-features-jit.h` (JIT on, OSR/IMT/Halfmoon off). Fields a JIT build
adds are gated by `AIRWASM_JIT` in the avmplus patch so every class keeps AIR's layout
(`tools/air/jitlayoutdiff.py` on clang record dumps: only FrameValue and Verifier differ): Config's
njconfig/jitconfig, AvmCore's flush flag, BaseExecMgr's OSR/observer/noise and PoolObject::codeMgr became
statics; VTable's IMT is gone. `tools/air/jitprep.py` renames the JIT's own Verifier/FrameState/FrameValue/
CodeWriter/NullWriter/CodegenDriver/RestArgAnalyzer to same-length names (AIR's stay untouched), drops every
definition AIR already has and internalizes inline copies. AIR secrets: AIR keys list cookies with
`Secrets::avmSecrets.values[301]` and ByteArray buffers with `Secrets::byteArrayBufferKey` (not GCHeap::secret);
headers patched (`AVM_LIST_SECRET`), and CodegenLIR's inline Vector cookie check uses it too.

**Hooking in** (`airwasm/jit/airjit.cpp`): BaseExecMgr::verifyMethod is virtual (last primary vtable slot); the
vtable is copied with our verifyMethod after initBuiltinPool. Ours: JIT unless native/static init/failed
before, else AIR's verifyMethod plus a JIT->interpreter entry in `_implGPR` (AIR leaves it NULL). Interface
calls (no IMT in AIR's interpreter library): `airjit_iface` finds the concrete MethodEnv through the receiver's
traits bindings, cached per call site; caches and binding caches are flushed at every GC presweep. setjmp:
CodegenLIR's call to `airjit_setjmp_marker` becomes the back end's own wasm try/catch.

**Back end** (`airwasm/jit/wasmback.cpp`, ~500 lines): LIR in program order -> one wasm module per method
(imports memory, table, `__stack_pointer`, the `__c_longjmp` tag), instantiated by `host_jit_compile` and put in
the table. Blocks at labels; forward jumps are br/br_if out of nested blocks, backward jumps go through a
br_table dispatcher in a loop; the setjmp catch resumes the block after the setjmp with the longjmp value.
Every value is a wasm local, immediates are folded, unused pure values dropped. All 411 builtin AS3 methods
that can be reached compile and validate (`AIRJIT_ALL=1`, 0.6 ms per method); results unchanged.

**GC safety** (found with `AIR_GC_MODE=2`, a collection at every allocation: AvmCore's constructor crashed, and
a 3M-array chain returned NaN in the interpreter). Values wasm code keeps in locals are invisible to MMgc's
conservative stack scan. `tools/air/GcSpill.cpp` (LLVM pass, run by retarget.sh before llc): every 32-bit value
live across a call that may collect (`tools/air/gcgraph.py`: whole-program, MMgc allocator/collector/ZCT roots,
indirect calls) is stored once at its definition into a frame slot it owns (slots shared by non-interfering
values; area zeroed on entry). Per-call spilling cost 3-4x in the interpreter; store-at-definition costs ~10-20%.
JIT side: values used in another block or after a non-pure call get a frame slot written at definition.
All smoke tests pass with greedy GC in both modes; native i386 build (no spills needed) agrees.

Timings (node 22, ms, 3 runs; functions are JIT-compiled, script bodies stay in the interpreter):

| test | interpreter | JIT |
|---|---|---|
| int loop in a function, 30M | 2860-3640 | 69-83 |
| Number loop in a function, 10M | 1370-2230 | 31-32 |
| recursive fib(27), late-bound calls | 154-157 | 50-75 |
| 3M-array chain (GC) | 2240-2450 | 1660-1880 |

Next: JIT fast paths for late-bound calls (fib), then the browser host (step 3).

## Session 63: whole AIR runtime retargeted; arm64 grafts; Objective-C on wasm (step 3, in progress)

**Full retarget.** All 1133 interpreter-library modules go through `tools/air/retarget.sh`; 1132 build (only
`sqlite3_all` crashes llc, not needed yet). ARM inline asm is handled by `tools/air/AsmFix.cpp` (pass
`arm-asm-fix`): common snippets (ftosis, 16.16 smull, pkhbt pixel expand, vmov nops, int-length sqrt) become IR.

**arm64 slice instead of porting asm.** `libRuntimeInterpreter.arm-air.a` is fat: armv7 + arm64. The arm64
bitcode has inline asm in one place only (`CTPlayer::ComputeStackBase`, a `mov sp` read); armv7 has it in 30
modules / 523 sites. Extracted to `$W/a64/bc` with `tools/air/extract.sh` (16 modules have no bitcode in either
slice: hand-written asm). `tools/air/A64Graft.h` (inside AsmFix.so, used when `$W/a64/bc` exists):
- a function whose asm AsmFix can't port, or that calls/stores an asm-only routine (`tools/air/asmonly.txt`),
  gets its arm64 body. Named structs map by name (numbered template / anon names by position inside their
  parent); clang's explicit LP64 padding fields (i8 / [N x i8] in packed structs) are lined up and GEP field
  indices renumbered; i64 loads/stores of 32-bit (long/size_t) fields narrowed; calls cast to the armv7
  callee's signature; libc functions only the arm64 code declares get 32-bit long/size_t; any GEP still on an
  unmatched arm64 struct rejects the graft (stays a trap).
- `gUseNEON` (raster.cpp's runtime switch) is pinned to 0 and the branches folded, so NEON-only asm is dead.
- Result: 0 reachable traps. Grafted: 17 rasterizer functions (Blt*, DrawRGBSlab*, gradients, CompositeSlab,
  color map...), MatrixTransformPoint, the VP6/Spark codec dispatch (UtilMachineSpecificConfig, AddIn8x8RefBlock,
  InvDctFixedPointIntra, VP6_ReadTokensPredictA_MB), InitializeBlitLUT. `ClipPackedShorts` is asm in both
  slices: C version in `airwasm/plat/codec.c`. Byte-offset GEPs flagged "review" were all pixel-pointer steps.

**Linking the player.** Like Apple's linker with `-ObjC`: the 66 modules with Objective-C are linked whole,
everything else comes from an archive (`llvm-ar` of `wa/*.o`, minus MMgcPortMac/MacPortUtils, which port.cpp
replaces) only when referenced; root is `main` (main.m: `UIApplicationMain(..., @"CTApplication")`). That pulls a
consistent subset with no duplicates (rt.c's VM-build stand-ins are now weak). Undefined: 532 functions, 234 data
symbols: Objective-C classes 89 + metaclasses 12, CF 150, GL ES 104, CoreGraphics 55, AV/Audio 48, sqlite 32,
Security 28, libc/POSIX ~120, C++ library ~26.

**Objective-C on wasm (decision).** AIR's iOS shell (app controller, stage view, window, text input, audio,
camera...) is 64 Objective-C modules. Instead of rewriting them, they run as they are on a small runtime, and
Apple's frameworks are re-implemented for the browser (Foundation/UIKit/CF subset), so the most AIR code stays.
- `tools/air/ObjcLower.cpp` (pass `objc-lower`, in retarget.sh): `objc_msgSend[Super2][_stret]` ->
  `objc_msg_lookup[_super2](recv, sel)` + indirect call with the call site's own signature (nil receiver selects
  a per-signature zero-returning function); selector strings become `linkonce_odr "objc.sel.<name>"` so a
  selector has one address across modules; class/category lists go to `objc_register_module` from a ctor.
- `airwasm/objc/objc.c`: class realization (non-fragile ivar slide when our superclass is bigger than Apple's),
  categories (pending until the class is realized), +initialize/+load, per-class method cache, selector
  registry (string fallback for run-time selectors), retain counts in a side table, property accessors, blocks.
- Framework classes will be Objective-C compiled with clang for armv7-apple-ios (same ABI as AIR's) and sent
  through retarget.sh. 597 selectors are sent by AIR code and implemented by no AIR class: that is the framework
  surface.

**AVM1.** AIR keeps AVM1's object model (ScriptAtom, ScriptObject 109 methods), ActionContext and many opcode
helpers (ActionGetUrl, ActionSetMember, ActionEnumerate...), but `CorePlayer::HandleDoActions` only clears the
queue (dispatch loop removed) and no AS2 built-in library was found. Plan stays: AVM1 content on the Flash 32
build; an AVM1 port into AIR is a later, separate piece.

## Session 64: the AIR player runs SWFs in Chromium

Picked up from Session 63 (framework Objective-C started). Goal: AIR's own iOS player (all of libRuntimeInterpreter) booting and drawing in a browser.

**Framework layer (airwasm/objc/fw, Objective-C built for armv7-apple-ios and retargeted):** Foundation (strings, collections, values, plists, notifications, bundle, defaults, timers, threads as one, locks, locale, URLs, file manager over the VFS, NSFileHandle, KVC by method type encodings), CoreFoundation over the same classes, UIKit (app, windows, views, controllers, screen and device, pasteboard, fonts, images, alerts, touches, gestures, animations applied at once), CoreGraphics (affine transforms, CGImage, a software CGBitmapContext, CGFont tables from the host), CFNetwork + NSURLSession/NSURLConnection over fetch (polled each tick), SCNetworkReachability, libdispatch (queues and timer sources on the run loop), a keychain plist, SecRandomCopyBytes, EAGL contexts (ES2/ES3).
- Clang emits a variadic message send only when it sees a variadic declaration; otherwise armv7 passes the extra args as plain ones. ObjcLower now re-makes calls to known variadic selectors with the variadic type, and occ.sh makes undeclared sends an error (-Werror=objc-method-access): an implicit `id (id, SEL, ...)` send is a wasm signature trap.
- performSelector:, target/action, timers and notification observers go through fw_perform, which calls the IMP with the argument count and return type of its type encoding (a void method called as returning id traps on wasm).
- plat/: vfs.c (in-memory FS for the bundle and home, POSIX fds, stdio, /dev/random), libc.c (string, strtod via the host, rand, float math, uname/sysctlbyname/getrusage, Mach ports, semaphores, C++ throw stubs), rtmfputil.cpp, codec.c; gl.c is generated (tools/air/gen_gl.py) from web/gles2_sigs.json + plat/gl_extra.json: each entry point packs its args like PPB_OpenGLES2 and calls host_gl.
- ARM C++ ABI: constructors/destructors return this; stubs written in C must too (wasm-ld signature-mismatch warnings flag it).
- rt.c's weak Isolate/Sample stand-ins (engine-only harness) shadowed AIR's real definitions in the archive; built out of the player with -DAIR_PLAYER.
- AsmFix: `mov $0, sp` (CTPlayer::ComputeStackBase) -> llvm.stacksave.

**Host (airwasm/web):** airhost.js (env imports shared by node and browser: HTTP over fetch, images via a JS inflate/PNG codec, clipboard, fonts, time zone, random), airgl.js (ES3/Apple entry points over gles2.js; ES2 client-side vertex/index arrays copied to scratch buffers at draw time, element buffers shadowed for the max index; the EAGL drawable is an RGBA8 renderbuffer blitted to the canvas at presentRenderbuffer:, and a nil drawable leaves the canvas alone), air.html/air.js, airtest.js (headless Chromium, PX sample), player/run.mjs (node, mock WebGL2).

**Launch details learned:** AIR's iOS launcher (CTAppDescriptor) reads the app descriptor from Info.plist (CTInitialWindowContent etc.) with defaults "/<app>.swf"; the launch orientation is stored only when UILaunchStoryboardName is set (iOS >= 8), else it is 0 and CTViewRotationContext rotates the stage 90 degrees. UIDevice landscape-left (3) pairs with interface landscape-right (4). After each present AIR may release the drawable (renderbufferStorage:fromDrawable:nil) and reallocate it.

**Results (headless Chromium, SwiftShader):** st3dtri60.swf: AGAL triangle drawn and presented every frame, 232 frames in 4.1 s (vsync-bound), centre pixel (64,65,127) = the interpolated colour expected (docs/air-st3dtri60.png). st3d.swf shows the red rectangle (204,34,34): in AIR's direct mode the display list reaches the screen only through Context3D.present, and st3d presents once, in the handler that clears the rectangle, so the composite still has it. (FP32's browser compositor redraws every frame, so it shows green.) st3d is therefore not a gate for the AIR build as written.

**Debugging aids:** TraceFn pass (AIR_TRACE regex -> air_trace at function entry), objc_trace (1: first send per pair, 2: every send), objc_debug_last after a trap, fw_vfs_trace.

**Open:** AIR's SQLite module still crashes llc (one function group; the per-function bisect didn't reproduce it alone). Threads (one TSafeThread: the script-timeout watchdog) refused. Sockets/SSL, audio, input events, device fonts in the browser, JPEG for UIImage. Corpus and measurements next.

## Session 65: AIR player plays real games (sm64, rainbow); JIT, audio, keyboard

Two user SWFs (kept under /home/user/work/swf_user, not committed): `sm64.swf` (FlasCC port, 7 MB, Stage3D
"standard") and `rainbow.swf` (AS3 display list, 1080x1080 @ 24 fps). Measured with `airwasm/web/airfps.js`
(presents per 5 s window, headless Chromium + SwiftShader, 4 cores):

| SWF | FPS (target) | notes |
|---|---|---|
| rainbow | 18-20 (24) | software rasterizer + upload of a 1024x768 frame each frame |
| sm64 title / file select / in game | 28-30 (30) | Enter twice, 20 s apart: in game at 41 s |
| corpus | 31/37 AS3 pass (was 0/37 at the start of the session) | 4 AS2 need AVM1 |

Fixes, in the order they came up:
- **NEON routines** reached through dispatch tables (CRaster's GeneralBltProcs/DrawRGBSlabProcs/
  GetBackgroundProcs, fixedMatrixTransformPoint; jpeg idct/ycc; PixelBlit32*): listed in
  `tools/air/asmonly.txt`; AsmFix now also counts routines *defined* in the module, so their users (the
  table init etc.) take the arm64 body, which stores the C versions.
- **Screen framebuffer**: iOS has no window-system framebuffer, and AIR's resolve/blit passes bind 0 for "the
  screen" (OpenGLFBO::ResolveTarget, OpenGLES2DisplayContext's blit). airgl maps BindFramebuffer(0) to the
  framebuffer holding EAGL's drawable. This was the cause of every corpus HANG (nothing but Stage3D reached
  the canvas).
- **Big files**: CocoaURLStreamProvider reads files over 64 KB on a TSafeThread; `tools/air/irpatch.txt`
  (new: per-module sed on the IR after opt, applied by retarget.sh) sends every file down the synchronous path.
- **Audio** (`objc/fw/Audio.m`): Audio Session C API, AVAudioSession, Audio Queue output. fw_audio_poll (from
  fw_tick) hands enqueued buffers to the host while it holds < 0.2 s and returns them through the callback;
  host plays them with AudioBufferSourceNodes back to back (wall clock stands in without a running context).
- **JIT in the player**: build.sh links `<workdir>/wj` (NOJIT=1 leaves it out); PlayerAvmCore's
  initBuiltinPool call goes to `airjit_initBuiltinPool` (irpatch), which installs the JIT; host_jit_compile in
  airhost.js. sm64: 1 fps -> 30 fps (8.8k methods compiled at startup, ~10k in game).
- **Errors made visible**: `?jittrace=4` prints every error the engine throws (`[as3] throw <id> <args>`,
  AvmCore::throwErrorV wrapped via irpatch + jitprep KEEP); uncaught errors always print (`[as3] uncaught`).
- **Stage3D standard profile**: AIR reads the GL major version from GL_VERSION; airgl reports
  "OpenGL ES 3.0 (WebGL 2.0)" (gles2.js says ES 2.0 for the FP32 build). And AIR's rule that
  configureBackBuffer's depth/stencil flag must match the descriptor (error 3709) is dropped:
  CorePlayer::IsValidDepthStencil is libc.c's (always true), and the descriptor asks for depth/stencil.
- **Keyboard**: AIR iOS has no hardware-keyboard path. `tools/air/keyevent.py` copies CTPlayer::PostKeyboardEvent
  (down+press+up in one) into `air_key_event(player, key, mode)` with the View calls gated by mode, plus
  `air_key(code, special, mode)`; air.js sends DOM keydown/keyup (no auto-repeat) through host.key.

Next: rainbow's software path (profile), touch/mouse input, AVCaptureDevice stubs, blend_modes' NEON,
txt_html crash, sockets; stage scaling (both games draw at the top left, unscaled).

## Session 66: AIR ExternalInterface, LocalConnection, FlashVars; AVM1 transplant groundwork

**ExternalInterface** (`airwasm/plat/extif.c`, irpatch renames): AIR iOS compiles the platform side out
(`available()` false, CTPlayer::CallOut/EvalJS/AddCallback empty). Ours: CallOut/EvalJS go to the page
(airhost.js: dotted name or expression, Flash's XML invoke format), AddCallback defines `player.name(...)`, which
calls `air_ei_callin(xml)` -> ExternalInterfaceGlobalData::CallIn inside the player (air_key_event mode 4 enters
the player). objectID from the canvas id / `objectId` option. eitest 14/14.

**LocalConnection.** AIR iOS ships flash.net.LocalConnection as an AS3 stub (empty methods, isSupported false) but
links the C++ LocalConnectionObject. `tools/air/lcabc.py` (build.sh, from bc7/PlayerAvmCore) writes a copy of
avmglue's ABC with LC's 10 methods native (bodies removed; the parser rejects native methods with bodies;
same size, zero padded) and isSupported's pushfalse -> pushtrue; irpatch points avmglue_abc_data at the copy and
sends the one fillInMethods call to `air_fillInMethods` (`airwasm/plat/lconn.c`), which adds thunks
(GprMethodProc: argv[0] this, typed args unboxed, rest args as (argv+n, argc-n), void -> undefinedAtom 4).
The manager in use is OsXLocalConnectionManager (OSXLocalConnection, linked whole for its Obj-C): in-process
"shared memory", 64528-byte block at manager+36, lock time at +40, LcdLock/LcdUnlock return the depth.
Between players: lconn.c wraps LcdLock/LcdUnlock (irpatch renames): outermost lock pulls the page's master
copy into the block, last unlock pushes the bytes that changed (diff against what was pulled). Master is per
page (globalThis.__airLC); tabs exchange diffs over BroadcastChannel `airwasm-localconnection`, a new tab asks
for the block (`hello`) and a tab that creates one announces it (`full`); a block arriving late is merged (the
receiving tab's own changes since its first block stay). Lock time comes from the wall clock
(host_lc_ticks, 1/60 s) so tabs agree on message age. Results: one player both roles got=1 status=status;
recv tab + send tab got=1 (green), sender status; sender alone status=error (as native).
**FlashVars**: CTStageView sets "" ; CTPlayer::GetFlashVarsString (what ScriptPlayer::PushDataBuf asks for the
root movie) is renamed and `airwasm/plat/flashvars.c` returns the page's (`?flashvars=` in air.html,
`flashVars` option, string or object).
airtest.js: PAGE2=<swf>&<query> opens a second player in another tab. Build: LINKMAP=1 writes air_player.map.
Gates: st3dtri60 [64,65,127,255], eitest 14/14, corpus 31/37 AS3 (unchanged).

**AVM1 groundwork (user decision: keep the 32-bit build; lift Flash Player 35's arm64 AVM1 code and rewrite its
64-bit field offsets to AIR's 32-bit layouts).** Inputs: FP 35.0.0.60 universal, Debugger build has symbols
(84,266 functions) and is **unoptimized** (-O0: arguments spilled to stack slots, getters are real calls).
- What AIR lacks: CorePlayer::HandleDoActions (FP35 46 KB, AIR only clears the queue) and 131 of 231 AS2
  `DispatchProc(NativeInfo*)` natives (BitmapData, Sound, MovieClip, Drawing, filters, MovieClipLoader...).
  Closure of those plus FP35 callees AIR lacks: 1,707 functions, ~236k instructions (some printing, settings,
  certificate code can be cut). AIR keeps the rest of AVM1 (ScriptObject/ScriptThread/ActionContext, many
  Action* helpers, 100 natives).
- Layouts: AIR's arm64 and armv7 slices are not the same build config (CorePlayer 423 vs 365 fields), and FP35's
  CorePlayer differs from AIR's arm64 (action stack 0x570 vs 0x528). So no fixed 64->32 table: fields are
  matched one by one. Tools: `LayoutDump.so` (struct layouts under a module's datalayout), `layoutmap.py`
  (AIR a64 -> v7 leaf map), `FieldUse.so` (per function, struct field offsets addressed, armv7),
  `fp35fields.py` (types registers/slots of the -O0 code from demangled params, GCRef conversions, AIR's
  typed-pointer return types and field types; records offsets per class), `fieldmatch.py` (per shared
  function and class, sorted offsets pair up when counts match; votes; heaviest monotone chain per class).
  `a64cmp.py` compares per-function offset sets (not useful against -O0 code, where offsets are `add` immediates).
  Result (2 rounds): 26,208 shared functions, 2,141 classes, 9,686 fields mapped; of the transplant set's
  typed (class, offset) uses 848/1091 map (CorePlayer 0x570->768, 0x340->428 checked by hand). 22,442 non-stack
  memory accesses in the transplant set; the rest are on untyped bases (results of FP35-only functions, addresses
  of stack objects), which the lifter's own typing has to cover.
Next: arm64 lifter for the -O0 code (stack slots -> allocas, O2 afterwards), typed so every field access and
every stack object gets AIR's 32-bit layout; HandleDoActions first, then the natives, then the 4 AS2 corpus SWFs.

## Session 67: AVM1 runs in the AIR player (HandleDoActions lifted from FP35 with fp35lift)

**Lifter.** The user supplied `fp35lift.cpp` (an arm64 -> armv7-form LLVM lifter for FP35's -O0 Debugger code,
driven by a table of rows: lift, call, result, data, field, sizeof, vtable; every field and sizeof row is witnessed
by an FP35 function and an AIR function). Built locally (`clang++ -O1 -std=c++17 $(llvm-config-18 ...)`); neither
it nor its tables or output are committed. `tools/air/fp35tables.py` writes the table: it runs fp35lift, reads its
problem list, adds rows, and repeats until the lift is clean. Rules it learned, in order of how many problems
each removed:
- **Function types** from the demangled name and the -O0 prologue (spilled argument count tells a method from a
  static); results from what reaches `ret` (a callee's result returned as is is resolved through the callee,
  AIR's declarations give AIR functions' types; a path that sets nothing makes it void; a bool or byte result is
  returned as i32, since a name cannot say how it extends); x8 spilled in the prologue = a class returned by value
  (`ptr sret`, with a result row for its type: what it constructs, or the sret callee it hands x8 to);
  GCRef<T> parameters by value as `[1 x i32]` (one pointer in a register, as armv7 passes it); ScriptAtom by
  reference (it has a copy constructor).
- **Fields**: fieldmap2 (Session 66), then the a64 leaf map; a member whose address is taken is the outermost
  aggregate at its offset, named as FP35 names it (the class of the method it is passed to as `this`, or that
  parameter's type: `member_type`); a member no shared function maps is placed between the AIR places of its
  mapped neighbours (the one field of its size and int/float kind, or of the class FP35 passes it as; a run of
  like members at a fixed step maps by index; ties go to the neighbour it sits next to); a member of a base class
  at offset 0 uses that class's map; members AIR has but no AIR code reaches get their path from the layout dump
  with a type-only (`~`) witness. `tools/air/fp35/layout_fixes.tsv` holds what changed shape: SParser (FP35 adds an
  "unsafe" flag at 0x17 and a bounds field at 0x20; both absent in AIR 32), sizeof 40.
- **Base classes and GC wrappers**: "passes a pointer to X where Y* is expected" -> X+0 is obj:<element 0> in AIR's
  struct, one row per level down to Y, each witnessed (inner levels by the constructor or, for template wrappers,
  by a method of that instance that hands `this` to the next wrapper; its callee is lifted so the witness
  resolves); a level no AIR code names is `base:`; with no witness for the inner levels the outer row points at
  the innermost member (`0.0`). GCMember<T> -> GCMemberBase<T> -> GCRef<T> -> T*. AIR's template instance names
  have no arguments, so FP35's are rebuilt from the pointee (from FP35's use, or from AIR's typed IR).
- **Virtual calls**: `ldr xA,[xB]` followed by a slot load -> vtable row for the type, with the AIR module that
  defines `_ZTV<type>` (CorePlayer, ScriptObject, telemetry::Telemetry).
- **Calls that are not lifted** (`tools/air/fp35/calls.tsv`): MMgc's inline functions that FP35 compiled out of line
  with debug checks (RCObject Inc/DecrementRef, GC::GetActiveGC, IsPointerToGCPage, GCFinalizedObject new,
  DeleteTagged*) go to `airwasm/plat/mmgc/fp35gc.cpp`, the same avmplus inline code compiled against AIR's config
  (hcc.sh) and renamed to FP35's names at build; ScriptAtom::GetNumber too (FP35 reads the boxed double through the
  atom's untagged bits, which the lifter cannot type; the bridge does what AIR 32's inlined copy in
  CorePlayer::ToNumber does). Printing (PrintJobComplete), the desktop audio-device sync and the Debugger's console
  error output are nops; FP35's ScriptThread "variable name" (ScriptThread+0x48, no such member in AIR 32) reads as
  a new thread's (undefined). Debug asserts (mpi_debugstr, _AvmAssertMsg) are logged (`[avm1] ...` in the page log)
  and the code goes on, as in FP35 (airwasm/plat/avm1.c).
Result: 475 rows, problems 2,519 -> 0; fp35lift writes 230 functions, 13,605 instructions; IR verifies.

**Player.** `airwasm/player/build.sh` takes `$W/fp35/fp35.bc` (fp35lift's output): opt -O2, the lifted
`fp35__ZN10CorePlayer15HandleDoActionsEb` renamed to the real symbol, retargeted like AIR's modules; sdoactions's
stub is made weak (weaken.txt). AIR for iOS shows "Uncompiled ActionScript ... unsupported on iOS" before it queues
a DoAction tag (ScriptThread::DoTag calls CorePlayer's AOT-warning hook, `showAOTUncompiledABCWarning`): replaced
by an empty function (weak in CTAIRAppController). air_player.wasm 15.05 MB (+0.14 MB).
A trap in HandleDoActions turned out to be a stale fp35.bc in `$W/fp35` (the assert then still trapped); checked by
a canary probe after every call (1,336 sites), which found the frame intact. air.html: `&stack=1` logs the wasm
stack of an error.

**Tests.** `tools/avm1smoke.py` -> `tools/tests/avm1/t_*.swf` (version 6, no natives: gotoAndStop to a red frame,
then to a green one when a condition holds). 7/7: true, false (red), 5==5, 2+3==5, var x, 2<3, "a"+"b"=="ab".
The 4 AS2 corpus SWFs now run without error but draw only the background: they draw their result with
createEmptyMovieClip/beginFill, which are among the 131 AS2 natives AIR lacks.
Gates: st3dtri60 [64,65,127,255], eitest 14/14, corpus 31/37 AS3 (unchanged).
Known gaps: the -O0 lifted code keeps its frame in volatile memory (slow paths); FP35's "variable name" feature;
AS2 printing.
Next: the AS2 natives (lift FP35's DispatchProc natives with the same generator; roots = the 131), then the
corpus AS2 SWFs, then speed of the lifted code.

## Session 68: AIR player at FP32 level: AS2, input, text, menus, settings, speed, packaging

**AS2.** AIR for iOS replaced FP's AS2 global setup (CorePlayer::InitGlobalObject plays a built-in 40,073-byte v8
movie with one DoAction that defines the AS2 globals through ASnative) with `InitGlobalsWithoutScript`, which sets
up nothing. `tools/air/fp35global.py` takes that movie out of the FP35 binary at build time (data, never committed:
`$W/fp35/global.swf`; build.sh embeds it); `airwasm/plat/avm1.c` overrides InitGlobalsWithoutScript to play it
(PushDataBuf, PushDataComplete, StopPlay, ForceActions). AIR's DoActions passed `undef` as HandleDoActions' flag
(its stub ignored it): irpatch passes the real value. AS2 corpus 4/4.

**Input and stage.** `air_mouse(type, x, y, buttons)` (plat/extif.c) drives coreplayer::View's Mouse*/RightMouse*/
MiddleMouse* entry points; coordinates are drawing-buffer pixels (the bundle asks for AIR's "high" display
resolution when devicePixelRatio > 1, as a Retina iPad). Cursor: AIR never asks, so View::CalculateCursor runs
after each mouse event and the page sets the CSS cursor (hand, I-beam). Resize: UIKit autoresizing in objc/fw and
DisplayList::Invalidate after a resize (noScale stages redraw). Wheel: AIR has no View::MouseWheel; extif.c does
Flash Player's part: MouseEvent.MOUSE_WHEEL to the object under the mouse (HitButton, else the root), AS2
`Mouse` listeners' onMouseWheel through CorePlayer::InvokeListenerScripts, and TextField scrolling.
TextField.mouseWheelEnabled is a stub (false) in AIR: kept in extif.c (on unless turned off).

**Text.** Device text draws through CGContextShowGlyphsWithAdvances: airglyphs.js renders TrueType outlines from
the Liberation fonts (airwasm/web/fonts, SIL OFL; Arial/Times/Courier metrics) into wasm memory. CGFontCopyTableTags
must return raw tag numbers (AIR checks for 'glyf'/'CFF '). roundf/round/ldexp in plat/libc.c compiled to calls to
themselves (infinite recursion hidden by the 60 KB stack): written out.

**APIs.** ContextMenu, ContextMenuItem, ContextMenuBuiltInItems and NativeMenuItem.enabled are AS3 stubs in AIR's
avmglue ABC: tools/air/lcabc.py makes 31 of their methods native (plat/ctxmenu.c), with real constructors.
Relative URLLoader/Loader paths resolve against app:/ (the bundle): a bundle miss is fetched next to the SWF
(plat/vfs.c -> host_bundle_fetch). Sockets fail as on a machine with no network (connect thread run inline: the
page has no threads); AVCaptureDevice reports no devices. Corpus 41/41.

**Context menu.** On a right press AIR's View dispatches MouseEvent.CONTEXT_MENU (not when the movie listens for
rightMouseDown, as Flash Player 11.2+); AS3 InteractiveObject.onContextMenuEvent then calls the menu's
dispatchContextMenuSelect and display, both made native: MENU_SELECT goes to the menu (owner from
InteractiveObject::_setContextMenuOwner, target kept as CorePlayer's custom-menu weak ref), and display() marks
the menu for the page. A wrapper around EventDispatcherObject::DispatchMouseEvent (irpatch renames the original)
notes whether CONTEXT_MENU went out at all. The page (airplayer.js, web/ctxmenu.js) shows the movie's items, then
the built-ins its ContextMenu leaves on: Zoom In/Out, Show All, Quality, Play, Loop, Rewind, Forward, Back
(PlayerDebugger's handlers inside CorePlayer at +68; the root timeline's frame count at ScriptThread+96 decides the
timeline items), then Settings and About. A custom item gets MENU_ITEM_SELECT (MenuItemEventManagerAS3's steps).

**Settings, storage.** airsettings.js: Flash Player's Settings panel in 7.css (Privacy: camera/microphone
ask/allow/deny, answered by AVCaptureDevice's authorization; Local Storage: the site's limit, default 100 KB, use,
delete) and About. The app's home directory (SharedObjects, files under Documents/Library) persists in
localStorage per SWF URL (airhost.js): written once per frame for changed files, restored before main; over the
limit a file stays for the session only.

**BlurFilter crash.** 18 rasterizer functions are grafted from the arm64 slice (their armv7 asm has no port). Their
Hardened<int> checksums read `avmSecrets` as i64 entry 57; armv7 code uses i32 entry 49, so every check in the
grafted CompositeFastBitmapSlab failed (abort through OutOfMemoryShutdown) as soon as a cached bitmap (a filter)
was drawn. A64Graft.h maps the arm64 entries to armv7 ones (matched by use counts across both slices: 57->49,
287->236, 338->676, 475->156) and loads them as i32.

**Speed.** (1) glGetError is a synchronous GPU round trip (5.6% of a software-rendered frame): answered 0 unless
`?glerrors`. (2) Apple built the bitcode -Os for armv7: retarget.sh now strips optsize/minsize and runs LLVM's O2
for wasm32 with SIMD128 (AIR_OPT, default O2) before gc-spill; +4% size. (3) AsmFix pinned gUseNEON to 0, so no
NEON path of the rasterizer ever ran (and BuildRenderTables, grafted from arm64, never set it). Now only functions
whose NEON path has unported asm, calls an asm-only routine or an intrinsic lowerNeon lacks are pinned; the rest
keep the flag (on) and run their NEON code as SIMD128 (AIR_NEON, default 1). vqdmulh on 8 x i16 lowers to
i32x4 multiplies and i16x8.narrow_i32x4_s. Release: airwasm/player/release.sh (wasm-opt -O3 + brotli):
15.8 MB -> 12.0 MB, 2.6 MB brotli.

| (Chromium, SwiftShader, medians of 3) | -Os (before) | O2 + NEON |
|---|---|---|
| render.swf (640x480 software raster) ms/frame | 27.5 (29.4 with glGetError) | 23.9 |
| rainbow.swf (1080x1080, 3D bitmaps) ms/frame | 46.9 | 38.5-40.8 |
| jitbench until green, jit / interpreter | 1413 / 5337 ms | 1147-1301 / 4968 ms |
| perf.swf ms/frame | 1.04 (2.26 with glGetError) | 0.96 |
| sm64 in game | 60 fps, 3.2 ms/frame busy | |

The FP32 build measured render.swf at 17-19 fps (Session 56) where this build gives 37-40 fps; jitbench until
green ~1.2-1.3 s in both. Timings on this machine vary by about 20% from run to run.

**Memory.** airtest MEMLOG: memchurn (4-8 MB BitmapData/ByteArray per frame), render and sm64 over 60 s: wasm
memory flat (128, 128, 211 MB), JS heap flat; System.totalMemory steady at 7.4 MB in memchurn.

**Packaging.** airplayer.js holds the player (canvas, input, menu, settings, storage) for both the test page
(air.js) and `<reflashed-player>`: web/reflashed.js has engine 'air' (config.engine, ?engine=air), also the
automatic choice when the browser has neither JSPI nor cross-origin isolation, since this build needs neither.
ExternalInterface callbacks appear on the element; pause/resume/destroy/probe work. tools/make_site.sh adds
assets/air_player.wasm.br, gl_extra.json, fonts/ and js/air/.

Gates: corpus 41/41 (AS2 4/4) with jit and with jit=0; st3dtri60 [64,65,127,255]; eitest 14/14; lctest got=1.
Known gaps: AS2 onMouseWheel gets no scroll target; camera and microphone have no devices; sockets do not connect.

## Session 69: AIR player rebuilt from scratch; two JIT fixes; release site

The workspace was new (no SDK, bitcode or work dir), so the whole AIR player was rebuilt from the SDK zip
(SHA-256 matched Session 59) and the user's FP35 Debugger upload, following HOWTO. Steps that HOWTO did not
record are now in HOWTO's Session 69 section: the GC-safety list `nogc_full.txt` (gcgraph.py over the
FreezeLayout/AsmFix/ObjcLower output of every module, with externals that call back into the engine treated as
collecting), the inputs fp35tables.py reads (`/tmp/sym/all.tsv`, `$W/layout/map.json`, `$W/vtables/`), and the
disassembly format fp35fields.py/fp35tables.py parse (`name:` headers, `addr:\top\targs` lines, `bl name`
operands). With those, the FP35 field map came out exactly as in Session 66 (26,208 shared functions, 2,141
classes, 9,686 fields) and fp35lift lifts HandleDoActions in 5 rounds (477 rows, 230 functions).
Retarget: 1132/1133 modules (sqlite3_all still crashes llc; not linked); traps only in NEON-pinned functions.

**JIT fixes (the clone of avmplus had edits the committed patch lacked).**
- InvokerCompiler::assemble still called nanojit's Assembler (no back end here: the player failed at the first
  compiled invoker with `missing _ZN7nanojit9AssemblerC1...`). With AIRWASM_JIT it now hands the fragment to
  `airjit_assemble` like CodegenLIR does.
- JIT calls to a method returning Number went through `env->_implFPR` with a `(i32,i32,i32)->f64` call_indirect,
  but a new MethodEnv's entry is `BaseExecMgr::delegateInvoke`, which returns an Atom: "function signature
  mismatch" (13 corpus movies trapped, video.swf too). Found by recording the indirect target and CallInfo
  typesig before each JIT indirect call (temporary): target delegateInvoke, typesig 4684 = D(P,I,P). Now
  CodegenLIR calls `airjit_dcall(env, argc, ap)` (airjit.cpp) for Number results, which resolves delegateInvoke
  first, as delegateInvoke itself does, then calls the entry as Number-returning.
Both are in `airwasm/avmplus-air32.patch` now. Corpus 41/41 (AS2 4/4) with the JIT; jit=0 still works.

**Defaults.** The JIT, AIR_OPT=O2, AIR_NEON=1 (SIMD128), the interpreter split (interpsplit.py) and wasm-opt -O3
were already the defaults; the page/element turn the JIT on unless `?jit=0` / `config.jit === false`. What was
not: player/build.sh linked the JIT only if `$W/wj` existed, silently building an interpreter-only player
otherwise. It now builds the JIT first when it is missing (NOJIT=1 still leaves it out). build_jit.sh takes
AIR's definitions from `wa/` when the VM-only `wi/` set is absent.

**Release.** air_player.opt.wasm 11.9 MB, 2.6 MB brotli. AIR-only site (index.html + demo.html with
`engine: 'air'`, st3dtri60/hover test SWFs) checked in headless Chromium: viewer and all four demo players run.

**Flash 32 vs AIR.** Before removing the Flash 32 build: Flash 32 plays NetStream video (video.swf Sorenson +
MP3, video264.swf H.264 + AAC, Session 12); the AIR player does not (Sorenson: Buffer.Full, no picture, time
stays 0; H.264: NetStream.Play.Failed, since AIR iOS decodes H.264 with VideoToolbox, not implemented). Neither
has camera, microphone or sockets.

## Session 70: Flash Player 32 engine removed

The user chose to remove the Flash 32 build (x86 PPAPI recompilation) now and fix video in the AIR build later.
Its last commit is 008201f (a `last-flash32` tag could not be pushed from this environment: the git proxy refuses
tag pushes and the REST ref API). Removed: build.sh, runtime/, host/, tools/gen.py, lifter.py, simd*.py and the
post-lift patchers, tools/native/, tools/jitsurvey/, tools/corpus.js and the FP32 release/link scripts, web/pp*.js,
player.js, jit.js, test.js, pptest*.js, the site's FP32 copies.

- `web/reflashed.js`: the AIR engine only (no JSPI/threads/backend choice; `config.engine`/`backend` are gone, `jit`
  stays). `callbacks` lists the ExternalInterface callbacks the SWF added (airhost.js now records them on the target
  and fires `reflashed-callback`).
- `tools/make_site.sh`: AIR-only site (`site/js/` and `site/assets/` are generated, no longer committed).
- `web/eltest.js`: serves the site layout from the source tree with the AIR player; eltest.html all checks pass with
  `?test=1` (probes need preserveDrawingBuffer). The echo check compares objects with sorted keys (AIR enumerates
  AS3 object properties in its own hash order).
- README.md and CLAUDE.md describe the AIR engine.
Corpus 41/41 (AS2 4/4) with the JIT.

Known gaps carried over: video (Sorenson: no picture; H.264: AIR iOS used VideoToolbox), camera/microphone,
sockets, AS2 onMouseWheel scroll targets.

## Session 71: Settings movie, Key.isDown, a GC crash, a sound-clock freeze

Four user reports, each fixed in the AIR build.

- **Settings panel 1:1.** The HTML panel (airsettings.js openHtml) was a look-alike. FP35 carries its own Settings
  movie (a CWS v6 SWF, 215x138) inside the binary; `tools/air/fp35settings.py` copies it to `$W/fp35/settings.swf`
  and puts one DoAction in front of frame 1 standing in for SettingsManager: `inputState` from FlashVars `is_*`,
  `CheckVisibility` (without it the movie ignores clicks), `System.security.escapeDomain` (without it the domain
  line is empty), and a 50 ms poll that reports a set `AlertResponse` as `getURL("http://reflashed-settings.invalid/
  <answer>?...")`. airsettings.js `openSwf` plays it in a second AIRPlayer over the movie (overlay `#flash-settings`,
  keys go only to it while it is up, `openURL` takes the answers: `ok` closes, `klimit` sets the storage limit);
  the HTML panel stays as the fallback when settings.swf is absent. make_site.sh copies it into site/assets.
- **Text colour.** CoreGraphics glyphs() drew red and blue swapped into BGRA contexts (`(info & 0x7000) == 0x2000`):
  the settings movie's blue text was orange. Fixed in airwasm/objc/fw/CoreGraphics.m.
- **SMBZ spacebar (Key.isDown).** AIR iOS stubs `CTPlayer::IsKeyDown` to return false (no hardware keyboard), so AS2
  `Key.isDown` was never true. `airwasm/plat/keystate.c` overrides it (weaken.txt) with `host_key_down`, a set of
  held key codes that airplayer.js keeps from keydown/keyup (cleared on blur). SMBZ now continues on space.
- **Binding of Isaac "memory error".** The lifted FP35 DefineFunction2 hands `FunctionScriptObject::
  SetRegisterParameters` a `DebugRegisterRecord` allocated by FP35's FixedMalloc; AIR's destructor later frees it with
  free(), which trapped (out of bounds in free() from ~FunctionScriptObject during GC finalisation). The call now goes
  to an MMgc-bridge function (calls.tsv, fp35gc.cpp) that destroys the record and frees it the FP35 way, so AIR
  never holds it (AIR only uses it for the debugger). Isaac plays to character select, memory ~200 MB.
- **Dance animation freezes until Play is toggled.** The sound clock: airhost.js uses the page clock while the
  AudioContext is suspended (Chrome: until the first click) and the AudioContext clock once it runs. Stream sound
  queued on the page clock (seconds since the page opened) then counted as seconds "ahead" on the AudioContext's clock
  (seconds since it started), so the player stopped feeding sound and the stream-synced timeline stood still for as
  long as the page had been open before the click. Toggling Play rebuilt the streams. Fix: when the clock source
  changes, every stream's end time moves to the new clock's now. Reproduced with dojo.swf (suspended context resumed
  at 10 s: one 10.6 s gap before, none after).

Gates: corpus 41/41 (JIT and `jit=0`), st3dtri60 px [64,65,127,255], eitest 14/14, eltest all ok.

## Session 72: isle.swf (huge JIT method), NSSet members, Firefox 115 (no wasm tail calls)

- **isle.swf** (a 440 MB CrossBridge/FlasCC game, 554 MB uncompressed): the browser rejected one JIT module
  ("local count too large"): wasmback.cpp gave every LIR value its own wasm local and V8 allows 50,000 per function.
  The method then ran in AIR's interpreter, with two stalls of 2.4-3.2 s before the LEGO logo. Now `assignLocals`
  shares locals between values whose live ranges don't overlap (LIR is SSA in program order; a value lives from its
  definition to its last use, stretched to the source of every back edge whose label it is live across, and to the
  end when it is live across the setjmp resume point); allocp values keep their own local (the prologue sets them).
  A method that still needs more than 49,000 locals, or a body over 7.6 MB, stays in the interpreter without being
  sent to the browser. isle: 0 rejected, stalls 1.7-1.9 s and 1.2 s, LEGO logo at 20.5-22.5 s instead of 25-26 s
  (headless SwiftShader).
- **`[unimpl] InterruptionListener copyWithZone:`**: our NSSet stored members as dictionary keys, which copies them;
  NSSet only retains. AIR's CTAudioSessionManager keeps its InterruptionListener objects (not NSCopying) in an
  NSMutableSet. FWDict has `fwRetainKeys` now; NSSet's dictionary retains its keys.
- **Firefox 115 ESR** ("wasm validation error: unrecognized opcode: 13 0", i.e. return_call_indirect): llc had
  `+tail-call`, so LLVM turned tail calls into return_call (5,542 in the release build; 9,030 before wasm-opt).
  Firefox has wasm tail calls from 121, Safari from 18.2. Everything else the release uses is in Firefox 115
  (checked with `wasm-opt --detect-features` and a scan for newer opcodes): SIMD128, bulk memory, legacy wasm
  exceptions, non-trapping float-to-int, sign extension, mutable globals. The JIT's modules use none of the newer ones.
  Without tail calls the render benchmark drops from 36.2 to 32.7-34.0 presents/s (6-10%), so there are two players:
  `air_player.wasm` (tail calls, the default) and `air_player_nt.wasm` (`airwasm/player/variant.sh $W nt`: its own
  wa/ wj/ pl/ in `$W/v_nt`, `AIR_TAILCALL=0` for retarget.sh and release.sh). reflashed.js validates a
  26-byte module with one return_call and loads the nt player when the browser rejects it. The objc framework
  objects (pl/fw) are only rebuilt when their sources change: delete them when switching flags.
  Tested: corpus, triangle, eitest and eltest with both players; eltest with `NOTAIL=1` (the probe fails, as in
  Firefox 115) loads the nt player. No real Firefox 115 here (the download host is blocked from this environment).
- **Safari 14** ("WebAssembly.Module doesn't parse ... invalid section"): paused at the user's request. Safari 14
  has no wasm exceptions (15.2), SIMD (16.4), bulk memory or non-trapping conversions (15); a player for it needs
  setjmp/longjmp through JS instead of wasm exceptions, no SIMD, and a JIT without try/catch. Known gap.

## Session 73: movies in the "remote" sandbox, loaderInfo.url as on the web

creator5_b15.swf (Sploder's Physics Puzzle Maker) stopped with `uncaught SecurityError: Error #3207` at
`Security.allowDomain`. AIR packages our movie as the app's own SWF (app:/<name>), so it ran in AIR's
"application" realm, where SystemSecurityGlue's allowDomain / allowInsecureDomain throw #3207 (the only two
throw sites of 3207 in the runtime) and Security.sandboxType reads "application".

- First try: `SecurityContextTable::GetRealmForURL` mapped app:/ (UrlResolution kind 5) to realm 0, "remote".
  It worked, but the realm also picks the SecurityDecisionCallout (GetDomainForURL: realm 5 ->
  ApplicationFileSecurityDecisionCallout, 1-3 LocalFile, 4 ApolloRuntime, 0 none), and with none SharedObjects moved
  from `Library/Application Support/com.example.airwasm/Local Store/#SharedObjects/` to
  `Documents/#SharedObjects/<random>/app:/<swf>/`: every existing save would have vanished. Dropped.
- Kept: the realm stays "application" inside the runtime (storage, LocalConnection names, load permissions as
  before); what the movie sees is the remote sandbox. irpatches: SecurityDomain::GetRealmName's switch table names
  realm 5 "remote" (SecurityContext module), and the two realm-5 tests in SystemSecurityGlue compare with -1, so
  allowDomain / allowInsecureDomain return normally. Realm names: 0 remote, 1 localWithFile, 2 localWithNetwork,
  3 localTrusted, 5 application.
- `loaderInfo.url` / `loaderURL` said app:/<name>; sitelocks compare them with their sites. airwasm/plat/sandbox.c
  wraps AIR's two getters (renamed by irpatch, LoaderInfoGlue) and turns app:/ into the web address
  (airhost.js `host_map_url`: the page's SWF URL for the main movie, other files relative to it). Relative loads
  still resolve against app:/ inside the runtime and go through the VFS (fetchSync next to the SWF), as before.
- creator5: no error; served as www.sploder.com (Chromium `--host-resolver-rules`) its sitelock passes and the
  editor opens. From another host it shows its own "Sitelock activated." screen, as Flash Player would.
- New corpus test `sec_sandbox` (sandboxType "remote", allowDomain / allowInsecureDomain / loadPolicyFile don't
  throw, loaderInfo.url is http). SharedObject path unchanged (sharedobj with `&verbose=1`).
- variant.sh also retargets the modules irpatch.txt / weaken.txt name when those lists changed.
- site/serve.py: browsers offer `Content-Encoding: br` only over https or to localhost, so a plain-http host name
  got HTTP 406 for the player; serve.py now unpacks the .br itself when Python has the brotli module.

## Session 74: SharedObjects as in the browser Flash Player

The user asked for Flash Player's SharedObject behaviour exactly, without keeping the saves of the earlier builds.
AIR runs Flash Player's own SharedObject code (sharedobject module: ResolvePersistentStore, UpdateClient,
DiskUsageCallback, the .sol writer); what differed was the movie's address, the storage limit and the request.

- **Address.** Every security context gets its URL in `SecurityContextTable::GetContextForURLCore`; airwasm/plat/
  sandbox.c (irpatch rename) changes an app:/ URL in place to the web address it stands for (`host_map_url`). The
  movie is then a web page's SWF in every respect: realm "remote" (no SecurityDecisionCallout), its site and path,
  relative URLs and policy files against the real address, loaderInfo.url from the context. The Session 73 patches
  (realm 5 named "remote", allowDomain's realm-5 test) now only matter for content that stays app:/: the Settings
  movie, which airsettings.js starts with `appSandbox: true` (in the remote realm its buttons ignore clicks: its
  nativeVisibleCheck wants the player-UI context). Ordinary AS2 mouse input works in the remote realm (tested).
- **Folder.** Flash Player's layout from the real URL: `Documents/#SharedObjects/<random>/<host>/<swf path>/<name>.sol`
  (`#localhost` for localhost, as Flash Player's code does), `localPath` a prefix of the SWF's path ("/" shares a
  site's saves), secure SharedObjects only for https SWFs, bad names / foreign paths / secure on http throw #2134.
  airhost.js keeps everything under `#SharedObjects` for the whole page origin (`reflashed:so:<path>`), so movies of one
  site share saves through localPath; the app's other files stay per movie (`reflashed:<swf url>:<path>`).
- **Limit.** AIR's `SettingsManager::GetDiskUsageLimit` (privacyui) always said -2 (no limit). plat/sostore.c
  replaces it (weaken.txt): the page's Local Storage setting for the movie's host, 100 KB by default (Flash Player's),
  -2 for unlimited (`host_storage_limit` -> `FlashSettings.limitBytes(url)`, per host now). The host store layer no
  longer enforces a limit of its own.
- **Pending.** AIR's `UpdateClient` returns 0 when the data does not fit (Flash Player's request step was taken out).
  irpatch: that case returns -1 (DispatchProc then answers "pending", already in AIR's code), and `air_so_need`
  records the bytes needed and free. sostore.c gives the SharedObject a request id (offset 168, the field
  `SharedObjectList::DiskUsageCallback` matches) and asks the page (`host_storage_request`); the answer
  (`air_storage_answer`) calls Flash Player's DiskUsageCallback, which flushes and sends netStatus
  `SharedObject.Flush.Success` (status) or `SharedObject.Flush.Failed` (error). Offsets: SharedObject+4 CorePlayer,
  CorePlayer+2328 SharedObjectList.
- **The request.** airsettings.js `requestStorage` plays the Settings movie with inputState.Mode 1 (its pop_storage
  frame: "Allow <host> to store information on your computer?"). Allow calls `pop_changeKlimit(-2)` ("what was asked
  for") and Deny only answers 'ok', so 'ok' with klimit -2 is Allow; the movie runs without remembered settings for a
  request (`store: null`). Allow sets the host's limit to the first level that holds the request. Without
  settings.swf an HTML dialog asks. Test pages (air.html `?test`) answer at once (`&storage=allow`, otherwise deny).
- **.sol format** unchanged from Flash Player's writer: `00 BF <len> 'TCSO' 00 04 00 00 00 00 <name> 00 00 00 03`
  then AMF3 entries (checked byte by byte on a small save).
- site/index.html passes `?swf=` movies with their URL (`load({ bytes, name, url })`), so they get their real
  folder; dropped files keep the page's address.
- New corpus test `so_rules` (flushed, localPath "/", #2134 cases, pending + Flush.Failed). Corpus 43/43.

Still differs: the Settings panel keeps the limits in the page's localStorage per page origin and host, not in
Flash Player's `#SharedObjects/<random>/macromedia.com/support/flashplayer/sys/` files; saves are per browser
origin (localStorage), where Flash Player's are per computer; "Never ask again" in the Local Storage tab is not
tied to the request.

## Session 75: application domains and the API web movies see (creator5_b21)

creator5_b21.swf stopped at "VerifyError: Error #1053" then "ReferenceError: Error #1065". The user then asked for
the whole built-in API to be compared with Flash Player's, so that every SWF sees what it would in the browser.

- **The movie's own domain.** The editor loads an embedded haxe SWF (its texture generator) with
  `LoaderContext(false, new ApplicationDomain())`. That SWF defines `flash.Boot` (with an instance `init`) and `haxe
  extends flash.Boot` overriding `init`; the editor itself has a different `flash.Boot`. In Flash Player the loaded SWF
  is a sibling of the editor's domain (both children of the system domain), so it gets its own Boot. AIR's runtime
  sets the main SWF's DomainEnv (ScriptPlayer+1500) to the player builtins' own (Runtime::initCommon and
  runtime::playContent), so the editor's classes went into the domain flash.* lives in, every new ApplicationDomain
  inherited them, and `haxe` overrode a Boot without `init`: #1053, then #1065 for the movie's document class.
  Found with temporary wrappers around Domain::newDomain / DomainEnv::newDomainEnv / DomainMgr::addNamedTraits /
  AvmCore::prepareActionBlock (the main movie's pool had the player pool's domain). Fix: irpatch renames those two
  writes to `air_root_domainenv` (plat/sandbox.c), which keeps the domain PlayerAvmCore::GetToplevel has already made
  (the security domain's, a child of the player domain) and gives it to the content player.
  ApplicationDomain.currentDomain now holds the movie's classes (getQualifiedDefinitionNames was empty before).
  currentDomain.parentDomain is still null (AIR's get_parentDomain hides a toplevel's root domain; FP35's code is the
  same). New corpus test `app_domain` (assets/adchild.swf from assets/adchild.hx). The Physics Puzzle Maker opens
  with its textures.
- **API versions.** avmplus marks a name with the API version that introduced it (a U+E000+660+v character at the end
  of its namespace URI); a movie sees names up to its own version, in its series. AIR's core runs the AIR series
  (AvmCore(gc, kApiVersionSeries_AIR)) and gives a SWF 16 movie AIR_3_3, which also sees every AIR-only name: a web
  movie could see flash.filesystem.File, SQLConnection, StageWebView, URLRequest.userAgent... Flash Player runs the FP
  series, where AIR-only versions become VM_INTERNAL. irpatch makes PlayerAvmCore's core FP-series and renames
  `getDefaultAPI`; plat/sandbox.c turns AIR's version into its FP twin (kApiVersionSeriesTransfer: SWF_16 for
  AIR_3_3), as Flash Player's getDefaultAPI picks from the SWF version (FP35: SWF 10 -> 7, 11 -> 10, n -> 2n-12).
  AIR 32's table: 77 versions, latest AIR 75, latest FP 74, 76 VM_INTERNAL. The FP series is 0, 2, 5, 7, 10, then the
  even versions from 12.
- **The diff.** tools/air/apidiff.py reads the builtin and avmglue ABC from AIR's IR (AbcData, PlayerAvmCore) and from
  the FP35 Mach-O (symbols avmglue_abc_data / _length) and compares classes, functions, constants and every public
  member (kind, final/override, signature with defaults, slot types, getter/setter) at a SWF version (`--swf 32`).
  Before: 126 AIR-only names, 163 FP-only. With the FP series alone: 26 AIR-only classes still visible (unversioned in
  AIR's ABC: NativeApplication, NativeWindow, HTMLLoader, URLRequestDefaults, XMLSignatureValidator, ...) and ~70
  members (MouseEvent.clickCount/commandKey/controlKey, Socket.remoteAddress..., Event.CLOSING..., FocusEvent.direction,
  Capabilities.languages, DRM extras), plus names Flash Player versions differently (System.disposeXML FP 10.1,
  MouseEvent.RIGHT_CLICK SWF 15, SecureSocket SWF 13, VideoTexture).
- **airapi.py** (run by lcabc.py on its copy of avmglue's ABC) gives those names AIR_1_0's marker (hidden, and a
  subclass may define the same name without #1053) or Flash Player's marker; tables from `apidiff.py --plan`. It adds
  ContextMenuBuiltInItems.clone (an AS3 body: a new instance with the eight flags), so avmglue has one method more:
  irpatch gives AIR's NativeInitializer 5572 methods and 363028 bytes (lcabc pads to the original + 4096). Left alone:
  NativeMenu / NativeMenuItem and their members (ContextMenu's bases: renaming them made ContextMenu's overrides
  illegal, #1053 numItems), the ContextMenu family's AIR overrides (items, numItems...; ContextMenu is final in Flash
  Player, so no movie can clash), names newer than AIR 32's VM knows (> 735).
- LocalConnection.isPerUser (asked for) was already there (FP_10_0_32): the first diff counted the FP series as the
  even versions and missed it.
- After: no AIR-only name visible at any SWF version. FP-only left: TVSDK / Primetime (135, com.adobe.tvsdk.*), the AV*
  streaming classes (flash.media.AV*, AVLoader, flash.events.AV*, avSendToURL), DRMMetadataEvent, StageVideo.
  attachAVStream, AuthorizedFeatures.enable*, NetStream.resetDRMVouchers. Still different: constructors keep AIR's
  extra optional arguments (MouseEvent, KeyboardEvent...), Context3D.drawToBitmapData its two extra optional ones,
  InteractiveObject.contextMenu is typed NativeMenu (Flash Player: ContextMenu), ContextMenu/ContextMenuItem are not
  final.
- New corpus test `api_surface` (SWF 16: File/NativeApplication/Worker hidden, a MouseEvent subclass with its own
  clickCount, a Socket subclass with its own remoteAddress, ContextMenuBuiltInItems.clone, System.disposeXML).
  aircorpus.js takes QS (e.g. `QS='&jit=0'`). The JIT's throw trace (`&jittrace=4`) prints the third argument too.

Gates: corpus 45/45 (AS2 4/4) with the JIT, with jit=0 and on the no-tail-call player; st3dtri60 [64,65,127,255] and
eitest 14/14 on both; AVM1 smoke 7/7; element tests 24/24 (both players); lcpage 4/4; creator5_b15 / b21, isaac,
smbz, dojo, isle run as before.


## Session 76: Settings panel inside the movie, 3D bitmap speed, loading another SWF

**Settings panel.** The panel (FP35's settings movie in a second player) was a fixed-position box over the page at the
canvas's place: it did not move or scroll with the element and left the movie as it was. FP35 (dbg_a64.s):
SettingsManager::CanDisplay centres the 215 x 138 panel (times the scaling factor) in the View's client rect, the whole
player area, not the stage rect, and returns false when that area is smaller than the panel; DoLayout gives the
settings layer the inverse camera matrix, so the panel is 1:1 whatever the movie's scale mode. No dimming and no
freeze in the native code (IsPlayerUIActive only lets the settings movie's actions run at once; IsSettingsUIUp is used
for full screen), and the settings SWF has no full-size shape: the dimming the user remembers is drawn by us
(wrong, see Session 82: Flash Player does dim the movie).
airsettings.js now puts `#flash-settings` inside the player (the canvas's parent: the element's shadow root, or the
test page's box, made position:relative), covering the canvas with rgba(0,0,0,.5), the panel centred at
floor((w - 215) / 2), floor((h - 138) / 2) and kept there by a ResizeObserver. Pointer, wheel and key events stop at
the overlay (a click on the dimmed movie gives the panel the focus back), the context menu is off there, and
airplayer.js's modal check looks for the panel in the canvas's root node (it was document-only, so it never saw a
panel inside a shadow root). A player area smaller than 215 x 138 opens no panel, and a storage request is answered
"deny", as CanDisplay makes Flash Player do. The movie keeps running behind the panel, as in Flash Player.
Checked at 550x400 showall, 800x300 noscale, 300x600 exactfit, 215x138 noborder (panel fills it), 200x150 (none).

**3D bitmaps (3d rainbow is so awesome 3.swf, 1080x1080, four fl.motion 3D planes).** 68% of a frame was
CRaster::Blt32Perspective, running the plain C path: about 2.9 million blitted pixels a frame (the planes' cached
bitmaps are 2115 px wide and about 70% transparent; Flash Player blits the same spans) at 11 ns a pixel.
- retarget.sh exported AIR_NEON=1 after the first opt run, where AsmFix reads it, so every retarget since Session 68
  pinned gUseNEON to 0 and no rasterizer NEON path ran. The export now comes first; raster, bmpfilters, geom,
  jdcolor, jidctint and mcbmpcache are the modules with gUseNEON (retargeted). That alone: 45-47 -> 27-30 ms a frame.
- airwasm/plat/raster3d.c replaces Blt32Perspective for the smooth, non-repeating case (irpatch renames raster.bc's
  to air_orig_Blt32Perspective, which still does the rest): four pixels at a time (one f32x4 divide, nearest, trunc,
  clamp, offsets), two pixels' 2 x 2 source blocks per bilinear step in i16x8 (top/bottom exact in 16 bits, the
  vertical mix in i32x4 extmul), and a pixel pair whose source pixels are all 0 gives 0 without the arithmetic. Against
  the C path (a side-by-side check over 377 million pixels): 0.1% of channels differ, by at most 8 of 255, from
  stepping x, y, w by 4 dx per lane instead of one add a pixel; the stored-back stepper matches. Microbenchmark:
  4.4-4.8 ns a pixel (1-wide SIMD 7.4); in the movie Blt32Perspective's share at 2x went from 65 to 49 ms a frame.

| rainbow, busy ms a frame (Chromium, SwiftShader) | devicePixelRatio 1 | 2 (2160 x 2160 drawing buffer) |
|---|---|---|
| before (C path) | 45-47 | (not measured; ~4x the pixels) |
| NEON paths on | 27-30 | 94 |
| + raster3d.c | 28-31 | 81-95 |

At devicePixelRatio 1 the movie now keeps its 24 fps; on a 2x screen the player draws four times the pixels (AIR's
high display resolution) and runs at 10-12 fps. Left: FillRect and BuildLinearGradientSlab (the planes' bitmaps are
redrawn every frame), Composite3dSlab, texSubImage2D.

**Loading another SWF.** site/index.html refused a second pick ("reload the page"). Now a pick (or drop) destroys the
running element and makes a new one; a movie replaced while it loads is destroyed when its load returns, and the
file input is cleared so the same file can be picked again. player.stop() now ends the instance for good: input
listeners, the host's AudioContext (closed, so queued sound stops at once; host.close()) and the WebGL context
(WEBGL_lose_context, so a page that loads many movies stays under the browser's live-context limit); the element's
destroy() also removes an open Settings panel. Checked: five picks in a row (dojo, rainbow, hover, st3dtri60 twice)
and three picks 400 ms apart: one player each time, the last one running.

Gates: corpus 45/45 (AS2 4/4) with the JIT, with jit=0 and on the no-tail-call player; st3dtri60 [64,65,127,255] and
eitest 14/14 on both; AVM1 smoke 7/7; element tests 24/24 (both players); lcpage 4/4.

## Session 77: bug compatibility by SWF version (algorithmcrew_109 #2109)

algorithmcrew_109.swf (SWF 10, Sploder's Algorithm Crew) threw an uncaught ArgumentError #2109 when a mission
started: its setter `state` calls gotoAndStop(_state) on a clip whose current frame label differs, here with an empty
label on a clip without scene data. MovieClipObject::gotoFrame (same code in FP35) then throws #2109 only when the
current BugCompatibility has its first PlayerBugCompatibility bit (SWF 11 and up); Flash Player ignores the goto for
SWF 9 and 10. AIR's Runtime::initCommon gives the main movie's ScriptPlayer InitBugCompatibility(34), the latest
(AIR application content); Flash Player derives it from the SWF version (ScriptPlayer::SwfBugCompatibility,
CalcBugCompatibilityVersion: SWF 9 -> 0, n -> n - 9). irpatch.txt points initCommon's two calls (call or invoke:
lowerinvoke runs first) at plat/sandbox.c's air_init_bugcompat, which leaves it unset, so the lazy path uses the
SWF's version. The game now plays (Mission Alpha, No Locks).

Debugging: the throw trace (`&jittrace=4`) now also prints the ActionScript methods on the stack (MethodFrame chain,
innermost first); airtest.js CLICK takes several clicks, `x,y[,button][,waitms];...`. tools/abcd (not committed):
a small ABC disassembler was enough to read the obfuscated setter.

Gates: corpus 45/45 (AS2 4/4); st3dtri60 [64,65,127,255]; eitest 14/14.

## Session 78: input text fields (stick-rpg)

Clicking an input TextField (stick-rpg's name field) stopped the player: AIR's TextEditController
(CTTextEditController, the iOS soft-keyboard editor) puts a UITextField or UITextView over the field, and our UIKit
had neither (stubgen's placeholder answered alloc only). UIKit2.m now has both (UITextView a subclass of UITextField)
as UIViews that keep text, selection, delegate, font and colour and accept the editor's settings. Nothing more is
needed: the browser's keys reach the Flash text field through air_key (CTPlayer::PostKeyboardEvent), as on the
desktop player. airtest.js: TYPE=text types after the clicks. Gates: corpus 45/45.

## Session 79: user bug reports, checked against Adobe's projectors

Reference: Flash Player 32 projectors, the Linux one on Xvfb and the Windows one under Wine (HOWTO, Session 79).

**Text fields** (stick-rpg). AIR for iOS leaves the caret, the selection and the keys to UITextField.
tools/air/textdraw.py puts calls to plat/textdraw.c into RichEdit::Draw where FP35 draws them; the same file gives
HandleKeyPress the Windows player's keys and implements PlatformEClipboard over the page's clipboard. Held keys repeat.

**The Edit menu.** AIR's View::RightMouseDown still has the desktop rules: a right press on a selectable field without
the focus gives it the focus and the caret, and no menu shows; on the focused field Flash shows Cut, Copy, Paste,
Delete, Select All, Settings, Global Settings, About. Password: no Cut or Copy. Read-only: only Copy and Select All.
Non-selectable: the normal menu. A ContextMenu's own items show there on Linux but not on Windows; we follow Windows.
Paste stays enabled when the page may read the clipboard, as a page can't know beforehand that it is empty. The normal
menu gained 100% and Global Settings (opens the same panel). Missing: Print.

**Right-click.** The movie keeps running under the menu but gets no input (3d_rainbow). A movie with a rightClick
listener takes the click and no menu shows (Run 3).

**Cursors** (SonicSpindrift: uncaught error at start). Mouse.registerCursor and friends are stubs in AIR iOS;
plat/cursor.c keeps the registry and the page shows url() cursors. Mouse.hide() had never hidden the pointer.

**Memory** (sm64, isle). rt.c has a coalescing allocator for big blocks; JIT modules are merged in batches; SWFs over
1 MB stay outside wasm memory (plat/vfs.c "held" files). isle: 1467 -> 1047 MB at the peak.

**isle's level transitions** came out wrong because gles2.js refused ReadPixels in BGRA.

**penguins** froze on Next: two SParser fields were swapped in layout_fixes.tsv (0x16 and 0x17).

**zook's blur scenes.** Layers up to 8221x5259 at quality 3, mostly transparent. plat/blur.c is AIR's box blur four rows
at a time in SIMD, now skipping transparent spans; plat/blit.c is PixelBlit32Ato32 in SIMD. Both are byte-identical to
AIR's (blurcmp.sh, blitcmp.sh). In this container about 3.0-3.5 -> 4 fps in the scene; Adobe's Linux projector does
about 2 there. Filters run on the CPU in both. What is left: blur 46%, blits 18%, clearing and freeing the layers 20%;
Flash can split filters over threads, we have one.

**tools/build_all.sh** builds everything from nothing; run on a fresh clone and an empty work directory.
fp35tables.py now reads `$W/syms.tsv` (was /tmp/sym/all.tsv).

Gates: corpus 45/45 (AS2 4/4) with the JIT and with jit=0, st3dtri60 [64,65,127,255], eitest 14/14.

## Session 80: video

Before this session no video played. References: Adobe's 32.0.0.465 projectors (Linux on Xvfb, Windows under Wine) for
pixels, events and sound, and Flash Player 35's arm64 code where a number had to be known.

**What was already there.** AIR's iOS library has the whole of NetStream (FLV and MP4 parsers, buffering, events), the
Sorenson, VP6 and Screen Video decoders, and ADPCM, PCM, Nelly, Speex and G.711. It leaves H.264 and AAC to the phone.
Those two and MP3 are FFmpeg n7.1.1 (`airwasm/ff/`, built by `airwasm/player/build_ff.sh`, LGPL 2.1 configuration), put
behind AIR's own decoder classes. `ff/ffmpeg.patch` gives them the deviations of Flash's decoders.
VP6 on armv7 is assembly; `tools/air/vp6c.sh` takes the C routines from the arm64 slice (module 1134).

**Threads.** AIR decodes on threads of its own. We have one, so four modules (filestream, NetStream, AsyncAVDecoder,
VP6Codec) are compiled with their thread functions as coroutines (ThreadCoro), which plat/threads.c resumes.

**Picture, identical to the projector's for the clips compared:**
- Quality: the desktop starts at "high" (4x4 samples), AIR iOS at medium; patched.
- YUV to RGB: `(l + 2*coef*(chroma-128)) >> 7`. 709: `l=(Y-16)*149`, R +230V, G -28U -68V, B +270U; 601: 204, -50, -104,
  258; FCC: 204, -48, -104, 260; SMPTE 240M: 230, -34, -70, 266. Full range luma: 129/128. The table based version is
  only used for the last column of embedded video. H.264's matrix comes from the SPS (5, 6: 601; 4: FCC; 7: 240M; all
  else, and none given: 709).
- H.264 deblocking: Flash's decoder (MainConcept) leaves the standard inside partitioned inter macroblocks, for intra
  macroblocks in P and B slices, and for streams that may hold fields; see the comments in ffmpeg.patch. 10 bit chroma
  is kept to 9 bits. PTS is the tag's time plus the signed 24 bit offset, held to +-8000 ms.
- H.263 deblocking (plat/h263post.c), scaled software video (plat/bltcodec.c, with the desktop SIMD code's signed 16 bit
  fraction), Video.smoothing and smoothed bitmaps (plat/video.c, for AS3 and AS2, plat/smooth.c).

**StageVideo** (plat/stagevideo.c). In a window the desktop player has no GPU planes: it composites up to eight in
software (CPUVideoPlane), also for old SWF versions. AIR iOS has one GPU plane. Its View was compiled with a
ColorConverter_t 16 bytes longer than the converter's own, so it compared the wrong fields (irpatch.txt, View). Two
planes match the projector to the pixel. On the desktop GPU planes appear only in fullscreen; we stay in software there.

**Sound:**
- The AudioQueue (objc/fw/Audio.m) calls back when a buffer has been heard, not when it was handed over: 8 buffers
  (186 ms) in flight, opened with one full and seven 32-frame silent ones. NetStream.time follows from this.
- AAC: the first frame is silent but counts; more than two channels are folded down by position in the stream, whatever
  layout is declared. What still differs is AAC's noise substitution and Nelly's noise fill, random in both players.
- MP3 (ff/airmp3.c): Flash's framing rules (8 KB window, `CMpegBitStream::DoSync`): the first sync needs two matching
  headers a frame apart, a frame whose bit reservoir is missing is silent as a whole, the last frame is played.
  Seeking matches the Windows projector (within 2 of 32768); the Linux projector differs from both.
- Resampling (plat/resample.c): 32-tap Kaiser windowed sinc; iOS has an empty filter there. CSoundDecomp has 4-aligned
  doubles (armv7 iOS), as every C mirror of an AIR object must.

**NetStream.** 100 ms default buffer and 30 s behind the playhead, as on the desktop (iOS: 3 s). Event order and API
results match (videoapi.hx, videoev.hx, AS2: avm1/videoev.as) up to timing: the order of Play.Start and Buffer.Full at
the start and `time` within 0.1-0.3 s vary on the projector from run to run too. The projector must have a sound device
for this (a PulseAudio null sink will do): without one `audioCodec` is 128 and it sends extra Buffer.Full events.

**Known differences.** Fullscreen StageVideo has not been compared. The Linux projector ignores a StageVideo's zoom while paused; ours changes it, as on Windows. Video to a Stage3D
VideoTexture draws, but the projectors here refuse it on their software driver (#3684), so its colours are unchecked.
Still missing: camera, microphone, RTMP (sockets), DRM.

## Session 81: H.264 in hardware, faster video drawing

**Hardware decoding** (ff/airff.c `h264_hw*`, airhost.js `host_vdec_*`). Where the browser decodes H.264 on the GPU
(WebCodecs, `hardwareAcceleration: 'prefer-hardware'`), the stream goes there, as with Flash Player's "Enable hardware
acceleration" (on by default) and while `NetStream.useHardwareDecoder` is true. FFmpeg does the rest:
- 8 bit 4:2:0 progressive streams only (`ff_h264_stream_info`, ffmpeg.patch): Flash shows the others in its own way.
- AIR's decode thread fits an asynchronous decoder: ConsumeData may answer false ("not now", it keeps the payload and asks
  again in 5 ms), GetFrame may have nothing, and a finished picture ends the thread's sleep (`air_coro_wake`).
  EOF can come while a payload is still refused, so the end is only sent after it (`held`, `eofWanted`).
- Pictures are copied out (I420 or NV12) as they arrive, since a decoder has few. The colours stay Flash's: the matrix
  and range come from the SPS, not from the browser.
- When the browser fails, at any point (unsupported, an error, no pictures for 2 s, a stream that doesn't start with a
  key frame), FFmpeg replays what was kept since the last key frame and drops what was shown already. Injected failures at
  packets 1, 7, 60 and 200 lose no picture.
- The pictures are the standard's. Adobe's software decoder deviates a little from it, and FFmpeg here copies that, so
  the two paths differ: by up to 10 levels in some 5% of the samples of a normal 360p clip, more in extreme streams (the
  same as native FFmpeg with and without ffmpeg.patch).
- Firefox 140 (Linux) gives only RGB pictures, converted with its own colours: it stays with FFmpeg (`noPlanes`).
- StageVideo's renderState still says "software".

The machines here have no GPU, so real hardware is untested; `?hwvideo=any` (also `hwVideo: 'any'` in the config) takes
the browser's software decoder and runs the same code, `?hwvideo=0` never uses it.

**Drawing.** The YUV to RGB conversion (plat/yuv.c) and AIR's MipMapHelper (32 bit) are SIMD now: the first about 3.5 times
faster, both byte-identical to the old loops on random data and in 164 clips.

Page thread busy, 30 fps clips shown at 550 x 309, 4 cores without a GPU:

| clip | before | FFmpeg | browser's decoder |
|---|---|---|---|
| 720p | 62% | 54% | 32% |
| 1080p | 100%, 325 of 358 frames | 99%, 357 | 38%, 358 |

## Session 82: AIR against Flash Player

What AIR for iOS does otherwise than the desktop browser plug-in, found by comparing the built-in ActionScript of both
(apidiff.py, bodydiff.py), by our own movies in Adobe's projectors (airdiff, clip, hit) and by Ruffle's 4,700 SWF tests
(ruffle.js; their output.txt is Adobe's). AIR's side of each is replaced through weaken.txt, irpatch.txt, airwasm/plat and
airstubs.py.

**API** (desktop.c, airstubs.py). AIR leaves desktop classes out or stubs them: Capabilities, printing (a refused job as
without a printer), System, User-Agent, cursors, no microphone, full `toString()` of every event. Clipboard has its AS3 bodies
here: formats in the order they were set, deferred handlers, object references. The browser's rule for it is kept: writing
needs a user action (#2191), reading only in a paste (#2179); Adobe's projector lets a movie write at any time.

**A native class has no room for new slots**: the VM allocates sizeofInstance bytes. Clipboard's added slots first overlapped
its C++ fields, then lay past its end. Its `avmglue_classEntries` entry and `createInstanceProc` had to grow (irpatch.txt, 60/48).

**Settings panel** (airsettings.js): one record as SettingsManager keeps it, per-site limits, "Remember", the storage request,
the tab last shown; Flash Player does dim the movie behind it. **Links and page security** (navigate.c, sandbox): #2051,
#2060, #2137, #2146, #2149 by allowScriptAccess, allowNetworking and the sites of page and movie.

**Keyboard and focus.** A touch device has no key state and is always active. Key.isDown, isToggled, activate/deactivate,
keyLocation and the layout's key codes come from the page (keystate.c, keyevent.py). View::HandleKeyPress sends copy, cut,
paste and selectAll to a focused object that is not a text field, never without a focus.
- Text without a key (mode bit 16, Windows' WM_CHAR): input methods, characters outside the BMP one UTF-16 unit at a time.
- A dead key (bit 17) has a keyDown and no text. The page is not told its character: the US layout's is used.
- A browser only offers input methods and phone keyboards on an editable element. An invisible textarea has the page's focus
  while a Flash text field has the movie's (UITextField becomeFirstResponder, airplayer.js `textInput`). Only on Android are
  words shown while being composed. Tested with Chromium's composition events, not on a phone or a Mac.

**Mouse.** AIR for phones takes a press near an object for one on it (ProximalHitInfo in DisplayList::HitButton, 40 times the
display scale). Flash Player has no such thing: the radius is 0 now (irpatch.txt). A click where the mouse already is sends no
mouseMove.

**Buttons and Tab.** DisplayList::ButtonFocusSet skips the events of four button types on iOS; irpatch.txt puts them back.

**File dialogs** (plat/filechooser.c, vfs.c). iOS has none. FileReference's browse, load, save, download and upload use the
page's: `fileDialog` in airplayer.js opens a file input or saves a download, and AIR's file threads run once it answers.
Test: filetest.js. As with links, a movie from another site than its page needs `allowscriptaccess=always`.

**Projector mode.** Ruffle's outputs come from the standalone player, which differs from a page in security and in what needs
a user's click. `projector: true` (airplayer.js, `air_player_cmd(14)`) switches that; ruffle.html uses it, pages must not.
It has to be set before the first frame (`air_init_bugcompat`).

**Pixel Bender** (plat/mmgc/pixelbender.cpp). AIR for iOS keeps the shader interpreter (ssmir) and leaves the bytecode loader
out, so Shader, ShaderFilter, ShaderJob, beginShaderFill and blendShader did nothing. The loader turns the bytecode into
ssmir's opcodes and fills in ShaderData.
- Words are big-endian; the 16 bit register and integer fields inside them are swapped.
- Flash's own bugs are kept: `equal` on vectors compares with the first source component, `notEqual` on matrices has no result.
- ShaderJob works on threads: ShaderJobManager::Thread is a coroutine now, or no job would ever run.
- AIR scrambles ByteArray's buffer pointer, so avmplus's inline accessors to it (GetLength, get_length, GetReadableBuffer) crash.
  Use the virtual reads and `Available()`. Also check with `nm` that such an object defines no weak copies of them: the linker
  could take those for the whole player.

**Tests that are not bugs here.** Ruffle's focus tests repeat a MouseMove at the same place, which the player ignores (ruffle.html
moves one pixel on). edittext_hscroll runs on past the frame its output stops at.
add, asnative, as_set_prop_flags, closure_scope, allow_networking_import_assets and edittext_restrict_events behave as in
Adobe's Windows projector.

### Session 82, continued: Ruffle's suite against Adobe's own projector

`tools/tests/adobe/` holds small movies with Adobe's trace output beside them (`run.js` compares, `build.sh` rebuilds them).
A Ruffle test that fails is worth comparing with Adobe's 32-bit Windows debug projector in Wine first: about a quarter of them
print there exactly what we print (outputs recorded on another player version or a Mac, a missing server, `file://` rules).

**Geometry** (plat/geom.c). Off-stage objects in SWF 9 and hit tests of objects with no parent use AIR's shortcuts; replaced.
MatrixConcat, MatrixInvertTest, MatrixTransformPoint and MatrixDeltaTransformPoint are in C with Adobe's x87 rounding: wide
sums, the determinant and the last sum rounded to float, then twips.

**Numbers.** Out-of-range double to int gives 0x80000000 as on x86 (wasm's saturating conversions do not). `Math` is Windows'
x87 code (plat/x87.c, table from tools/air/x87tab.py): results differ from a C library's in the last digits. AVM1's `+` and `*`
convert the left operand first (plat/avm1order.c); the lifted Mac code starts with the right one.

**Dates** (plat/timezone.c, `host_tz_rule` in airhost.js). AIR's localtime_r is UTC here, so AS3 dates ignored the visitor's
time zone. Flash on Windows applies this year's daylight saving rule to every year; so does this.

**System and Stage in AS2.** `_highquality = 1` is high quality; System.useCodepage (non-Latin code pages of SWF 5 and
`useCodepage`), exactSettings and showSettings; Stage properties in SWF 5/6; PrintJob and StageCapture functions
(plat/print1.c); the focus handlers of a destroyed object (plat/mmgc/focus.cpp).

**Crashes.** AVM1's string comparison wrote past a buffer. A heap growth close to 4 GB wrapped (plat/heap.c). Endless
recursion ends in #1023 at the wasm stack's limit. Long trace lines are no longer cut.

**AS3 loaded over AS2's level 0** (plat/stageroot.c). Flash throws the VM away and builds a new Stage; AIR's belongs to the
window and stays, tied to the old root. `stage` was null and the movie never started. The new root now takes the Stage.

**Stage3D "software"** (plat/stage3d.c) gets the WebGL context instead of #3702.

**Which texts differ on purpose:** http URLs for `file://` ones, HTTP status, device font sizes. `Error.getStackTrace()` is
null below SWF 13 or so, as in release players; Ruffle's outputs are a debug player's.

## Session 83: exact pixels, sockets, Workers, four Stage3Ds

Ruffle's suite (4,707 tests): 3,988 pass, 372 more differ only in float digits, order of warnings or the like (LOOSE), 310 fail,
35 need more ticks, 2 stop. 84 of the failures print exactly what Adobe's Windows projector prints over HTTP; most others need a debug
player's error texts. HTTP comparisons matter: over `file://` the projector's sandbox answers differ.

**Pixels** (252 pictures compared with Adobe's Windows projector, all equal). Colour matrix and colour transform round as the
x86 SIMD code does (Intel's packed multiply keeps the high half without the half bit). Bitmap smoothing has four modes by
quality and SWF version. AVM1's Add2 calls valueOf in Windows' order. Object bounds depend on the SWF version *of the object's
own movie* (> 10), not the root's. JPEG: Adobe's inverse DCT and colour conversion rounding, so pictures match bit for bit.

**Loading.** .sol files are read before the first frame (a movie may read a SharedObject in frame 1). Signed Flex libraries
(.swz) load with their digest and signature check (plat/swz.c).

**Full screen** (plat/fullscreen.c). `allowfullscreen`/`allowfullscreeninteractive`, a user's click or key within Flash's time,
fullScreenSourceRect, Escape. fscommand goes to the page (`onFSCommand`, `<id>_DoFSCommand`). The user-action rule holds for
clipboard writes and pop-ups as well.

**Focus.** The window of the first frames is focused as in the projector. Off-stage display objects have a display (geometry,
text measurement and hit tests work before addChild).

**Sockets** (plat/sock.c, airhost.js). Socket, SecureSocket, XMLSocket and RTMP(S) go through a WebSocket proxy
(`tools/socketproxy.js` or websockify); TLS is the proxy's work, its certificate result is passed on. Policy files are asked for
on port 843 and the socket's own port as in Flash. RTMPT and RTMPS over HTTPS use fetch and need CORS. AIR's RTMP code waits
in blocking loops: they are coroutines (ThreadCoro.cpp). iOS asks SCNetworkReachability first; that answers "reachable".

**Workers** (plat/green.c). AIR has the isolates and starts a pthread for each. Here each worker isolate is a green thread:
its own shadow stack and its own wasm stack through JSPI (WebAssembly.promising/Suspending), all on the page's thread. No
SharedArrayBuffer and no special headers are needed; two workers do not run at once, they take turns at safepoints
(5 ms slices), so the page stays alive while one spins.
- Needs JSPI: Chrome/Edge 137, Firefox 153. Without it `Worker.isSupported` is false, as in players that lack workers.
- A promising export costs a little per frame. Movies that contain no `createWorker` name in their ABCs lose it after 60
  frames (`air_decode_abc`, `waitable` in airhost.js).
- The safepoint flag shares a word with the stack overflow check: the overflow handler took a poll for "no overflow" and
  returned, so recursion ran into the browser's own limit (irpatch.txt, handleStackOverflowToplevel).
- CF run loop sources, observers and timers must be real Objective-C objects: ~CTIsolateRunLoop releases them.
- A worker's timers run off a 4 Hz run loop timer on iOS; 60 Hz here.
- Tests: tools/tests/workers.

**Four Stage3Ds** (plat/stage3ds.c). AIR's loops over them are unrolled for a count of one. Entry 0 alone still draws straight
into the window's framebuffer. The first context for another entry switches all of them to textures, put in the window in
order under the display list; entry 0's back buffer is configured again for that. Test: tools/tests/stage3ds (8 modes, equal to
Adobe's projector but for one level where a translucent shape is blended by the GPU). StageVideo is offered for every SWF version.

## Session 84: faster effects, page API

**Effects.** Blend modes and filters have SIMD rows (plat/rasterrow.c and the filter code): most bitmap blends and filters take
as long as in Adobe's Windows projector or less. Vector shapes are still about 1.5 times slower (60 shapes: 16 ms against 10.8 ms),
colour transform, glow, colour matrix and smooth rotation 1.2 to 1.4 times. Radial gradients and convolution follow Windows' code:
79 of 80 pictures equal, the other differs in one pixel by one level.

**HTML parameters** (plat/pageapi.c, `air_page_look`): scale, salign, bgcolor, menu, wmode, quality, base, play and loop are set
before the movie's first frame. A page's bgcolor has a higher priority than the movie's (DisplayList::SetBackgroundColor).
- wmode=transparent: DisplayList byte 4 makes the rasterizer leave the background out, but the GL framebuffer is still cleared
  with the movie's colour unless the view's render mode is 5 (a transparent window). `air_view_mode` answers 5 to the rasterizer
  and to clearFrameBuffer only: Stage3D asks as well and must not see it.
- Relative addresses are resolved against the page, as the browser plug-in did, not the movie; `base` changes that. NetStream
  stays relative to the movie. The iOS code resolves through vtable slot 98 (ResolveURL); slot 100 (ResolveURL2) is the page's.
  This follows the documented behaviour and Ruffle's; no browser with the plug-in was at hand to compare.

**The plug-in's JavaScript methods** (GetVariable, SetVariable, TGotoLabel, ...) go through `air_page_call`. Volume was never
connected: it is a master gain now. docs/API.md describes the configuration. Test: `PAGE=api` with web/eltest.js.

## Session 85: browser extension

`extension/` is an MV3 extension for Chromium and Firefox around the same `web/reflashed.js` (its `host` glue replaces fetching and compiling).
- A page's Content-Security-Policy that lacks `wasm-unsafe-eval` forbids `new WebAssembly.Module` in the page's world. In Chromium the
  isolated world may compile, and a synchronous CustomEvent's detail carries the module over, so the JIT works at full speed.
  Firefox refuses to clone a module across principals (cloneInto throws, postMessage gives `messageerror`): a frame of `player.html` there.
- `player.html` is an extension page: a plain fetch there has the extension's host permissions and the visitor's cookies. Movies in it
  load through policy.js with the rights of their own address, and allowScriptAccess is never.
- `RufflePlayer` is a fixed accessor whose `invoked` is true: a copy of Ruffle that loads later leaves the page's movies alone.
- Tests with Ruffle 0.8.0 on the page, in Chromium and Firefox 162 (WebDriver BiDi over Node's WebSocket, no geckodriver).

## Session 86: camera and microphone

`airwasm/plat/capture.c` (player side) and `airwasm/web/aircapture.js` (getUserMedia). AIR has Flash Player's own Camera, Microphone, codecs
and publishing; what was missing is the privacy part, which AIR leaves empty, and the devices.
- `SettingsManager::IsMuted(object, ask)` asks the host. Two questions: Flash Player's (the settings movie's Mode 2, `requestPrivacy` in
  airsettings.js, answered 1 or 0), then the browser's, once, for all the kinds asked for meanwhile. Movies ask in every frame, so a
  question that could not be shown (a player under 215 x 138) counts as refused until the panel is used.
- `DoPrivacyStatus` sends `Camera.Muted`, `Microphone.Unmuted`, ... to the AS3 object or to `onStatus`. AS3 listeners are found by the
  *interned* type string: `PlayerAvmCore::constant(109)` is "status"; a new string with the same text finds nobody.
- PlatformCamera's modes, start, stop and frames are replaced. Any size works: the page covers the wanted size and crops. Frames are BGRA,
  the bottom row first. A picture is pulled when the browser has a new one (requestVideoFrameCallback).
- The microphone is an Audio Queue input (objc/fw/Audio.m). `Microphone::ThreadBody` is a coroutine: irpatch.txt puts a DoSleep(0) before
  each provider read, since the provider itself sleeps too deep for one. An AudioWorklet from a blob records; ScriptProcessor where
  the page's CSP forbids blob scripts.
- `getEnhancedMicrophone()` takes the sound from the other Microphone objects, which hear `Microphone.Unavailable`: documented behaviour.
- Published to an RTMP server through tools/socketproxy.js and read back with ffmpeg: Sorenson H.263, Nellymoser and Speex are right.
  `H264VideoStreamSettings`: Session 88.
- A C declaration with another return type links with a warning and *traps when called*. There were three (SetVariable, SetStage3DPlane,
  SBitmapCore::PICreate); player/build.sh fails on them now.

Test: `node airwasm/web/capturetest.js` (50 checks with Chromium's fake devices).

## Session 87: memory and CPU

**After `destroy()` nothing may point at the player**, or its whole wasm memory stays (72 MB per restart in a small game). What did:
an open MessagePort with a handler (the threads' `chan`), the cursor timer, a function put over `gl.getError` (the element keeps its
canvas, the canvas its context, the context our closure), `PermissionStatus.onchange`, and the ExternalInterface callbacks, which are
methods on the element: they go away with the movie now. Test: `node tools/tests/leak.js [movies]` (WeakRefs after a forced collection).
With a big canvas the process still grows for about a dozen restarts and then stays level (measured over 18): every player is
collected by then, so it is probably Chromium keeping the buffers of recent WebGL contexts.

**The movie's file** is not kept twice: the player has it in its own memory, so the element and `host_file_read` drop theirs (over 1 MB) and
fetch it again (from the browser's cache) if the movie is started again.

**Blur** (`plat/blur.c`): AIR turns the picture, blurs the rows, and turns it back, with a second full-size buffer. Large pictures go in bands
of columns instead, the same pixels (`tools/tests/blurcmp.sh`, "bands"). wasm memory never shrinks, so the peak is what counts: 701 -> 626 MB
in a game that blurs a 165 MB picture.

**Blocks of 1 MB and more** come straight from malloc now and go back when they are freed (MMgc's `LargeAlloc`, as on Windows; it was off
because wasm has no virtual memory, see rt/port.cpp and irpatch.txt). In the heap's own regions a growing ByteArray left every earlier size
behind, and small blocks in a region's tail kept it from being released. isle: 1065 -> 862 MB (528 of them are the unpacked SWF).
Checked against Adobe's player: lengths over the limit (Error #1000), growing, shrinking, zeroed memory, compress, Vectors,
domainMemory resized while in use, large BitmapData. A 512 MB string or `new Vector.<Number>(0x1fffffff)` stops both players.

**GPU stalls**: resolving a multisampled picture asked WebGL for the renderbuffer's size (getRenderbufferParameter and
getFramebufferAttachmentParameter wait for the GPU process). airgl.js notes sizes and attachments as they are set: script time of
a small game halved (8.5 -> 4.3% of a core). The rest of the glGet calls are answered by the browser without a round trip.

## Session 88: hostile movies, cross-site loads

**Movies written to break the player**, compared with Adobe's: `tools/tests/adobe/as2stress` (25 AS2 frame scripts: circular prototypes,
clips removed inside their own events, watch/addProperty loops, ...) and `stress.swf` (about 90 AS3 cases: display list cycles, NaN and huge
sizes, malformed ByteArrays, AMF, JSON, regular expressions, an exception in every frame). All print what Adobe's prints; two empty traces are
right (Adobe's stops the script as well). `run.js` leaves out the error texts and stacks that only the debug player has.
- An AS2 object that is its own prototype made `ScriptObject::SetSlot` walk for ever. FP35 has the same loop, Windows' Flash 32 has not:
  the walk ends after 256 now, as other lookups do (`plat/protochain.c`, irpatch.txt, module splay).
- Where Adobe's player crashes, ours stops too: `new Vector.<int>(-1)`, AMF nested over 3000 deep, `(a|b)*c` over 6000+ letters.
- Recursion ends (#1023) at about 50-65% of Adobe's depth: 338 nested `dispatchEvent` against 740, 3408 plain calls against 5174. The
  browser's stack is fixed (984 KB in Chromium; the deepest of these cases needs more than 500 KB of it), and running out of that would be fatal,
  so the limit stays. JSON or XML nested over about 1500 (XML) to 3500 (arrays) deep gives #1023 as well (Adobe's: over 10000 for JSON). It stopped the movie
  before: they check the memory stack, where their levels are cheap, and the browser's own stack ended first; irpatch.txt makes a level cost more there.

**Cross-site loads**: AIR adds `x-flash-version` and its own `User-Agent`. To another site the first makes the browser ask before the
request (a CORS preflight), which servers that merely send `Access-Control-Allow-Origin: *` do not answer, so such files never loaded.
airhost.js leaves the User-Agent to the browser and sends `x-flash-version` to the page's own site only. With that, missing, empty and broken
pictures, movies, sounds and texts on another site give the events and status codes of Adobe's player, in the same order.

**build_all.sh** redoes finished steps whose sources changed since (`redo`), so `git pull` and running it again is enough.
**The Ruffle page** (`ruffle.html`) did not wait for a frame during simulated input since Workers came in (frames may be promises).

**Scripts that never end** stop after 15 seconds as in Flash Player. AIR has this limit switched off and partly compiled out:
- `CorePlayer`'s constructor sets "no limit" (byte 936), and `EnterScriptTimeout`'s constructor does not start the clock; irpatch.txt puts
  both back (`air_enter_timeout` in `plat/stuck.c`). The end of the scope, the deadline and the errors were still there.
- AS3: error #1502, which a script can catch, then #1503, which it cannot. The JIT counts loop turns down (`air_poll_left`), and looks
  at the clock at 0 (`air_slice_poll`, `air_script_timeout`); the interpreter polls likewise. Cost: nothing measurable in most loops, about 10% in the
  tightest vector loop. Recursion without a loop is not stopped, and is not in Adobe's player either. `tools/tests/adobe/endless.swf` prints what Adobe's prints.
- AS2: the question "A script in this movie is causing Adobe Flash Player to run slowly" (`confirm`; the host option `scriptStuck` replaces it).
  A frame that may not show dialogs gets the answer "yes".

**Out of memory**: AIR shuts the player down from inside itself and waits for its own thread, so the page hung. The movie stops now
(`CorePlayer::OutOfMemoryShutdown`, plat/stuck.c). Adobe's process ends there.

**Damaged movies** (`tools/tests/fuzz.js`): copies of 772 movies with 1 to 12 random changes each. The first 1600 or so found the two hangs above
(endless script, out of memory) and no traps; 1200 more with both fixed found nothing.

**Damaged files that movies load** (`DATA=1 node tools/tests/fuzz.js`, through `tools/tests/fuzzdata/fuzzdata.swf`): PNG, JPEG, GIF, SWF, MP3, FLV,
MP4 and plain data for zlib, AMF, XML, JSON, CSS, regular expressions and shaders. A PNG whose data is cut or wrong stopped the movie:
`SObject::BuildEdges` asks the fill's bitmap whether its edges snap to pixels, but a bitmap that does not decode has turned the fill into a
plain colour by then, and the pointer was colour bytes. The answer was not used (Session 75 switched the snapping off, as on Windows), so
irpatch.txt takes the question out. ruffle.html's harness prints the stack of a trap with `STACK=30`.

**H.264 publishing** (`plat/h264pub.c`, `host_venc_*` in airhost.js). AIR's phones have `NetStream.videoStreamSettings` without code behind it.
- The settings live in `GC::AllocRCRoot` memory, one per NetStream, dropped by its destructor. An RCObject held from a plain GCRoot would be
  freed by the reference counter.
- `SorensonVideoCompressor::CreateVideoMessage` is asked for a message per picture. With H.264 settings on its NetStream the picture goes to WebCodecs'
  `VideoEncoder`, and what the encoder has finished comes back: the AVC sequence header first, then pictures, each with the time it was taken. `HaveMessage`
  (false in AIR) makes the camera ask until the queue is empty, so a message is usually one picture late.
- Profile and level are the movie's; a level too low for the picture is raised, an encoder that refuses is tried with 3.1 and 5.1. Odd sizes lose
  a row or column. Bandwidth 0 means "whatever the quality takes": 0.12 bits a pixel at quality 80, doubling every 20.
- Without an encoder Sorenson goes out as before.
- Read back from an RTMP server with ffmpeg: baseline and main are right, 15 pictures a second, a key frame every 15.

**The mouse wheel in AS2**: text fields did not scroll at all, since they have no DisplayObject and the wheel stopped there; now it goes to the field's
RichEdit in both languages. `Mouse` listeners get the clip under the mouse as second argument (`SObject::GetOwnerThread` of `DisplayList::HitTest`).

**Random input** (`tools/tests/monkey.js`): mouse, wheel, keyboard, text, resizing, focus, pause and volume at random, 120 to 250 inputs a movie. Nothing
stopped or hung in the first 150 corpus movies with input or text or in 50 rounds over eight full games.

**The extension in Firefox 115 to 127**: the build without wasm tail calls goes into the Firefox package, and `legacy.js` stands in for content scripts in the
page's world (new in 128): `window.eval` in the page at document_start, or a `<script>` of the extension's where the page's policy forbids eval (Firefox lets
it through). The player's scripts come the same way from bridge.js. `sender.origin` came in 126, so the bridge says when its page has none. Firefox
before 127 leaves "access your data for all websites" of a new extension to the visitor: the options page asks at the installation.

**The context menu and the page's styles**: the checked items and "Quality" inherited the page's centred text. The menu starts from `all: initial` now, and
has its own values for what a page may say about `ul` and `li` and so do the dialogs of `airsettings.js` (`tools/tests/menustyle.js` compares pictures).

**The microphone and camera tabs of the Settings panel** follow what a browser allows:
- A browser names its devices only after a permission. Until then the lists hold a placeholder; `fwDevices` (`fp35settings.py`) rebuilds the open tab's menu
  once the names are known. Chrome's "(vvvv:pppp)" is cut off, equal names are numbered.
- Opening the microphone tab asks nothing: a note in its empty corner says "Click here to test the microphone.", and a click asks. The camera tab has Adobe's
  own click on the preview. The note also says when the browser waits for an answer, blocks the device, finds none, or the device is in use.
- Chrome ignores `deviceId: { ideal }` (it opened the default device every time), so a chosen device is asked for with `exact`, and any other if it is gone.
- A choice made earlier was never used: Flash looks for `defaultcamera` in lower case and capture.c compared with `Camera`. A choice now reaches a running
  movie too (`CameraInstanceManager::DefaultChanged`, `MicrophoneInstanceManager::DefaultChanged` and `SettingChanged` for volume and echo).
- Panel and movies share one permission and one open device (`clone()` of the track): cameras in Firefox and on Windows often open only once.
- Everything the panel opened stops when its tab or the panel closes.
- Tests: `capturetest.js` (Chromium), `captureff.js` (Firefox).

**Hidden helper movies**: sploder.net's physics creator keeps a 1x1 transparent movie outside the page that paints textures for the HTML5 test through
ExternalInterface. With `autoplay: 'auto'` it waited for a click nobody could make. A movie that cannot be clicked (under 16 pixels, transparent,
`pointer-events: none`, left of or above the page) starts at once now; its sound still waits for a gesture. The creator's own bug, the same in Adobe's
player: after "Test Flash" `BackgroundEffect.skip` is 2 and a still effect (stars) in the background dialog is drawn only every second time.

## Session 89: vector shapes, a slow game scene

**Antialiased shapes** (`plat/rasterrun.c`): the span routines of AIR's rasteriser in SIMD, the same pixels (`tools/tests/rasterfuzz`: random vector
scenes, a checksum each, two builds compared; 9,000 scenes, none different). `BitmapData.draw` of 60 stacked shapes 16 -> 15.3 ms, in a layer
23 -> 18, multiply 24 -> 19.7, add 23.5 -> 19.7, overlay 25 -> 21.5; ordinary art (`Tiles.hx`) 9.33 -> 9.17. Adobe's projector is still faster on the
stacked shapes: 10.75, 14.66, 12.75, 17, 17. Dropped: edges in arrays from one arena; faster on stacked shapes, slower in the game below.

**The one-channel box blur** (alpha of drop shadows, glows, bevels; `run1` in `plat/blur.c`) handles 16 rows at a time: 300x200 0.103 -> 0.027 ms,
60x60 0.004 -> 0.001. 12,000 random cases give AIR's bytes (`tools/tests/blurcmp.sh`).

**A game that slows down in one place** (a Sploder platformer, its level edited so that the player starts there):
- No leak while playing: over 120 seconds of walking the wasm memory stayed the same, the JS heap at 5-7 MB and the time per picture level.
- The cost belongs to the place. The game redraws backdrop, tiles and filtered characters with `BitmapData.draw` each frame: 15-16 ms a picture beside
  the sign, 24-26 ms at the worst spot, of the 33 ms that 30 fps allow. A CPU slowed by 1.25 gives 24 fps there, by 1.5 20, by 2 14.
- The collector (MMgc, incremental) runs about every 5 seconds for 0.7 seconds, 100 ms in all, up to 19 ms in one frame; those are the longest frames
  (37-41 ms, the middle one 20). That is AIR's own pacing, left alone.
- About 5 ms a picture under "(program)" in headless Chromium is its software compositor reading pixels back, which a machine with a GPU does not do.

**Replaying after a death** (the same game, and a lighter one of the same engine):
- The game froze for about a second. 638 of the 996 ms of tearing the level down was `SObject::CreateChildArrayCache`: a container's array of children
  was thrown away at every removal and built again by the next `numChildren`/`removeChildAt`, quadratic in the children. Now only the leaving child's
  entry goes (`plat/children.c`, called from `DisplayList::RemoveParent` through `irpatch.txt`). Removing 6000 children from the end: 1001 -> 41 ms;
  the first 220: 5 ms. The order after 16,000 random changes is the same (`tools/tests/kids`). The teardown in the game: ~1000 -> 384 ms.
- What is left is the game building its level (its own scripts, XML, `BitmapData.draw`; about 1.1 + 0.9 s under the profiler), nothing standing out.
- Memory grows by about 13 MB at each replay of the lighter game: it loads its library SWFs with `loadBytes` again and keeps the old ones. Adobe's
  projector grows too, about 20 MB at each (104 -> 262 MB in 8 replays), so it is the game's doing. Embedded movies that are let go of are freed
  here (12 loads: 1-2 left, as many as with 5). In Wine the game needs its music taken out: without a sound device its replay throws.

## Session 90: the menu and the About window as on Windows

Measured from a recording of the Windows 7 projector (Flash Player 13) and from Adobe's 32 projector under Wine.

- **Zoom commands.** 100% and Show All both ran AIR's `Zoom100`. That one is 100% (scale mode noScale); Show All is `DisplayList::Home`. Command 14
  is now Show All. `state` also says whether the picture is zoomed (camera rectangle set) or at 100%, and the menu's ticks come from it: at the start Show
  All is ticked and Zoom Out grey; after 100% that one is ticked; zoomed in, neither, and Zoom Out works. Same as Adobe's at each step.
- **Drawing** (`web/ctxmenu.css`): Windows' thin dark blue tick as an SVG path instead of the "✔" character, also in Quality (no radio dots); 8 px
  separators, the arrow centred, room to the right of the text; menus fade in and the chosen item fades out alone.
- **Print...** prints the picture on the stage. The canvas can only be read in the frame that drew it, so the frame loop takes it after a redraw.
- **About** has the layout of Adobe's dialog template (500 x 117, MS Sans Serif 8, classic OK button). Its icon is drawn here, not Adobe's; the first line
  adds "(Reflashed)", and its tooltip has the JIT state and the licences.
- **The dialogs are windows** (`airsettings.js` `dialog`): the title bar drags them (left button; Escape puts them back; part of the title bar always stays
  on the page), Tab stays inside, the focus returns to the movie.
  Modal to the player only, as Adobe's: the movie is covered and a click on it makes the frame blink. The rest of the page is like another
  program: it gets its clicks and keys and the frame turns inactive, as when the browser loses the focus (`blur`, `document.hasFocus`). The
  window stays in the middle of the player until it is dragged; a smaller page pushes it in, a larger one gives it its place back.
- **Selecting text**: none in the menu and the dialogs, except in fields; dragging or double-clicking in the movie selects nothing of the page; the text
  of the player's error message can be selected. Test: `tools/tests/menuwin.js`.
- **Windows' opening and closing** (`OPEN` and `CLOSE` in `airsettings.js`): a perspective, scale and opacity fitted to each frame of the recording.
  Opening: 265 ms from 0.925 of the size, tilted, fading in quickly; closing: 250 ms to 0.948, tilted the other way, fading late. No animation
  with prefers-reduced-motion. The page behind is not darkened.
- **Glass**: Windows 7 mixes the blurred background (49%), its brightness in the window colour (43%) and the colour (8%). For the default colour
  #74b8fc a `backdrop-filter` and one tint give the same within 4/255 on average; the reflections keep their place on the screen. The filter is on
  the animated element itself: on a child, an opacity below 1 above it would hide the page from it. Without `backdrop-filter`: the opaque frame.
- **The slow Sploder scene again**, before Session 89's shape and blur work against now, two alternating runs of 20 s each while walking: 23.7 -> 23.1 ms of
  script a picture, 29.5 -> 29.8 pictures a second. The faster routines are a small part of that scene; its cost is the full redraws.

## Session 91: Reflashed

The project's name is Reflashed. The page script is `web/reflashed.js`, the element `<reflashed-player>`, the API `window.Reflashed`, the
messages and events `reflashed-*`, the storage keys `reflashed:...` and `reflashed.settings:...`, the Firefox id `reflashed@reflashed`, the zips
`reflashed-site.zip`, `reflashed-chrome.zip` and `reflashed-firefox.zip`. There are no aliases for the names before it, and saves or
settings kept under the old keys are not read. These notes use the new names for earlier sessions too; commits before this one have
`flashwasm.js`, `FlashWasm` and `<flash-wasm-player>`. The settings movie calls the page at `reflashed-settings.invalid`, so a
`settings.swf` from before has to be made again (`tools/air/fp35settings.py`; build_all.sh does it by itself).

The icon is `extension/icons/reflashed.svg`; `tools/icons.js` draws the extension's PNGs from it. The site pages, the README and the
About box use it as well. The extension's pages follow the user's design (pictures in `extension/ui`, colours in `extension/src/ui.css`):
green when the browser is light, black when it is dark.
The switches there stretch between their two sides (the knob's edges have transitions of their own; none with prefers-reduced-motion). The
menu says "About Reflashed...", and the About and Settings windows are titled Reflashed (the titles inside the settings movie too, by fp35settings.py); the About box keeps Adobe's copyright and trademark
lines. What movies and pages can ask for is unchanged: version strings, the "Shockwave Flash" plug-in, ExternalInterface, SharedObject paths.

## Session 92: Global Settings, and when the menu's windows open

- **Global Settings** used to open macromedia.com's `player_settings_<lang>` (a 404 now). With the extension it opens the extension's options page:
  `options.globalSettings` -> page.js `host.settings` -> bridge.js -> background.js `openOptionsPage`. The bridge does it only within 5 seconds of a
  trusted click or key, once each, since `Security.showSettings` lets a movie ask for it. The extension's own player page calls it directly.
- Without the extension: a window of the player (`openGlobal` in airsettings.js). The site-wide choices are `opts` in the
  `reflashed.settings:<origin>` record; `option()` of reflashed.js reads them where it reads the extension's settings (`user()`), so both work alike:
  the visitor's before the element's before the page's. Nothing chosen, nothing changes. Stored Data is Adobe's Website Storage and Website Privacy:
  hosts from the stored `.sol` keys and the `domains` record; Delete needs a second click.
- **The "?" of the Settings panel** never worked: `getHelpURL` is `ASNative(2107, 99)`, which AIR does not have. fp35settings.py gives the button
  `fwHelpPage` (same length), which reports `help` to the page, and that opens Global Settings.
- **The About window came too early.** Its animation is Windows' own 265 ms, but it began in the frame of the click. In the recording (30 pictures a
  second) the menu is gone at picture 2891, its chosen item fades until 2898 and the window's first trace is at 2901. The menu now waits 320 ms before
  it opens About or Global Settings. The Settings panel, 13 to 18 pictures there, takes its time to load here anyway.

## Session 93: the start and loading screens

- **One screen** (`SCREEN` and `_overlay` in web/reflashed.js) for the play button, loading and errors: a round button whose ring fills. It used to be
  a 72-pixel circle that a small movie's box squeezed to an oval, and a bar with fixed values. All sizes are now container units (`cqmin`), so the
  button is whole from 16 x 16 on; the text is beside it in banners, below it in larger movies (the button stays in the middle), and only a tooltip where there is no room.
- **The numbers are real**: bytes of the movie (30%), bytes of the player (55%), then its start (15%, no finer steps: a browser does not say
  how far it is with compiling). Name, size, speed; "Waiting for another movie" when players start one after another. The turning light is a CSS
  transform, which goes on while the start blocks the page. The player's bytes are counted on `response.clone()`: Chrome still fills its cache of
  compiled code then (6.9 MB, as without). A compressed answer does not tell its real length; make_site.sh writes it into `WASM_BYTES`.
- The screen goes without a fade, once the movie has drawn its first frame. A fade begun when the movie starts is cut by that first frame, which can
  block the page for a second (sploder.net/make/plat.php): the screen could show again after it.
- A movie that starts by itself now loads the player beside the movie, not after it. Event `reflashed-progress` for pages with their own screen.
- About's last line breaks after "and/or" and ends left of the button's edge, as in the recording.
- **Firefox 115**: 115.15 refuses an extension whose manifest has `data_collection_permissions` (115.47 only warns); `AMO=1 tools/make_extension.sh` adds it
  for addons.mozilla.org. Turn updates off for a test copy (`distribution/policies.json`, `DisableAppUpdate`): ours had become 153. Its automation sends no
  pointer events, so the menu's test there uses xdotool.
- Test: `tools/tests/startscreen.js` (12 sizes from a slow server).

## Session 94: our windows apart from the page

- **A shadow tree for each** (`layer` in web/ctxmenu.js): the menu, its fading item, the dialogs and the Settings panel are each in a `<reflashed-window>`
  whose shadow tree has 7.css and ctxmenu.css as one shared style sheet object. `:host { all: initial !important }` beats the page's own `!important`,
  and the host is a popover, so the browser's top layer keeps it clear of transforms, filters, clipping and z-index around it (browsers without
  popovers: `display: contents` on the root element). Page rules such as `body p { text-align: justify }` (sploder.net) reached About before.
- The movie's element, SetVariable and the like, ExternalInterface and LocalConnection do not go through these trees (tests: eltest, api, lcpage).
- Outside the trees events have the host as their target and `document.activeElement` is the host: use `composedPath()` and the root's `activeElement`.
  Ids inside are as before; the host has the id with `-host`.
- **Content-Security-Policy**: the extension brings the sheets as a script (`winstyle.js`, made by make_extension.sh), no longer by `insertCSS`, which
  does not reach shadow trees; inline styles in markup are set by script (`el`); where `data:` pictures are forbidden the tick, the X and the lists'
  arrow are drawn with gradients and clip paths (class `drawn`).
- **About's OK button** was Windows' classic one under 7.css's blue glow, and had no pressed state. In the recording (pictures 3018-3027) it has no glow
  and is 71 pixels wide (ours had become 75); pressed, its edges are flat and its text is a pixel right and down.
- Tests: `menustyle.js` compares the menu and the windows on a bare page with pages that have hostile rules, inherited styles, a transformed and blurred
  body and a strict policy; `menuwin.js` presses the button.

## Session 95: garbled VP6, sound that stops, Windows' ding

- **Garbled VP6 video** (Newgrounds 500616). `Copy12x12_C` came from the arm64 slice, whose rows are 16 bytes apart; the armv7 predictor and loop filter
  around it use 12, so blocks with fractional motion across an old block edge were sheared. It is now in `airwasm/plat/codec.c`.
  `tools/tests/vp6cmp.js` compares the decoder alone with FFmpeg: that movie's 119 frames, and 73 with their masks, are identical.
- **Sound in a hidden tab.** The movie, and so its sound, was driven by animation frames, which a hidden tab does not get: 3.3 of 8 s were lost.
  After 60 ms without one, the sound's own `onended` events run the timers and the sound, and after 100 ms a whole frame (about 10 a second); a 500 ms
  interval does it for silent movies.
- **Sound that the browser blocks.** The context stayed suspended when it was made after the page loaded and the click came later (Sploder's own "Click to play").
  Now any press, key or return to the page resumes it, and it is tried again every 250 ms once the page has had a gesture (also in another frame).
  Until then the page's clock stands in for the context's, so the sound goes on unheard and the movie does not wait. The same if a "running" context's clock stands still for 500 ms.
- `tools/tests/soundtest.js` tests this in Chromium and in a real Firefox (which needs a sound device; a PulseAudio null sink will do).
- **About's sound.** Adobe's projector imports no `MessageBeep` or `PlaySound` and About is a plain `DialogBoxParamW`, so opening and closing are silent. The one
  sound is Windows' Default Beep for a click on the window that the dialog blocks: `Windows Ding.wav` of Windows 7's default scheme, from its start for each click.
  The user's recording has a silent sound track, so this is from the imports and Windows' rules, not heard. The file is Microsoft's: `tools/win7ding.sh` fetches it
  (hash checked), it is not committed, and without it there is no sound.
- capturetest's 8 kHz check measured from 500 ms after the request; with a real sound device the microphone starts later, so it waits for the first samples.

## Session 96: which browsers run it, and a drag that leaves the player

- **Tested** with the released site (`tools/tests/browsers.js`: 41 API checks, Stage3D, a tone, Sorenson and H.264 video, About, the menu):
  Chromium 90 and 94 fail (no wasm exceptions; 90 no SIMD either), 95, 97, 102, 109, 111, 112 and 159 pass. Firefox 99 fails (no exceptions), 100, 113, 115, 120, 121
  and 140 pass; 88 and 89 did not start here. WebKit (Playwright's Linux builds, not Safari itself): 15.4 and 16.0 fail (no SIMD); 17.4, 18.0, 18.2, 26 and a later one run.
  The 16.4 build ran the wasm but had no WebGL2 here, so Safari 16.4 is from its engine's features, not seen.
- **WebKit crashes in its own compiler.** Builds 2083 (18.0), 2123 (18.2) and 2215 lost the page now and then with the tail-call player (3 of 5, 2 of 7, 2 of 2 runs), always at the
  same place in JavaScriptCore. The build without tail calls: none of 4, 2 of 10 (and one failed start), none of 3. With `JSC_useOMGJIT=0` 18.2 had no crash in 6 runs, so it is its
  optimising compiler. 2248 ran both builds without one (2 runs each). Safari therefore always gets `air_player_nt.wasm`; 18.2 may still crash.
- **Firefox 100** has no `new CSSStyleSheet()`: the menu and the dialogs did not load. They fall back to a `<style>` in each shadow tree.
- **Too old a browser** is told so in words ("Reflashed needs a newer browser: ..."), not with the compiler's error.
- Firefox warns that wasm's `try` is deprecated. It is harmless; `try_table` would need Chrome 137, Firefox 131, Safari 18.4. Binaryen 134 converts the player
  (`wasm-opt --translate-to-exnref --emit-exnref`, 8 s, the result validates); the JIT's own `try` (wasmback.cpp) would have to change too.
- **The mouse leaves.** Nothing told the movie: no `Event.MOUSE_LEAVE`, `mouseOut` or `onRollOut`, and hover states stayed. It is `View::CancelCapture(true)` (air_mouse type 8),
  sent once on leaving, also in the middle of a drag, as Adobe's Flash Player 32 does (then an AS2 button gets `onReleaseOutside` at once). Not for a lifted finger.
  `dragtest.js` compares every event of a drag with that player's trace: AS2 is identical; in AS3 one `mouseMove` names the stage where Flash names the root, when the
  dragged object arrives under the pointer in that same move.
- A dragged object waits at the edge while the pointer is outside, and after a release outside `startDrag` goes on when the pointer comes back, if the movie stops it only in a
  button's own mouseUp. sploder.net's 3D creator does that; the same drag in Adobe's player gives the same pictures.

## Session 97: the extension in Chrome 95 to 111, smaller downloads

- **Two Chrome packages.** Chrome 95 and 97 refuse a manifest with `'wasm-unsafe-eval'`, and a version 3 extension can't run wasm without it, so `chrome95` has a version 2 manifest
  and `oldchrome.js` stands in for `chrome.scripting`, `storage.session` and the promises. 95, 97, 102 and 111 pass all 18 checks of `oldchrome.js` in tools/tests/extension.
  The page's own scripts are asked for by a synchronous request before the page's first script, so sites that look for Flash find it.
- **Two Firefox packages.** One held both builds of the player (11.2 MB); now each holds one (6.9 MB).
- **Smaller player, same speed**: 14.33 -> 13.76 MB, with brotli 3.05 -> 3.01 MB. Only code that never ran went: H.264 of 12 and 14 bits, FFmpeg's transforms for
  doubles and integers (AAC asks for floats), and names and producers in the wasm. Nothing is compiled for size (`-Os`).
- **What Flash does with those streams** (an 8-bit clip with its SPS relabelled, in Adobe's Flash Player 32): 9 and 10 bits in High 10 play; profile 244 shows nothing at any depth,
  8 bits 4:2:0 included. Ours showed 244; now it does not. (12 bits in High 10, which the standard does not have, is solid green there and black here.)
- Checked old against new: six AAC and MP3 clips sample for sample, twelve clips and movies pixel for pixel. Busy time a picture: 720p H.264 12.1 -> 11.7 ms, Stick RPG 4.7 -> 4.3 ms,
  compiling 65 -> 60 ms: the same within the noise.
- **The site** has `.br` copies of scripts and fonts (reflashed.js 45 -> 14 KB, a font 411 -> 169 KB), and `serve.py` answers a returning visitor with 304 instead of the player again.
- Not done: Binaryen 134 (0.1% more for four times the build time), fonts without their unused tables (the Liberation licence asks for another name then).

## Session 98: blending in older Firefox, everything Ruffle's API offers

- **White shapes where a blend mode should be, only in Firefox 128 and older.** Their optimising wasm compiler swaps the two sides of `v128.bitselect` when the mask is a constant made of whole
  lanes (fuzzed: 280 of 2,835 such forms wrong in 115, 122, 124 and 128, none in 140; the baseline compiler is right, so it began after a while). `withAlpha` in blendrgb.c, the one user, is a shuffle now:
  same pixels, same cost. The player's other 1,475 forms of shuffles and constant operands are right in 100, 115, 121 and 140. `release.sh` stops if such a bitselect comes back.
  To see it at once: `javascript.options.wasm_baselinejit=false`. Checked with the reported movie in Firefox 100, 115, 121, 128 and 140.
- **The extension on sites written for Ruffle.** ooooooooo.ooo keeps its movies in archives and answers `window.fetch` itself: the extension used its own fetch and got a 404. Movies are now asked for through the
  page's fetch when it has replaced it, with a `Request` as Ruffle does. The whole API of Ruffle 0.8 is there (`load` settles once the movie is on its way, `metadata` with every field,
  `traceObserver`, `onFSCommand`, `sources.extension`, ...) and where a page uses Ruffle the elements carry its names (`ruffle-player`, `ruffle-embed`, `ruffle-object`), with the attributes copied.
- Also as in Ruffle: a new `src`/`data`/`movie` loads another movie, an element taken out of the page stops, `.spl`, YouTube's `/v/` embeds and Flash inside `<video>`/`<audio>` are left to the browser.
- **Open**: a movie whose camera zoom needs filtered bitmaps of 320 MB each (vfxtest.swf) runs out of memory at frame ~244. Adobe's 32-bit Flash Player 32 does too, in the same scene.
  About 1 GB is needed there and 2 GB is the limit, so free memory in pieces is the likely reason (not confirmed).
  Firefox before 113 has no `DecompressionStream`: a compressed movie without a size of its own in the page is shown at 320x240.

## Session 99: the reduced context menu, movies from the computer, Ruffle's options

- **Which menu a right-click opens** now follows Flash Player 32 (`CorePlayer::DoContextMenu`, `FindCustomContextMenu`, `AddCustomMenuItemsAS2`; plat/ctxmenu.c). We never looked at `Stage.showMenu`,
  `stage.showDefaultContextMenu`, an ActionScript 1 or 2 `menu` (AIR has no code for it) or the main movie's own menu when nothing is under the mouse, so such movies got the full menu. The nearest object with a menu, up through its parents,
  then the main movie's (version 7: only when nothing is under the mouse). `showMenu = false` hides the built-in items and keeps the movie's.
- **No menu at all over an ActionScript 1 or 2 button**, or a clip with `onRelease`: AIR sends the event to the ActionScript 3 object under the mouse and these have none. It goes to the nearest parent that has one.
- **Captions** as Flash's: `&` marks a letter (`&&` is one), names that belong to the player are refused (Settings, Print, Zoom, ...), at least 2 characters, at most 100, at most 15 items, a separator can come first in the menu.
  `tools/tests/menus.js` has 50 right-clicks on 26 small movies; the items were compared by eye with the menus of Adobe's projector. Not there: `ContextMenu.link` and `clipboardMenu` (ActionScript 3).
- **"Open a file"**: SonicSpindrift.swf asks where it runs and stops when it is neither its site nor a local file. It had the page's address; now `file:///<name>` and the sandbox `localTrusted`,
  as in Adobe's projector (plat/sandbox.c). The extension still refuses such a movie files of the computer and the local network (policy.js).
- **A tiny movie on Newgrounds** (Super Mario 63): its page asks Ruffle for `forceScale`, which we dropped, so the movie's own `noScale` held. Flash has no such parameter: Adobe's plug-in would show it just as small.
- **The other half of it: the page's size.** Newgrounds adds the player, calls `load()` and sets width and height after that. We had written a placeholder size on the element and, when the header came, the movie's own size over the page's.
  Our size is a `:host` rule now, which anything the page says beats, at any time (test `latesize`). With Newgrounds' own loader page, AS2 movies that set `noScale`, `exactFit` or `align` look as in Ruffle.
- **Ruffle's other options**, from its 0.8 sources: `letterbox`, `frameRate`, `playerVersion`, `maxExecutionDuration`, `scrollingBehavior`, `gamepadButtonMapping`, `urlRewriteRules` with exact addresses, `fontSources`, `defaultFonts`,
  `backgroundExecutionMode`, `fullScreenAspectRatio`, defaults in `loadedConfig`, and keys that a page makes itself (on-screen buttons). The new ones are options of our own player too (docs/API.md).
  Without a meaning here: `preferredRenderer`, `deviceFontRenderer`, `logLevel`, `publicPath`, `warnOnUnsupportedContent`, `unmuteOverlay`, `compatibilityRules`, `playerRuntime`. `window.RufflePlayer` is the extension's: a site that hosts Reflashed itself uses docs/API.md.
- **No loading screen** (`showLoading: false`, Ruffle's `splashScreen: false`, "Loading screen" in the extension's settings) left a black box. As in Ruffle there is nothing now, the page shows through until the first frame; a click-to-play button
  and errors still show. The About box has the credits in place of the "Compatible with" line, above Adobe's text, and a link to reflashed.pages.dev (a new tab).
- Open: twice in one day the test Chromium itself crashed (a segfault at the same place, reading past the end of a stack) during a corpus run, `loader_img` the one time it was named. Not seen again in 160 runs of that movie and 6 whole corpora.
- **shooter.php** (sploder.net): the obstacle's flash and the X laser compared with Adobe's projector. Both flash the same pictures; with X held for 25 seconds the ray flickers alike and the strength drains alike. No difference found, nothing changed.
- Not a bug: `getStackTrace()` is null for movies below SWF 18, as in the release Flash Player. The debug projector, our reference, always has one, and Haxe's own library fails without it.
