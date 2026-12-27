# Building and testing

## The build

- **Two players from one translation.** The player for older browsers differs in the last step only (`llc` without tail
  calls), so `retarget.sh` writes both objects at once (`WITHOUT_TAIL_CALLS`).
- **An avmplus checkout with an older patch builds a JIT that calls functions under names that are gone**, and nothing
  complains: functions that nothing defines become imports. `all.sh` patches again when the patch changes; whoever sets
  `AVMPLUS` has to do it.
- **The Build workflow** (`[build]` in a commit's message) has four jobs: `native`, then `package` and `test` at once,
  then `deploy`, which publishes the zip that `package` made.
- **Two caches for the player.** The small one (three players, `settings.swf`, `ding.wav`) is what the other jobs take;
  its key names all of `native/`, `src/gl/gles2_sigs.json` (which `player.sh` reads) and the workflow. On a hit `all.sh`
  and its packages are skipped. A new input of the player from outside `native/` has to go into that key, or a stale
  player is published. Without `ding.wav` (archive.org did not answer) the key is the run's own, so that the next run
  tries again.
- **The big cache** is `all.sh`'s work folder, for a run that has to build. `all.sh` goes by the files' times and a
  checkout makes every file new, so the workflow dates all sources back and then touches those that differ from the
  commit the cache was built from. The two downloads have caches of their own, saved even when the build fails.
- **`player.sh` still links every time.** `all.sh` cannot tell whether it has to: the link takes in objects made from
  headers, JSON and tool versions that no list names. The workflow does not run it when its cache hits.
- **Brotli quality 11 of the three players takes minutes** on a runner. `.br` files are kept beside the players, named
  by a hash of the player's bytes and the settings (`brotliKept`), and `package` has a cache of them.
- **The tests run a worker a processor** there: Playwright's default, 75%, is one worker on two processors, which takes
  nearly twice as long as two.
- **The AIR SDK's server breaks HTTP/2 streams** half way at times (curl error 92), which `curl --retry` does not retry.
  `download` in `all.sh` asks over HTTP/1.1 and goes on where it stopped, six times.
- **FFmpeg is configured with its own folder as the prefix.** With the default one, `make install-headers` writes `.pc`
  files to `/usr/local`, which works as root only.
- **wasm-opt's inlining costs stack.** By default it puts every function that has one caller into it. The functions that
  read and write nested objects (AMF3) then have so many locals that 3,000 levels overflow Chrome's 984 KB, but only in
  code that V8 has not optimised yet: `tests/movies/adobe/stress.swf` failed now and then on a busy machine.
  `release.sh` limits the inlining. `--js-flags=--liftoff-only` shows such an overflow every time, `--stack-size=<KB>`
  how much is left.
- **Functions of ours that nothing calls** show when the linker is asked: `--gc-sections --print-gc-sections` in
  `player.sh`'s link. What it lists may still be called where the compiler has inlined it, so look for the name too.
- `all.sh` fetches the AIR SDK and Flash Player 35 itself and checks both. It does the steps again whose sources
  changed, so `git pull` and running it again is enough.

## Proving that a rewrite changes nothing

Tidying code that the tests only partly reach is checked against the old code, not by the tests alone:

- A compiler pass (`native/retarget/passes`): run the old and the new plugin over AIR's modules and compare the IR. All
  1134 take seconds. Run the passes that come before it in `retarget.sh` first, or a pass can crash on input that it
  never gets.
- The ActionScript 1 and 2 lifter: it takes seconds and is deterministic, so its bitcode has to come out byte for byte.
  The order in which it emits instructions is part of that.
- Plain C (converters, blits, the allocator): compile both to wasm32 on their own and compare on random input. For the
  allocator, the addresses that a random series of `malloc`, `realloc` and `free` returns.

## Imports between the folders

The order is in [ARCHITECTURE](../ARCHITECTURE.md), and `no-restricted-imports` in `eslint.config.js` keeps it. Its
patterns are regular expressions on the text of an import: one that goes up (`../`) and then names a folder that may not
be imported, so that a folder's own `./settings` or `./player` is not taken for the folder of that name. A new folder of
`src/` has to be listed there, or nothing checks it. Two places need care: `src/engine.ts` shares its name with
`player/host/engine/`, and it is linted by its own rule, being above the player and the Settings panel and below the
element, which loads it as a script.

## Names

Files are named by their language: TypeScript and shell scripts `kebab-case`, C, C++ and Python `snake_case`.
Exceptions: Objective-C files have the name of their class, the files that stand in for headers or settings of others
(`native/avmplus/`) the name those have, and LLVM's passes the name of the pass.

`reflashed_*` are functions of ours. `air_orig_*` are AIR's own functions that ours replace, and `air_names.h` has AIR's
mangled names. What movies and pages can ask for is unchanged: version strings, the "Shockwave Flash" plug-in,
ExternalInterface, SharedObject paths.

The icon is `extension/icons/reflashed.svg`; `scripts/icons.ts` draws the extension's PNGs from it.

## Ruffle's tests, and Adobe's projector as the judge

**Projector mode.** Ruffle's outputs come from the standalone player, which differs from a page in security and in what
needs a click. `projector: true` switches that. Only the tests' page uses it, and it has to be set before the first
frame.

**Tests that are not bugs here.** Ruffle's focus tests repeat a MouseMove at the same place, which the player ignores
(the page moves one pixel on). edittext_hscroll runs on past the frame its output stops at. add, asnative,
as_set_prop_flags, closure_scope, allow_networking_import_assets and edittext_restrict_events behave as in Adobe's
Windows projector.

**Which texts differ on purpose:** http URLs for `file://` ones, HTTP status, device font sizes. `Error.getStackTrace()`
is null below about SWF 13, as in release players; Ruffle's outputs are a debug player's.

**A Ruffle test that fails** is worth comparing with Adobe's 32-bit Windows debug projector in Wine first: about a
quarter of them print there exactly what we print (they were recorded on another player version or a Mac, need a server,
or go by `file://` rules).

`tests/movies/adobe/` holds small movies with Adobe's trace output beside them. The output has no `Main.hx:<line>:` in
front, so that the sources can be reformatted.

## Random input

`npm run fuzz:input` sends mouse, wheel, keyboard, text, resizing, focus, pause and volume at random, 120 to 250 inputs
a movie. Nothing stopped or hung in 150 corpus movies with input or text, or in 50 rounds over eight full games.

## When a test fails only sometimes

It has a reason. `WORKERS=8` or `npm test -- <file> --repeat-each=20 --retries=0` brings it out. Those found so far: the
extension's scripts are registered a moment after the browser has started, so `tests/extension/browser.ts` waits for
them; code that is not optimised yet needs more stack (above); a userscript manager may start the script after the
page's own scripts; a page sets `window.Reflashed` for its config before the player's script has made the list of
players; and twice the player was at fault: an empty stage showed black for some frames under a page that had hidden it,
and a test that looked only once a frame saw it only under load (a `MutationObserver` sees every state). A userscript's
`js/player.js: HTTP 404` came from builds in one folder: `scripts/bundle.ts` empties it first.

**Runs at the same time.** Each builds into and writes to `build/runs/<process id>` (`playwright.config.ts`), so none
empties or rebuilds what another reads. What a test takes is built by a project that the test's project depends on
(`tests/lib/setup.ts`), so a run of unit tests builds nothing, and no spec can test a stale build: one that needs a new
kind of build gets a dependency, not an `existsSync`. Servers listen on any free port, and a movie is told the address
(FlashVars, or a path relative to where it came from), not compiled with one. `--last-failed` finds nothing, its list
being in the folder of the run before.

**Waiting in a browser test.** For the thing itself (a trace, a pixel, a log line, the end of a window's animation:
`settled` in `tests/lib/dialogs.ts`), or for animation frames (`waitForTurns`), not for a time. To show that something
does not happen, wait for a later event that would come after it. Where the outcome depends on when frames fall, or on
time passing, hold the page's clock (`page.clock`): the player goes by it, so a test can also jump over a second as if
the page had been busy. Install it before the page opens. Where nothing says that it is time (the Settings panel's guard
of a second, a userscript manager that begins), the wait has a comment. A test of a context menu or of the number of
tabs looks at other tabs before it opens a menu: by WebDriver, looking takes the focus.

## Where a new test goes

- `tests/unit`: what can be decided without a browser and without the player, such as parsers, rules of security,
  stores. What needs `location`, `localStorage` or `document` gets a small stand-in (`tests/unit/lib/page.ts`). A module
  that cannot be loaded that way is a reason to move its logic into one that can.
- `tests/native`: our replacements of AIR's code against AIR's own, on random input.
- The other folders: what only a browser with the player can show.

An expected value comes from the format's specification or another implementation (`node:zlib`, Python's `lzma`, bytes
written by hand), never from what our code printed. Break the code once to see the test fail.

Not worth a test: constants, types, getters, that a mock was called, what another test already covers in the same way,
and speed (`tests/tools/bench.ts` measures it). A test that cannot run for want of a file, a program or a variable is
skipped and says which.

## When the browser itself crashes

Chromium used to crash now and then, always at the same instruction: its stack walker for sampled allocations
(`base::debug::TraceStackFramePointers`) runs past the end of a stack that V8 made for JSPI. It samples in a small share
of its processes, visitors' too. With `HeapProfilerReporting:nonstable-probability/1.0/stable-probability/1.0/`
`renderer-prob-pct/100/renderer-sampling-rate-bytes/2000` as an enabled feature it crashes at once.

- Movies that cannot have Workers are never on such a stack (`src/player/host/engine/worker-code.ts`); all were, for
  their first 60 frames.
- The tests switch the profiler off (`tests/lib/browser.ts`).
