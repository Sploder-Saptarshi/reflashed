# Building and testing

## The build

**`all.sh` fetches and checks the AIR SDK and Flash Player 35 itself**, and repeats the steps whose sources changed.
After a `git pull`, running it again is enough.

**One translation makes two players.** The player for older browsers only differs in the last step, where `llc` runs
without tail calls. So `retarget.sh` writes both objects at once (`WITHOUT_TAIL_CALLS`).

**`player.sh` links every time.** `all.sh` can't tell whether it needs to, because the link takes in objects made from
headers, JSON and tool versions that no list names.

**An avmplus checkout with an old patch builds a broken JIT without complaint.** The JIT then calls functions under
names that no longer exist, and the linker turns undefined functions into imports. `all.sh` applies the patch again when
it changes. If you set `AVMPLUS` yourself, that is up to you.

**The AIR SDK's server sometimes breaks off HTTP/2 downloads** half way (curl error 92), and `curl --retry` doesn't
retry those. `download` in `all.sh` uses HTTP/1.1 and resumes where it stopped, up to six times.

**FFmpeg's prefix is its own folder.** With the default one, `make install-headers` writes `.pc` files to `/usr/local`,
which only works as root.

**wasm-opt's inlining costs stack.** By default it inlines every function that has a single caller. The functions that
read and write nested AMF3 objects then have so many locals that 3,000 levels overflow Chrome's 984 KB stack, though
only in code V8 hasn't optimised yet. That made `tests/movies/adobe/stress.swf` fail now and then on a busy machine, so
`release.sh` limits the inlining. To see such an overflow every time, start Chrome with `--js-flags=--liftoff-only`;
`--stack-size=<KB>` shows how much room is left.

**To find functions of ours that nothing calls**, add `--gc-sections --print-gc-sections` to the link in `player.sh`. A
function it lists may still be in use where the compiler inlined it, so search for the name as well.

### On GitHub

The Build workflow has four jobs. `native` builds the player, `package` and `test` then run at the same time, and
`deploy` publishes the zip that `package` made.

There are two caches for the player:

- The small one holds the results: the three players, `settings.swf` and `ding.wav`. The other jobs take it from there,
  and when it hits, `all.sh` doesn't run at all. Its key covers all of `native/`, `src/gl/gles2_sigs.json` (which
  `player.sh` reads) and the workflow. If the player ever depends on another file outside `native/`, add that to the
  key, or a stale player gets published. When archive.org doesn't deliver `ding.wav`, the key belongs to that run alone,
  so the next run tries again.
- The big one is `all.sh`'s work folder, for runs that do have to build. `all.sh` compares file times, and a checkout
  makes every file new. So the workflow first dates all sources back, then touches the ones that differ from the commit
  the cache was built from.

The two downloads have caches of their own, which are saved even when the build fails.

Compressing the three players with brotli at quality 11 takes minutes on a runner. The `.br` files are kept beside the
players, named after a hash of the player and the settings (`brotliKept`), and cached for `package`.

The tests use one worker for each processor. Playwright's default is 75% of them, which on a two-processor runner means
one worker, and takes nearly twice as long.

## Proving that a rewrite changes nothing

The tests only reach part of the code, so when you tidy something up, compare the new code with the old directly:

- **A compiler pass** (`native/retarget/passes`): run the old and the new plugin over AIR's modules and compare the IR.
  All 1134 take seconds. Run the passes that come before it in `retarget.sh` first, or it may crash on input it never
  gets in practice.
- **The ActionScript 1 and 2 lifter**: it is deterministic and takes seconds, so its bitcode must be the same byte for
  byte. The order in which it emits instructions is part of that.
- **Plain C** (converters, blits, the allocator): compile both versions to wasm32 on their own and compare them on
  random input. For the allocator, compare the addresses returned by a random series of `malloc`, `realloc` and `free`.

## Imports between the folders of `src/`

[ARCHITECTURE.md](../ARCHITECTURE.md#the-browser-side-src) has the order, and `no-restricted-imports` in
`eslint.config.js` enforces it. Its patterns match the text of an import: one that goes up (`../`) and then names a
folder that is off limits. That way a folder's own `./settings` isn't mistaken for the folder called `settings`. A new
folder of `src/` must be added to the list, or nothing checks it.

`src/engine.ts` has a rule of its own. It shares its name with `player/host/engine/`, and it sits above the player and
the Settings panel but below the element, which loads it as a script.

## Names

TypeScript files and shell scripts are named in `kebab-case`, C, C++ and Python files in `snake_case`. There are three
exceptions: Objective-C files are named after their class, files that stand in for someone else's headers or settings
(`native/avmplus/`) keep the original name, and LLVM passes are named after the pass.

Functions called `reflashed_*` are ours. `air_orig_*` are AIR's own functions that ours replace, and `air_names.h` has
AIR's mangled names. Anything a movie or page can ask for keeps its Flash name: version strings, the "Shockwave Flash"
plug-in, ExternalInterface, the paths of SharedObjects.

The icon is `extension/icons/reflashed.svg`. `scripts/icons.ts` draws the extension's PNGs from it.

## Where a new test goes

- `tests/unit` is for whatever can be decided without a browser or the player: parsers, security rules, stores. If the
  code needs `location`, `localStorage` or `document`, give it a small stand-in (`tests/unit/lib/page.ts`). If a module
  can't be loaded that way, move its logic into one that can.
- `tests/native` compares our replacements for AIR's code with AIR's own, on random input.
- The other folders are for what only a browser with the player can show.

The expected value has to come from somewhere other than our own output: the format's specification, or another
implementation such as `node:zlib` or Python's `lzma`, or bytes you wrote by hand. Break the code once to see the test
fail.

Some things aren't worth a test: constants, types, getters, whether a mock was called, and what another test already
covers in the same way. Speed is measured by `tests/tools/bench.ts`.

A test that can't run because a file, program or variable is missing gets skipped, and says what it misses.

## Waiting in a browser test

Wait for the thing itself, such as a trace, a pixel, a log line or the end of a window's animation (`settled` in
`tests/lib/dialogs.ts`), or for a number of animation frames (`waitForTurns`). Don't wait for a length of time. To show
that something does _not_ happen, wait for a later event that would have come after it.

