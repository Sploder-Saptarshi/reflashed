# HOWTO

- [Building from scratch](#building-from-scratch)
- [After a change](#after-a-change)
- [Tests](#tests)
- [Playing a movie](#playing-a-movie), and [looking into the player](#looking-into-the-player)
- [Test movies](#test-movies)
- [Changing how AIR behaves](#changing-how-air-behaves)
- [Flash Player 35: ActionScript 1 and 2](#flash-player-35-actionscript-1-and-2)
- [Adobe's players as the reference](#adobes-players-as-the-reference)
- [Video, sockets, RTMP](#video-sockets-rtmp)
- [Site, extension and userscript](#site-extension-and-userscript)

Commands run in the repository's folder. `W` is the native build's work folder: `export W=~/reflashed-build/work`,
unless `all.sh` ran with `--work`. It holds Adobe's code and data, so nothing from it may be committed.

## Building from scratch

Ubuntu 24.04, Node 18.18 or later (the tests and the linter want 22), about 7 GB of disk space, and access to
airdownload.adobe.com, archive.org, github.com and the package registries:

```bash
bash native/build/all.sh
```

It downloads the AIR SDK, and Flash Player 35's standalone debugger for macOS for ActionScript 1 and 2. The top of the
script lists its options.

The result is `build/reflashed-site.zip`. If a step fails, the script shows the end of its log (all are in
`~/reflashed-build/logs`). Run it again after fixing the cause: finished steps are skipped, unless their sources
changed. To redo one, delete its file in `~/reflashed-build/finished`.

## After a change

| Changed                                              | Run                                                                                        |
| ---------------------------------------------------- | ------------------------------------------------------------------------------------------ |
| `src/`, `site/`                                      | nothing for the tests; `npm run build:site` and `npm run build:extension` for the packages |
| `extension/`                                         | `npm run build:extension`; `npm run build:userscript`                                      |
| `userscript/`                                        | `npm run build:userscript`                                                                 |
| `native/apple`, `platform`, `runtime`, `codecs`      | `player.sh`, `release.sh`                                                                  |
| `native/jit`                                         | `jit.sh`, `player.sh`, `release.sh`                                                        |
| `native/retarget/ir-patches.txt`, `weak-symbols.txt` | `retarget.sh` for the modules you changed, `player.sh`, `release.sh`                       |
| the LLVM passes, or the retargeting itself           | `all.sh`                                                                                   |

```bash
bash native/build/jit.sh $W
```

```bash
W=$W bash native/retarget/retarget.sh $W/bitcode/armv7/<module>.bc $W/objects
```

```bash
bash native/build/player.sh $W && bash native/build/release.sh $W
```

`jit.sh`, and `native/retarget/all-modules.sh $W`, compile only what is out of date. The JIT needs `AVMPLUS=<avmplus>`
if that is not beside the work folder.

Older browsers get a second player. Build it before a release, or when you test in them:

```bash
bash native/build/no-tail-calls.sh $W
```

So do pages that may share memory with their workers (`reflashed_mt.wasm`, see [ARCHITECTURE.md](ARCHITECTURE.md)):

```bash
bash native/build/threads.sh $W
```

On GitHub, a commit with `[build]` in its message builds all of this from the sources (`.github/workflows/build.yml`),
tests it and puts the site, the extensions and the userscript on the run's page, under Artifacts. "Run workflow" on the
Actions page does too. One job builds the player, or does nothing when an earlier run built it from the same sources;
then packaging and the tests, in two shards, run at once. `npm test -- --shard=1/2` runs a shard here.

With "deploy" ticked there (off by default), it also publishes the site, `build/site`, to reflashed.pages.dev after the
tests pass. The userscript takes its player from that address. This needs:

- a Cloudflare Pages project named `reflashed` that takes direct uploads (not one connected to Git), with `main` as its
  production branch;
- the repository secrets `CLOUDFLARE_API_TOKEN` (permission: Account, Cloudflare Pages, Edit) and
  `CLOUDFLARE_ACCOUNT_ID`.

What is published holds code derived from Adobe's AIR SDK and Flash Player, and Microsoft's `ding.wav`.

Before a commit:

```bash
npm run typecheck && npm run lint && npm run format && npm test
```

`npm run lint` runs a linter for each language: ESLint with the types (`eslint.config.js`),
[Ruff](https://docs.astral.sh/ruff/) for Python (`ruff.toml`), ShellCheck (`.shellcheckrc`) and clang-tidy for the C
(`.clang-tidy`). `npm run lint:ts` and `npm run lint:native` are its two halves. `npm run format` runs Prettier, Ruff
and clang-format. The tools that do not come with `npm install`:

```bash
apt-get install clang-format-18 clang-tidy-18
pip install ruff shellcheck-py
```

GitHub runs the same checks on each push (`.github/workflows/checks.yml`).

## Tests

```bash
npm run test:unit                           # tests/unit alone: no browser, no native build, seconds
npm test                                    # everything
npm test -- corpus drag                     # files whose names contain these
npm test -- -g "About window"               # tests whose names do
```

Each run builds what its tests take, from the sources as they are now, into a folder of its own,
`build/runs/<process id>`: there is nothing to build by hand, and runs at the same time leave each other alone. The
folder has the results of failed tests, and goes when a later run starts after this one has ended. The browser tests run
in Playwright's Chromium (`npx playwright install chromium`), or in `CHROME=<path>`.

| Folder             |                                                                                                                                                                                      |
| ------------------ | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| `tests/unit`       | pure logic of the page's side, the extension's rules and the scripts, without a browser                                                                                              |
| `tests/player`     | the player: `corpus` (movies that each paint green when all is well, with the JIT and without), traces recorded from Adobe's players, drawing, keyboard, sound, files, links, camera |
| `tests/element`    | `<reflashed-player>`, its options and the plug-in's methods                                                                                                                          |
| `tests/windows`    | the context menu, About, Settings                                                                                                                                                    |
| `tests/extension`  | the extension in Chromium and Firefox                                                                                                                                                |
| `tests/userscript` | the userscript, with a stand-in for a manager and with the real ones                                                                                                                 |
| `tests/native`     | our replacements of AIR's drawing code and VP6 against AIR's and FFmpeg's, bit for bit                                                                                               |

A test is skipped if what it needs is missing:

| Variable                                          |                                                                                       |
| ------------------------------------------------- | ------------------------------------------------------------------------------------- |
| `W` or `REFLASHED_WASM`, `REFLASHED_WASM_NT`      | the work folder, or the two players themselves                                        |
| `REFLASHED_WASM_MT`                               | the player with helper threads, if it is not in the work folder                       |
| `THREADS=1`                                       | runs everything with that one, on pages that may share memory                         |
| `FIREFOX`, `FIREFOX115`, `FIREFOX100`, `CHROME95` | other browsers, as paths. They need a display; `Xvfb :77 &` and `DISPLAY=:77` will do |
| `VIOLENTMONKEY`, `TAMPERMONKEY`, `GREASEMONKEY`   | the userscript managers for Firefox: `.xpi` files from addons.mozilla.org             |
| `RUFFLE`                                          | a clone of [Ruffle](https://github.com/ruffle-rs/ruffle), for its movies              |
| `VP6_MOVIES`                                      | more movies with VP6 video, separated by `:`                                          |
| `WORKERS`                                         | how many tests run at a time                                                          |

`npx tsx tests/tools/bench.ts` measures how fast our drawing code is, next to AIR's (with `W`).

Old Firefoxes are at archive.mozilla.org (keep them from updating with `distribution/policies.json`:
`{"policies": {"DisableAppUpdate": true}}`), old Chromes among Chromium's snapshots. Selenium fetches the drivers.

**Ruffle's tests** are about 4,700 movies with what Adobe's player traces for them:

```bash
RUFFLE=~/ruffle npm run test:ruffle -- 'avm2/focus'      # without a name: all, about 15 minutes
```

**Damaged movies and random input** look for crashes. The comments at the top of the two scripts list the options:

```bash
npm run fuzz:files -- --count 500 tests/movies/*.swf
npm run fuzz:input -- --count 200 tests/movies/*.swf
```

## Playing a movie

```bash
npm run play -- game.swf 'wait 5' 'click 100 50' 'hold ArrowRight 2' 'fps 5' 'shot out.png'
```

It plays the movie without the element, does the steps and prints what they find. `tests/tools/play.ts` lists the steps:
mouse, keyboard, the context menu, screenshots, frame rate, a CPU profile, memory.

To use the page yourself, serve the site: `npm run build:site`, then `python3 build/site/serve.py`.

### Looking into the player

Options of the test page, such as `--query 'jit=0&stack' --log` with `npm run play` (all in `src/testpage/index.ts`):

|                       |                                                                     |
| --------------------- | ------------------------------------------------------------------- |
| `jit=0`               | the interpreter runs ActionScript 3                                 |
| `astrace`             | the movie's `trace()`                                               |
| `stack`               | the WebAssembly stack of an error                                   |
| `jittrace=4`          | every error that ActionScript throws, with the methods on the stack |
| `gllog`, `glerrors`   | OpenGL calls, OpenGL errors                                         |
| `vfstrace`            | files that the player looks for and does not find                   |
| `lctrace`             | LocalConnection                                                     |
| `trace`, `tracen=<n>` | Objective-C messages                                                |

And when building:

- `LINK_MAP=1 bash native/build/player.sh $W` writes `$W/player/reflashed.map`.
- `KEEP_IR=1` with `retarget.sh` keeps the module's final IR.
- `AIR_TRACE='<regular expression>'` with `retarget.sh` logs each call of the functions whose names match. The page then
  needs `trace`.
- The names of functions in stacks and profiles are only in `reflashed.wasm`, not in `reflashed.opt.wasm`:
  `REFLASHED_WASM=$W/player/reflashed.wasm npm run play -- ...`

If a fault shows only after a while in Firefox, try `javascript.options.wasm_baselinejit=false`: it may be a bug in its
optimising compiler.

## Test movies

`tests/movies/` has them by how they are judged: `corpus/` movies paint green when all is well, `adobe/` have what
Adobe's player traced beside them, `avm1/` checks that a condition that does not hold is not taken, and those in the
folder itself belong to the tests that name them. Their sources are in `src/` beside them: Haxe for ActionScript 3; for
ActionScript 1 and 2, TypeScript that writes the SWF (`tests/lib/swf`) and scripts that it compiles. Haxe 4 is needed
(`apt-get install haxe`).

```bash
npm run movies                      # builds all the committed ones again
npm run movies -- fxbench keys      # these. Movies that are not committed go to build/movies/
```

The first lines of a Haxe source say how to build it:

```haxe
// movie: name=workers swf=32 size=320:240 fps=24 colour=ffffff defs=dontWaitStage
```

`name` (the file's, if absent) allows for several movies from one source. Haxe sets `stage.align` to the top left corner
by itself; `defs=dontWaitStage` prevents that. The sources are formatted by
[haxe-formatter](https://github.com/HaxeCheckstyle/haxe-formatter) with `tests/hxformat.json`.

`tests/movies/adobe/as2stress` has a README of its own. The scripts `tests/movies/src/*-as2.as` have no test: put them
into a movie's first frame with [FFDec](https://github.com/jindrapetrik/jpexs-decompiler) to compare players by hand.

For comparing speed or pixels between two builds, only the sources of these are committed (`npm run movies -- <name>`
builds them): `fxbench` (blend modes and filters), `rasterfuzz` (random shapes; flashVars `from=0&count=1500`),
`rastertiles`, `kids` (removing many children). The last three trace checksums.

## Changing how AIR behaves

To replace a C++ function of AIR's:

1. In `native/retarget/ir-patches.txt`, rename the definition in its module to `air_orig_<name>` and add a `declare`
   with the original name, as the lines there do.
2. Write the function under its original name in a file of `native/platform/`. It can call `air_orig_<name>`.
3. Run `retarget.sh` for the module, then `player.sh`.

`weak-symbols.txt` is for definitions which another object also has.

The ActionScript half of AIR's classes is changed in `native/as3-api/`: `flash_api.tsv` says which names a movie may
see, `class_bodies.py` has the bodies of methods that AIR leaves empty. These compare AIR's classes with Flash Player's:

```bash
llvm-dis-18 $W/bitcode/armv7/AbcData.bc -o /tmp/abcdata.ll && llvm-dis-18 $W/bitcode/armv7/PlayerAvmCore.bc -o /tmp/avmcore.ll
python3 -I native/as3-api/diff_api.py /tmp/abcdata.ll /tmp/avmcore.ll ~/reflashed-build/flash-player-35/fp35dbg_arm64 --swf 32
python3 -I native/as3-api/diff_bodies.py $W/player/as3-api/avmglue_abc.c ~/reflashed-build/flash-player-35/fp35dbg_arm64 avmglue
```

After a change of `avmplus/air32.patch` or `avmplus/config/`, compare the structures with AIR's (`ir` is a folder with
the modules as `.ll`):

```bash
export AVMPLUS=~/reflashed-build/avmplus
hcc="bash native/build/compile-avmplus.sh"
python3 -I native/avmplus/checks/force_layout.py ir native/build/compile-avmplus.sh /tmp/force.cpp
$hcc /tmp/force.cpp -fsyntax-only -Xclang -fno-access-control -Xclang -fdump-record-layouts > /tmp/force.dump
python3 -I native/avmplus/checks/check_layouts.py ir /tmp/force.dump
python3 -I native/avmplus/checks/check_vtables.py ir native/build/compile-avmplus.sh avmplus::AvmCore avmplus::Toplevel
```

## Flash Player 35: ActionScript 1 and 2

`all.sh` lifts the code when `native/avm1/` has changed. The tables, the log and the result (`fp35.tsv`, `fp35lift.log`,
`fp35.bc`) are in `~/reflashed-build/flash-player-35`.

In `native/avm1/tables/`:

- A call that should go to another function than AIR's of the same name: `calls.tsv`.
- A field that the matching puts in the wrong place: `layout_fixes.tsv`. The last columns of `fp35.tsv` say by which
  functions, and how, a field was found.

## Adobe's players as the reference

Flash Player's standalone projectors for Windows and Linux are the measure of what is right; get them yourself, they
cannot be in this repository. Without a screen, on Ubuntu:

```bash
sudo dpkg --add-architecture i386 && sudo apt-get update
sudo apt-get install -y --no-install-recommends wine wine32:i386 xvfb xdotool imagemagick
Xvfb :77 -screen 0 1400x1100x24 &
mkdir -p -m 700 /run/user/$UID
XDG_RUNTIME_DIR=/run/user/$UID WINEPREFIX=~/flash-wine WINEARCH=win32 DISPLAY=:77 wine flashplayer_32_sa.exe 'Z:/path/movie.swf'
```

`xdotool` operates it, `import -window root shot.png` takes a picture. A release projector traces nothing: the debugger
writes `flashlog.txt`, or let the movie store its log in a SharedObject.

Expected output goes beside the movie: `tests/movies/adobe/<name>.txt`.

## Video, sockets, RTMP

FFmpeg decodes H.264, AAC and MP3 where the browser's own decoder is not used. To change our patch, edit the clone in
`~/reflashed-build/ffmpeg`, then:

```bash
git -C ~/reflashed-build/ffmpeg diff > native/codecs/ffmpeg.patch
git -C ~/reflashed-build/ffmpeg checkout . && bash native/build/ffmpeg.sh ~/reflashed-build/ffmpeg $W
```

As configured, FFmpeg is LGPL 2.1 and linked into the player. Whoever hands out a built player has to keep to that
licence: say so, offer FFmpeg's source with `ffmpeg.patch`, and a way to link a changed one.

`?hwvideo=0` (or the option `hwVideo: false`) keeps the browser's decoder out of it, `?hwvideo=any` also takes its
software decoder, for testing without a graphics card.

Clips for `tests/movies/src/video*.hx`, to put beside the movie:

```bash
G="-f lavfi -i testsrc2=s=320x240:r=25:d=3 -f lavfi -i sine=f=440:r=44100:d=3 -map_metadata -1 -fflags +bitexact"
ffmpeg $G -c:v flv1 -g 12 -b:v 500k -c:a libmp3lame -b:a 64k a.flv
ffmpeg $G -c:v libx264 -g 25 -bf 2 -pix_fmt yuv420p -b:v 300k -c:a aac -b:a 64k b.flv
ffmpeg -i b.flv -c copy -movflags +faststart c.mp4
```

Web pages cannot open TCP connections, so sockets and RTMP go through a proxy. It connects only to what `--allow` names:

```bash
npm run socket-proxy -- --allow game.example.com:9339,843 --origin https://mysite.example
```

The option `socketProxy` ([API.md](API.md)) tells the player where it is.

## Site, extension and userscript

```bash
npm run build:site           # build/site and build/reflashed-site.zip
npm run build:extension      # build/extension: a folder and a zip for each of the four packages
npm run build:userscript     # build/reflashed.user.js (also in the site); its player comes from REFLASHED_SITE
npm run icons                # the extension's PNG icons, from extension/icons/reflashed.svg
```

The first two need the released player, and the one for older browsers if they are to have it. The site has `.br` copies
of its large files: `serve.py` sends them, as does nginx with `brotli_static on`. Those of the players take minutes, so
they are kept beside the players in the work folder, and made again only when a player changes.

To let the player use several processors on a site of your own, send these with its pages (`site/_headers` does it on
Cloudflare Pages). What such a page takes from other sites then needs CORS or `Cross-Origin-Resource-Policy` headers
there, and it loses `window.opener` of theirs:

```
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

[API.md](API.md) has the options and methods. For site owners also:

- The movie, and what it loads, comes through the browser's `fetch()`: files on another site need CORS headers there.
- Cookies are sent as in Flash. If the server's CORS answer does not allow that, a GET is repeated without them.
- A movie sees response headers of another site only if `Access-Control-Expose-Headers` lists them.
- A movie cannot set the headers that belong to the browser: Cookie, Host, Origin, Referer, User-Agent and the like.
