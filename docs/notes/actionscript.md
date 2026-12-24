# What scripts see

Classes, versions, domains, numbers, time limits, Workers, Pixel Bender: where AIR differs from Flash Player.

## Classes AIR leaves out

**APIs.** ContextMenu, ContextMenuItem, ContextMenuBuiltInItems and NativeMenuItem.enabled are AS3 stubs in AIR's
avmglue ABC: native/as3-api/patch_avmglue.py makes 31 of their methods native (platform/page/context_menu_classes.c),
with real constructors. Relative URLLoader/Loader paths resolve against app:/ (the bundle): a bundle miss is fetched
next to the SWF (platform/system/file_system.c -> host_bundle_fetch). Sockets fail as on a machine with no network
(connect thread run inline: the page has no threads); AVCaptureDevice reports no devices.

## Application domains, and the API web movies see

creator5_b21.swf stopped at "VerifyError: Error #1053" then "ReferenceError: Error #1065". So the whole built-in API was
compared with Flash Player's, so that every SWF sees what it would in the browser.

- **The movie's own domain.** The editor loads an embedded haxe SWF (its texture generator) with
  `LoaderContext(false, new ApplicationDomain())`. That SWF defines `flash.Boot` (with an instance `init`) and
  `haxe extends flash.Boot` overriding `init`; the editor itself has a different `flash.Boot`. In Flash Player the
  loaded SWF is a sibling of the editor's domain (both children of the system domain), so it gets its own Boot. AIR's
  runtime sets the main SWF's DomainEnv (ScriptPlayer+1500) to the player builtins' own (Runtime::initCommon and
  runtime::playContent), so the editor's classes went into the domain flash.* lives in, every new ApplicationDomain
  inherited them, and `haxe` overrode a Boot without `init`: #1053, then #1065 for the movie's document class. Found
  with temporary wrappers around Domain::newDomain / DomainEnv::newDomainEnv / DomainMgr::addNamedTraits /
  AvmCore::prepareActionBlock (the main movie's pool had the player pool's domain). Fix: `ir-patches.txt` renames those
  two writes to `reflashed_root_domainenv` (platform/script/movie_environment.c), which keeps the domain
  PlayerAvmCore::GetToplevel has already made (the security domain's, a child of the player domain) and gives it to the
  content player. ApplicationDomain.currentDomain now holds the movie's classes (getQualifiedDefinitionNames was empty
  before). currentDomain.parentDomain is still null (AIR's get_parentDomain hides a toplevel's root domain; FP35's code
  is the same). New corpus test `app_domain` (assets/adchild.swf from assets/adchild.hx). The Physics Puzzle Maker opens
  with its textures.
- **API versions.** avmplus marks a name with the API version that introduced it (a U+E000+660+v character at the end of
  its namespace URI); a movie sees names up to its own version, in its series. AIR's core runs the AIR series
  (AvmCore(gc, kApiVersionSeries_AIR)) and gives a SWF 16 movie AIR_3_3, which also sees every AIR-only name: a web
  movie could see flash.filesystem.File, SQLConnection, StageWebView, URLRequest.userAgent... Flash Player runs the FP
  series, where AIR-only versions become VM_INTERNAL. `ir-patches.txt` makes PlayerAvmCore's core FP-series and renames
  `getDefaultAPI`; platform/script/movie_environment.c turns AIR's version into its FP twin (kApiVersionSeriesTransfer:
  SWF_16 for AIR_3_3), as Flash Player's getDefaultAPI picks from the SWF version (FP35: SWF 10 -> 7, 11 -> 10, n ->
  2n-12). AIR 32's table: 77 versions, latest AIR 75, latest FP 74, 76 VM_INTERNAL. The FP series is 0, 2, 5, 7, 10,
  then the even versions from 12.
