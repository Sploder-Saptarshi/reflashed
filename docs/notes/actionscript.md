# What scripts see

Where AIR for iOS shows a movie something other than Flash Player would, and what we did about it: classes, versions,
domains, numbers, dates, Workers and scripts that never end.

Most of the differences were found by comparing the built-in ActionScript of both players (`diff_api.py`,
`diff_bodies.py`), by running small movies of our own in Adobe's projectors (`airdiff`, `clip`, `hit`), and with
Ruffle's 4,700 test movies, whose expected output was recorded from Adobe's player.

## The built-in API

AIR's core runs with the API versions of the AIR series, so a SWF 16 movie got AIR 3.3's API and saw names no web movie
should see, such as `flash.filesystem.File`, `SQLConnection` and `URLRequest.userAgent`. If a movie defines a class or
member with such a name itself, it fails with error #1053.

**Versions.** avmplus marks a name with the API version that introduced it, as a character (U+E000 + 660 + version) at
the end of its namespace URI. A movie sees the names up to its own version in its series. In the Flash Player series,
versions that only exist in AIR become `VM_INTERNAL`.

`ir-patches.txt` puts PlayerAvmCore's core in the Flash Player series and renames `getDefaultAPI`.
`platform/script/movie_environment.c` then converts AIR's version to its Flash Player twin
(`kApiVersionSeriesTransfer`), as Flash Player picks it from the SWF version. In Flash Player 35, SWF 10 gives 7, SWF 11
gives 10, and SWF n gives 2n-12. AIR 32's table has 77 versions; the latest are 75 for AIR, 74 for Flash Player and 76
for `VM_INTERNAL`. The Flash Player series is 0, 2, 5, 7, 10, then the even versions from 12.

**Names without a version, or with a different one.** After that, 26 classes that exist only in AIR were still visible,
because AIR's ABC doesn't mark them (NativeApplication, NativeWindow, HTMLLoader and others). So were about 70 members,
such as `MouseEvent.clickCount`, `Socket.remoteAddress` and `Capabilities.languages`. Flash Player also gives some names
a different version: `System.disposeXML` (10.1), `MouseEvent.RIGHT_CLICK` (SWF 15), `SecureSocket` (SWF 13),
VideoTexture.

`flash_api.py`, which `patch_avmglue.py` runs on its copy of the ABC, fixes these markers. A name that is only in AIR
gets the marker of AIR 1.0, which hides it and lets a subclass define the same name. The tables come from
`diff_api.py --plan`. The script also adds `ContextMenuBuiltInItems.clone`. That is one method more than avmglue had, so
`ir-patches.txt` gives AIR's NativeInitializer 5572 methods and 363028 bytes (`patch_avmglue.py` pads the ABC to the
original size plus 4096).

**What still differs.** No name that is only in AIR is visible at any SWF version. In the other direction, these are
only in Flash Player:

- TVSDK / Primetime (135 names in `com.adobe.tvsdk`), and the AV streaming classes (`flash.media.AV*`, AVLoader,
  `flash.events.AV*`, `avSendToURL`)
- DRMMetadataEvent, `StageVideo.attachAVStream`, `AuthorizedFeatures.enable*`, `NetStream.resetDRMVouchers`

Some constructors keep AIR's extra optional arguments (MouseEvent, KeyboardEvent and others), as does
`Context3D.drawToBitmapData`. `InteractiveObject.contextMenu` has the type NativeMenu instead of ContextMenu, and
ContextMenu and ContextMenuItem aren't final.