If the outcome depends on when frames fall or on time passing, take control of the page's clock (`page.clock`). The
player follows it, so a test can also skip a second as if the page had been busy. Install it before the page opens.

In a few places nothing tells you it is time, such as the one-second guard of the Settings panel, or a userscript
manager starting up. Those waits have a comment.

A test that opens a context menu or counts tabs should look at the other tabs before it opens the menu. With WebDriver,
looking at a tab takes the focus.

## Test runs side by side

Each run builds into and writes to `build/runs/<process id>` (`playwright.config.ts`), so no run empties or rebuilds
what another is reading. Because of this, `--last-failed` finds nothing: its list is in the previous run's folder.

What a test uses is built by a project that the test's project depends on (`tests/lib/setup.ts`). A run of unit tests
therefore builds nothing, and no test can see a stale build. If yours needs a new kind of build, add a dependency rather
than a check with `existsSync`.

Test servers listen on any free port. A movie is told the address through FlashVars, or uses a path relative to where it
came from. Never compile a port into a movie.

## When a test only fails sometimes

There is a cause, and it can be found. `WORKERS=8`, or `npm test -- <file> --repeat-each=20 --retries=0`, usually brings
it out. These are the ones we have had so far:

- The extension's scripts are registered a moment after the browser starts. `tests/extension/browser.ts` waits for them.
- Code that isn't optimised yet needs more stack (see wasm-opt above).
- A userscript manager may start the script after the page's own scripts.
- A page sets `window.Reflashed` for its config before the player's script has made the list of players.
- `js/player.js: HTTP 404` in a userscript test came from builds sharing a folder, which `scripts/bundle.ts` empties
  first. Runs have separate folders now.
- Twice the player was at fault. An empty stage showed black for a few frames on a page that had hidden it, and a test
  that looked once per frame only caught it under load. A `MutationObserver` sees every state.

## Ruffle's tests, with Adobe's player as the judge

Ruffle's expected outputs come from the standalone player, which differs from a web page in its security rules and in
what needs a click. The host option `projector: true` switches to those rules. Only the test page uses it, and it has to
be set before the first frame.

When one of these tests fails, compare with Adobe's 32-bit Windows debug projector in Wine before anything else. In
about a quarter of the failures it prints exactly what we print. The recording was made with another version or on a
Mac, or the test needs a server or follows `file://` rules.

These aren't bugs of ours:

- The focus tests repeat a MouseMove at the same place, which the player ignores. The test page moves one pixel on.
- `edittext_hscroll` runs on past the frame where its expected output stops.
- `add`, `asnative`, `as_set_prop_flags`, `closure_scope`, `allow_networking_import_assets` and
  `edittext_restrict_events` behave as they do in Adobe's Windows projector.

And these texts differ on purpose: `http` addresses instead of `file://` ones, HTTP status codes, and sizes of device
fonts. `Error.getStackTrace()` also returns null for older SWF versions, as release players do, while Ruffle's outputs
come from a debug player.

`tests/movies/adobe/` has small movies of our own, with Adobe's trace output beside them. We strip the `Main.hx:<line>:`
prefix from the output so that the sources can be reformatted.

## Random input

`npm run fuzz:input` sends a movie 120 to 250 random inputs: mouse, wheel, keyboard, text, resizing, focus, pause and
volume. In 150 corpus movies with input or text, and in 50 rounds over eight complete games, nothing stopped or hung.

## When the browser itself crashes

Chromium used to crash now and then, always at the same instruction. Its heap profiler samples allocations and walks the
stack for each (`base::debug::TraceStackFramePointers`), and it runs past the end of a stack that V8 made for JSPI. The
profiler is on in a small share of Chromium's processes, including visitors'. This enabled feature makes it crash at
once:

```
HeapProfilerReporting:nonstable-probability/1.0/stable-probability/1.0/renderer-prob-pct/100/renderer-sampling-rate-bytes/2000
```

Two things keep it away:

- Movies that can't have Workers never run on such a stack (`src/player/host/engine/worker-code.ts`). Before, every
  movie did for its first 60 frames.
- The tests switch the profiler off (`tests/lib/browser.ts`).