- **The diff.** native/as3-api/diff_api.py reads the builtin and avmglue ABC from AIR's IR (AbcData, PlayerAvmCore) and
  from the FP35 Mach-O (symbols avmglue_abc_data / _length) and compares classes, functions, constants and every public
  member (kind, final/override, signature with defaults, slot types, getter/setter) at a SWF version (`--swf 32`).
  Before: 126 AIR-only names, 163 FP-only. With the FP series alone: 26 AIR-only classes still visible (unversioned in
  AIR's ABC: NativeApplication, NativeWindow, HTMLLoader, URLRequestDefaults, XMLSignatureValidator, ...) and ~70
  members (MouseEvent.clickCount/commandKey/controlKey, Socket.remoteAddress..., Event.CLOSING..., FocusEvent.direction,
  Capabilities.languages, DRM extras), plus names Flash Player versions differently (System.disposeXML FP 10.1,
  MouseEvent.RIGHT_CLICK SWF 15, SecureSocket SWF 13, VideoTexture).
- **flash_api.py** (run by patch_avmglue.py on its copy of avmglue's ABC) gives those names AIR_1_0's marker (hidden,
  and a subclass may define the same name without #1053) or Flash Player's marker; tables from `diff_api.py --plan`. It
  adds ContextMenuBuiltInItems.clone (an AS3 body: a new instance with the eight flags), so avmglue has one method more:
  `ir-patches.txt` gives AIR's NativeInitializer 5572 methods and 363028 bytes (patch_avmglue.py pads to the original +
  4096). Left alone: NativeMenu / NativeMenuItem and their members (ContextMenu's bases: renaming them made
  ContextMenu's overrides illegal, #1053 numItems), the ContextMenu family's AIR overrides (items, numItems...;
  ContextMenu is final in Flash Player, so no movie can clash), names newer than AIR 32's VM knows (> 735).
- LocalConnection.isPerUser was already there (FP_10_0_32): the first diff counted the FP series as the even versions
  and missed it.
- After: no AIR-only name visible at any SWF version. FP-only left: TVSDK / Primetime (135, com.adobe.tvsdk._), the AV_
  streaming classes (flash.media.AV*, AVLoader, flash.events.AV*, avSendToURL), DRMMetadataEvent, StageVideo.
  attachAVStream, AuthorizedFeatures.enable*, NetStream.resetDRMVouchers. Still different: constructors keep AIR's extra
  optional arguments (MouseEvent, KeyboardEvent...), Context3D.drawToBitmapData its two extra optional ones,
  InteractiveObject.contextMenu is typed NativeMenu (Flash Player: ContextMenu), ContextMenu/ContextMenuItem are not
  final.
- New corpus test `api_surface` (SWF 16: File/NativeApplication/Worker hidden, a MouseEvent subclass with its own
  clickCount, a Socket subclass with its own remoteAddress, ContextMenuBuiltInItems.clone, System.disposeXML).

## Bug compatibility by SWF version

algorithmcrew_109.swf (SWF 10, Sploder's Algorithm Crew) threw an uncaught ArgumentError #2109 when a mission started:
its setter `state` calls gotoAndStop(_state) on a clip whose current frame label differs, here with an empty label on a
clip without scene data. MovieClipObject::gotoFrame (same code in FP35) then throws #2109 only when the current
BugCompatibility has its first PlayerBugCompatibility bit (SWF 11 and up); Flash Player ignores the goto for SWF 9
and 10. AIR's Runtime::initCommon gives the main movie's ScriptPlayer InitBugCompatibility(34), the latest (AIR
application content); Flash Player derives it from the SWF version (ScriptPlayer::SwfBugCompatibility,
CalcBugCompatibilityVersion: SWF 9 -> 0, n -> n - 9). `ir-patches.txt` points initCommon's two calls (call or invoke:
lowerinvoke runs first) at platform/script/movie_environment.c's reflashed_init_bugcompat, which leaves it unset, so the
lazy path uses the SWF's version. The game now plays (Mission Alpha, No Locks).

Debugging: the throw trace (`&jittrace=4`) now also prints the ActionScript methods on the stack (MethodFrame chain,
innermost first).

## The desktop API; Pixel Bender; numbers and dates

What AIR for iOS does otherwise than the desktop browser plug-in, found by comparing the built-in ActionScript of both
(diff_api.py, diff_bodies.py), by our own movies in Adobe's projectors (airdiff, clip, hit) and by Ruffle's 4,700 SWF
tests (their output.txt is Adobe's). AIR's side of each is replaced through `weak-symbols.txt`, `ir-patches.txt`, plat
and class_bodies.py.

**API** (capabilities.c, class_bodies.py). AIR leaves desktop classes out or stubs them: Capabilities, printing (a
refused job as without a printer), System, User-Agent, cursors, no microphone, full `toString()` of every event.
Clipboard has its AS3 bodies here: formats in the order they were set, deferred handlers, object references. The
browser's rule for it is kept: writing needs a user action (#2191), reading only in a paste (#2179); Adobe's projector
lets a movie write at any time.

**A native class has no room for new slots**: the VM allocates sizeofInstance bytes. Clipboard's added slots first
overlapped its C++ fields, then lay past its end. Its `avmglue_classEntries` entry and `createInstanceProc` had to grow
(`ir-patches.txt`, 60/48).

**Pixel Bender** (platform/shaders/). AIR for iOS keeps the shader interpreter (ssmir) and leaves the bytecode loader
out, so Shader, ShaderFilter, ShaderJob, beginShaderFill and blendShader did nothing. The loader turns the bytecode into
ssmir's opcodes and fills in ShaderData. `tests/movies/adobe/shaders` has every instruction with what Adobe's player
computes.

- Words are big-endian; the 16 bit register and integer fields inside them are swapped.
- Flash's own bugs are kept: `equal` on vectors compares with the first source component, `notEqual` on matrices has no
  result.
- ShaderJob works on threads: ShaderJobManager::Thread is a coroutine now, or no job would ever run.
- AIR scrambles ByteArray's buffer pointer, so avmplus's inline accessors to it (GetLength, get_length,
  GetReadableBuffer) crash. Use the virtual reads and `Available()`. Also check with `nm` that such an object defines no
  weak copies of them: the linker could take those for the whole player.

**Numbers.** Out-of-range double to int gives 0x80000000 as on x86 (wasm's saturating conversions do not). `Math` is
Windows' x87 code (platform/system/x87_math.c, table from native/platform/system/x87_tables.py): results differ from a C
library's in the last digits. AVM1's `+` and `*` convert the left operand first (platform/script/avm1_operand_order.c);
the lifted Mac code starts with the right one.

**Dates** (platform/system/time_zone.c, `host_tz_rule` in src/player/host/). AIR's localtime_r is UTC here, so AS3 dates
ignored the visitor's time zone. Flash on Windows applies this year's daylight saving rule to every year; so does this.

**System and Stage in AS2.** `_highquality = 1` is high quality; System.useCodepage (non-Latin code pages of SWF 5 and
`useCodepage`), exactSettings and showSettings; Stage properties in SWF 5/6; PrintJob and StageCapture functions
(platform/page/print_job.c); the focus handlers of a destroyed object (platform/mmgc/focus.cpp).

**AS3 loaded over AS2's level 0** (platform/script/stage_root.c). Flash throws the VM away and builds a new Stage; AIR's
belongs to the window and stays, tied to the old root. `stage` was null and the movie never started. The new root now
takes the Stage.

## Workers

**Workers** (platform/threads/green_threads.c). AIR has the isolates and starts a pthread for each. Here each worker
isolate is a green thread: its own shadow stack and its own wasm stack through JSPI (WebAssembly.promising/Suspending),
all on the page's thread. No SharedArrayBuffer and no special headers are needed; two workers do not run at once, they
take turns at safepoints (5 ms slices), so the page stays alive while one spins.

- Needs JSPI: Chrome/Edge 137, Firefox 153. Without it `Worker.isSupported` is false, as in players that lack workers.
- The main thread can wait for a worker only in a turn that began on a JSPI stack, which costs a little per frame and
  lets Chromium's heap profiler crash (`building-and-testing.md`). Its first frame runs in the same call that reads the
  movie, so the page looks for the name `createWorker` in the SWF before it starts
  (`src/player/host/engine/worker-code.ts`). Movies that name `Loader`, or are packed with LZMA, may wait in their first
  60 frames; after that a loaded movie's code tells (`reflashed_decode_abc`).
- The safepoint flag shares a word with the stack overflow check: the overflow handler took a poll for "no overflow" and
  returned, so recursion ran into the browser's own limit (`ir-patches.txt`, handleStackOverflowToplevel).
- CF run loop sources, observers and timers must be real Objective-C objects: ~CTIsolateRunLoop releases them.
- A worker's timers run off a 4 Hz run loop timer on iOS; 60 Hz here.

## Movies written to break the player; scripts that never end

**Movies written to break the player**, compared with Adobe's: `tests/movies/adobe/as2stress` (25 AS2 frame scripts:
circular prototypes, clips removed inside their own events, watch/addProperty loops, ...) and `stress.swf` (about 90 AS3
cases: display list cycles, NaN and huge sizes, malformed ByteArrays, AMF, JSON, regular expressions, an exception in
every frame). All print what Adobe's prints; two empty traces are right (Adobe's stops the script as well). The
comparison leaves out the error texts and stacks that only the debug player has.

- An AS2 object that is its own prototype made `ScriptObject::SetSlot` walk for ever. FP35 has the same loop, Windows'
  Flash 32 has not: the walk ends after 256 now, as other lookups do (`platform/script/prototype_chain.c`,
  `ir-patches.txt`, module splay).
- Where Adobe's player crashes, ours stops too: `new Vector.<int>(-1)`, AMF nested over 3000 deep, `(a|b)*c` over 6000+
  letters.
- Recursion ends (#1023) at about 50-65% of Adobe's depth: 338 nested `dispatchEvent` against 740, 3408 plain calls
  against 5174. The browser's stack is fixed (984 KB in Chromium; the deepest of these cases needs more than 500 KB of
  it), and running out of that would be fatal, so the limit stays. JSON or XML nested over about 1500 (XML) to 3500
  (arrays) deep gives #1023 as well (Adobe's: over 10000 for JSON). It stopped the movie before: they check the memory
  stack, where their levels are cheap, and the browser's own stack ended first; `ir-patches.txt` makes a level cost more
  there.

**Scripts that never end** stop after 15 seconds as in Flash Player. AIR has this limit switched off and partly compiled
out:

- `CorePlayer`'s constructor sets "no limit" (byte 936), and `EnterScriptTimeout`'s constructor does not start the
  clock; `ir-patches.txt` puts both back (`reflashed_enter_timeout` in `platform/system/script_timeout.c`). The end of
  the scope, the deadline and the errors were still there.
- AS3: error #1502, which a script can catch, then #1503, which it cannot. The JIT counts loop turns down
  (`reflashed_poll_left`), and looks at the clock at 0 (`reflashed_slice_poll`, `reflashed_script_timeout`); the
  interpreter polls likewise. Cost: nothing measurable in most loops, about 10% in the tightest vector loop. Recursion
  without a loop is not stopped, and is not in Adobe's player either. `tests/movies/adobe/endless.swf` prints what
  Adobe's prints.
- AS2: the question "A script in this movie is causing Adobe Flash Player to run slowly" (`confirm`; the host option
  `scriptStuck` replaces it). A frame that may not show dialogs gets the answer "yes".