NativeMenu, NativeMenuItem and their members were left alone. They are the base classes of ContextMenu, and renaming
them made its overrides illegal (#1053 for `numItems`). The AIR overrides in ContextMenu were left too, because
ContextMenu is final in Flash Player and no movie can clash with them.

The corpus movie `api_surface` checks all this at SWF 16.

### Classes that are only stubs in AIR

AIR leaves out or stubs many desktop classes: Capabilities, printing, System, cursors, and the `toString()` of events.
`capabilities.c` and `class_bodies.py` supply them. Printing is refused, as on a computer without a printer.

ContextMenu, ContextMenuItem, ContextMenuBuiltInItems and `NativeMenuItem.enabled` are ActionScript stubs in AIR's ABC.
`native/as3-api/patch_avmglue.py` makes 31 of their methods native (`platform/page/context_menu_classes.c`) and gives
them real constructors.

Clipboard has its ActionScript bodies here: formats in the order they were set, deferred handlers, object references. We
keep the browser plug-in's rules, under which writing needs a user action (#2191) and reading only works while pasting
(#2179). Adobe's projector lets a movie write at any time.

**A native class has no room for new slots**, because the VM allocates exactly `sizeofInstance` bytes. The slots we
added to Clipboard first overlapped its C++ fields, then lay past its end. Its `avmglue_classEntries` entry and its
`createInstanceProc` had to grow (`ir-patches.txt`, 60/48).

## Application domains

A movie and the player's built-in classes must not share a domain. In AIR they do: its runtime gives the main SWF the
domain of the built-in classes (`ScriptPlayer`+1500, set in `Runtime::initCommon` and `runtime::playContent`). The
movie's classes then land where `flash.*` lives, and every new ApplicationDomain inherits them.

This broke Sploder's Physics Puzzle Maker. The editor loads a second Haxe SWF with
`LoaderContext(false, new ApplicationDomain())`. Both define a `flash.Boot`, but different ones. In Flash Player the two
domains are siblings and each SWF uses its own. In AIR the loaded SWF got the editor's, and failed with #1053 and then
#1065.

`ir-patches.txt` now renames the two writes to `reflashed_root_domainenv` (`platform/script/movie_environment.c`). It
uses the domain that `PlayerAvmCore::GetToplevel` has already made, a child of the player's. Because of this,
`ApplicationDomain.currentDomain` now holds the movie's classes; `getQualifiedDefinitionNames` used to return an empty
list. `currentDomain.parentDomain` is null, in Flash Player 35 as well. The corpus movie is `app_domain`.

## Behaviour that depends on the SWF version

Flash Player keeps old bugs alive for old movies. Which ones apply follows from the SWF version
(`ScriptPlayer::SwfBugCompatibility`): SWF 9 is level 0, and SWF n is level n - 9.

AIR's `Runtime::initCommon` gives the main movie the latest level, 34, as suits an app. That stopped Sploder's Algorithm
Crew (SWF 10) with an uncaught error #2109. It calls `gotoAndStop` with an empty label on a clip without scene data,
which throws from SWF 11 on and is ignored in SWF 9 and 10. `ir-patches.txt` points initCommon's two calls at
`reflashed_init_bugcompat` (`platform/script/movie_environment.c`), which leaves the level unset, so that the player
works it out from the SWF.

`&jittrace=4` prints the ActionScript methods on the stack whenever something is thrown, which helps with errors like
this.

## Numbers and dates

**Numbers.** Converting a double that is out of range to an int gives 0x80000000, as on x86. WebAssembly's saturating
conversions don't. `Math` follows the x87 code of the Windows player (`platform/system/x87_math.c`, with a table from
`native/platform/system/x87_tables.py`), whose results differ from a C library's in the last digits.

In ActionScript 1 and 2, `+` and `*` convert the left operand first (`platform/script/avm1_operand_order.c`). The lifted
Mac code starts with the right one.

**Dates** (`platform/system/time_zone.c`, `host_tz_rule` in `src/player/host/`). AIR's `localtime_r` knows only UTC
here, so ActionScript 3 dates ignored the visitor's time zone. Flash on Windows applies this year's daylight saving rule
to every year, and so do we.

## System and Stage in ActionScript 2

These work as in Flash Player: `_highquality = 1` means high quality, `System.useCodepage` (code pages of non-Latin
scripts, also for SWF 5), `exactSettings`, `showSettings`, the Stage properties of SWF 5 and 6, PrintJob and
StageCapture (`platform/page/print_job.c`), and the focus handlers of a destroyed object (`platform/mmgc/focus.cpp`).

**An ActionScript 3 movie loaded over level 0 of an ActionScript 2 one** (`platform/script/stage.c`): Flash throws the
virtual machine away and makes a new Stage. AIR's Stage belongs to the window and stays, still tied to the old root, so
`stage` was null and the movie never started. Now the new root takes over the Stage.

## Pixel Bender

AIR for iOS has the interpreter for shaders (ssmir) but not the loader for their bytecode, so Shader, ShaderFilter,
ShaderJob, `beginShaderFill` and `blendShader` did nothing. Our loader (`platform/shaders/`) turns the bytecode into
ssmir's opcodes and fills in ShaderData. The movie `tests/movies/adobe/shaders` has every instruction, with what Adobe's
player computes for it.

- Words are big-endian, but the 16-bit register and integer fields inside them are swapped.
- Two bugs of Flash's are kept: `equal` on vectors compares with the first component of the source, and `notEqual` on
  matrices has no result.
- ShaderJob works on threads. `ShaderJobManager::Thread` is a coroutine here, or no job would ever run.
- AIR scrambles ByteArray's buffer pointer, so avmplus's inline accessors (`GetLength`, `get_length`,
  `GetReadableBuffer`) crash. Use the virtual reads and `Available()`. Also check with `nm` that your object defines no
  weak copies of those accessors, since the linker could use them for the whole player.

## Workers

AIR has the isolates that Workers run in, and starts a pthread for each. Here each one is a green thread
(`platform/threads/green_threads.c`). It has its own shadow stack, and through JSPI (`WebAssembly.promising` and
`Suspending`) its own WebAssembly stack, but it runs on the page's thread. That needs neither SharedArrayBuffer nor
special headers. Workers take turns instead of running at the same time: they switch at safepoints, in slices of 5 ms,
so the page stays responsive while one is busy.

- JSPI is in Chrome and Edge 137 and Firefox 153. Elsewhere `Worker.isSupported` is false, as in Flash Players without
  Workers.
- The main thread can only wait for a worker in a turn that began on a JSPI stack. That costs a little in every frame,
  and lets Chromium's heap profiler crash ([building-and-testing.md](building-and-testing.md)). So the page only does it
  for movies that may use Workers. The first frame runs in the same call that reads the movie, so the page has to know
  beforehand and searches the SWF for the name `createWorker` (`src/player/host/engine/worker-code.ts`). Movies that
  mention `Loader`, or are packed with LZMA, get JSPI for their first 60 frames. After that, the code of a loaded movie
  tells (`reflashed_decode_abc`).
- The safepoint flag shares a word with the check for stack overflow. The overflow handler mistook a poll for "no
  overflow" and returned, so recursion ran into the browser's own limit. `ir-patches.txt` fixes this in
  `handleStackOverflowToplevel`.
- CoreFoundation's run loop sources, observers and timers have to be real Objective-C objects, because
  `~CTIsolateRunLoop` releases them.
- On iOS a worker's timers run off a 4 Hz run loop timer. Here it is 60 Hz.

## Movies written to break the player

We compared two sets with Adobe's player: `tests/movies/adobe/as2stress` (25 scripts with circular prototypes, clips
removed inside their own events, `watch` and `addProperty` loops and the like) and `stress.swf` (about 90 cases in
ActionScript 3, among them display list cycles, NaN and huge sizes, malformed ByteArrays, AMF, JSON and an exception in
every frame). All print what Adobe's prints, apart from error texts and stacks that only the debug player has. Two
traces are empty, which is right, because Adobe's player stops those scripts too.

- An ActionScript 2 object that is its own prototype made `ScriptObject::SetSlot` loop for ever. Flash Player 35 for the
  Mac does the same, but version 32 for Windows doesn't. The walk now ends after 256 steps, as other lookups do
  (`platform/script/prototype_chain.c`).
- Where Adobe's player crashes, ours stops as well: `new Vector.<int>(-1)`, AMF nested over 3000 deep, `(a|b)*c` over
  6000 letters or more.
- **Recursion ends earlier than in Adobe's player**, at about 50 to 65% of its depth: 338 nested `dispatchEvent` calls
  against 740, and 3408 plain calls against 5174. Chromium's stack is fixed at 984 KB, and running out of it would be
  fatal, so error #1023 has to come first.
- JSON nested over about 3500 deep, and XML over 1500, give #1023 as well (Adobe manages over 10000 for JSON). These
  used to stop the movie. They check the memory stack, where a level is cheap, while the browser's own stack ran out
  first. `ir-patches.txt` makes each level cost more there.

## Scripts that never end

As in Flash Player, a script is stopped after 15 seconds. AIR switches this limit off and leaves part of it out:
`CorePlayer`'s constructor sets "no limit" (byte 936), and `EnterScriptTimeout`'s constructor doesn't start the clock.
`ir-patches.txt` puts both back (`reflashed_enter_timeout` in `platform/system/script_timeout.c`). The rest was still
there.

**ActionScript 3** throws #1502, which a script can catch, and then #1503, which it can't. The JIT counts loop turns
down (`reflashed_poll_left`) and looks at the clock when it reaches 0 (`reflashed_slice_poll`,
`reflashed_script_timeout`). The interpreter does much the same. In most loops the cost can't be measured, and in the
tightest vector loop it is about 10%. Recursion without a loop isn't stopped, in Adobe's player either.
`tests/movies/adobe/endless.swf` prints what Adobe's does.

**ActionScript 2** asks "A script in this movie is causing Adobe Flash Player to run slowly", using the browser's
`confirm` or the host option `scriptStuck`. In a frame that may not show dialogs, the answer is yes, stop it.
