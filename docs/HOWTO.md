# HOWTO

Everyday tasks for people working on Reflashed.

- [Building from scratch](#building-from-scratch)
- [Rebuilding after a change](#rebuilding-after-a-change)
- [Before you commit](#before-you-commit)
- [Tests](#tests)
- [Playing and debugging a movie](#playing-and-debugging-a-movie)
- [Test movies](#test-movies)
- [Changing how AIR behaves](#changing-how-air-behaves)
- [ActionScript 1 and 2](#actionscript-1-and-2)
- [Comparing with Adobe's players](#comparing-with-adobes-players)
- [Video, sockets, RTMP](#video-sockets-rtmp)
- [Site, extension and userscript](#site-extension-and-userscript)
- [Building and deploying on GitHub](#building-and-deploying-on-github)

Run all commands from the repository's folder. Many of them use `$W`, the folder in which the native build does its
work:

```bash
export W=~/reflashed-build/work
```

(Use another path if you ran `all.sh` with `--work`.) That folder is full of Adobe's code and data, so never commit
anything from it.

## Building from scratch

You need Ubuntu 24.04, about 7 GB of disk space, and Node 18.18 or later; the tests and the linter want Node 22. The
build downloads from airdownload.adobe.com, archive.org, github.com and the package registries.

```bash
bash native/build/all.sh
```

The options are listed at the top of the script. The result is `build/reflashed-site.zip`.

If a step fails, the script shows the end of its log. The complete logs are in `~/reflashed-build/logs`. Fix the cause
and run the script again: it skips steps that are finished, unless their sources have changed. To repeat a finished
step, delete its file in `~/reflashed-build/finished`.

## Rebuilding after a change

| You changed                                                              | Run                                                                                                      |
| ------------------------------------------------------------------------ | -------------------------------------------------------------------------------------------------------- |
| `src/` or `site/`                                                        | Nothing for the tests, which build what they need. For the packages, `npm run build:site` and the others |
| `extension/`                                                             | `npm run build:extension`                                                                                |
| `userscript/`                                                            | `npm run build:userscript`                                                                               |
| `native/apple`, `native/platform`, `native/c-library` or `native/codecs` | `player.sh` and `release.sh`                                                                             |
| `native/jit`                                                             | `jit.sh`, `player.sh` and `release.sh`                                                                   |
| `ir-patches.txt` or `weak-symbols.txt` in `native/retarget`              | `retarget.sh` for each module you changed, then `player.sh` and `release.sh`                             |
| The LLVM passes, or the retargeting itself                               | `all.sh`                                                                                                 |

These are the scripts:

```bash
bash native/build/jit.sh $W
```

```bash
W=$W bash native/retarget/retarget.sh $W/bitcode/armv7/<module>.bc $W/objects
```

```bash
bash native/build/player.sh $W && bash native/build/release.sh $W
```

`jit.sh` only compiles what is out of date, and so does `native/retarget/all-modules.sh $W`, which goes through all of
AIR's modules. The JIT needs avmplus. If that isn't beside the work folder, set `AVMPLUS` to where it is.

There are two more builds of the player ([ARCHITECTURE.md](ARCHITECTURE.md#three-builds-of-the-player) explains them).
Make them before a release, or when you want to test in the browsers they are for. The one for older browsers:

```bash
bash native/build/no-tail-calls.sh $W
```

And the one with helper threads:

```bash
bash native/build/threads.sh $W
```

## Before you commit

```bash
npm run typecheck && npm run lint && npm run format && npm test
```

`npm run lint` uses ESLint for TypeScript, [Ruff](https://docs.astral.sh/ruff/) for Python, ShellCheck for shell scripts
and clang-tidy for C. If you only touched one side, `npm run lint:ts` or `npm run lint:native` is quicker.
`npm run format` runs Prettier, Ruff and clang-format.

Some of these don't come with `npm install`:

```bash
apt-get install clang-format-18 clang-tidy-18
pip install ruff shellcheck-py
```

GitHub runs the same checks on every push (`.github/workflows/checks.yml`).

## Tests

```bash
npm run test:unit                           # only tests/unit: no browser or native build needed, takes seconds
npm test                                    # everything
npm test -- corpus drag                     # files with these words in their name
npm test -- -g "About window"               # tests with these words in their name
```

There is nothing to build by hand first. Each run builds what its tests need from the current sources, in a folder of
its own (`build/runs/<process id>`), so two runs at once don't get in each other's way. The results of failed tests end
up there as well. A later run removes the folder.

The browser tests use Playwright's Chromium (`npx playwright install chromium`), or the one that `CHROME` points to.

| Folder             | What it tests                                                                                         |
| ------------------ | ----------------------------------------------------------------------------------------------------- |
| `tests/unit`       | Logic that needs neither a browser nor the player                                                     |
| `tests/player`     | The player: drawing, keyboard, sound, files, camera, and movies whose output is compared with Adobe's |
| `tests/element`    | `<reflashed-player>`, its options and the plug-in's methods                                           |
| `tests/windows`    | The context menu, About, Settings                                                                     |
| `tests/extension`  | The extension, in Chromium and Firefox                                                                |
| `tests/userscript` | The userscript, with a stand-in for a manager and with real ones                                      |
| `tests/native`     | Our versions of AIR's drawing code and of VP6, compared bit for bit with AIR's and FFmpeg's           |

`tests/player/corpus.spec.ts` is the one to run most often. It plays a set of small movies that each turn green if all
is well, once with the JIT and once with the interpreter.

Some tests need something you may not have. They are skipped if it is missing:

| Variable                                          |                                                                                      |
| ------------------------------------------------- | ------------------------------------------------------------------------------------ |
| `W`, or `REFLASHED_WASM` and `REFLASHED_WASM_NT`  | The work folder, or the paths of the player and the one for older browsers           |
| `REFLASHED_WASM_MT`                               | The player with helper threads, if it isn't in the work folder                       |
| `THREADS=1`                                       | Runs everything with that player                                                     |
| `FIREFOX`, `FIREFOX115`, `FIREFOX100`, `CHROME95` | Paths of other browsers. They need a display: `Xvfb :77 &` and `DISPLAY=:77` will do |
| `VIOLENTMONKEY`, `TAMPERMONKEY`, `GREASEMONKEY`   | Userscript managers for Firefox: their `.xpi` files from addons.mozilla.org          |
| `RUFFLE`                                          | A clone of [Ruffle](https://github.com/ruffle-rs/ruffle), for its test movies        |
| `VP6_MOVIES`                                      | More movies with VP6 video, separated by `:`                                         |
| `WORKERS`                                         | How many tests run at the same time                                                  |

You can get old versions of Firefox from archive.mozilla.org, and of Chrome from Chromium's snapshots. Keep Firefox from
updating itself with a `distribution/policies.json` that says `{"policies": {"DisableAppUpdate": true}}`. Selenium
fetches the drivers.

**Ruffle's tests** are about 4,700 movies, each with what Adobe's player traces for it. All of them take about 15
minutes; give a name to run some:

```bash
RUFFLE=~/ruffle npm run test:ruffle -- 'avm2/focus'
```

**The fuzzers** look for crashes, one with damaged movies and one with random input. Their options are at the top of the
two scripts in `tests/fuzz`:

```bash
npm run fuzz:files -- --count 500 tests/movies/*.swf
npm run fuzz:input -- --count 200 tests/movies/*.swf
```

**The benchmark** compares the speed of our drawing code with AIR's: `npx tsx tests/tools/bench.ts`, with `W` set.

## Playing and debugging a movie

To try a movie by hand, build the site and serve it, then drop it on the demo page, `http://localhost:8080/demo.html`:

```bash
npm run build:site && python3 build/site/serve.py
```

To do the same thing again and again, script it:

```bash
npm run play -- game.swf 'wait 5' 'click 100 50' 'hold ArrowRight 2' 'fps 5' 'shot out.png'
```

This opens the movie in a bare test page, carries out the steps, and prints what they find. Steps can use the mouse, the
keyboard and the context menu, take screenshots, and measure the frame rate, memory or a CPU profile. They are all
listed in `tests/tools/play.ts`.

The test page has options that show what the player is doing. Pass them with `--query`, and add `--log` to see the
output, as in `npm run play -- game.swf --query 'jit=0&stack' --log`:

| Option                |                                                                       |
| --------------------- | --------------------------------------------------------------------- |
| `astrace`             | The movie's `trace()` output                                          |
| `jit=0`               | Run ActionScript 3 in the interpreter                                 |
| `stack`               | The WebAssembly stack when there is an error                          |
| `jittrace=4`          | Every error that ActionScript 3 throws, with the methods on the stack |
| `gllog`, `glerrors`   | OpenGL calls, or only the errors                                      |
| `vfstrace`            | Files the player looked for and didn't find                           |
| `lctrace`             | LocalConnection                                                       |
| `trace`, `tracen=<n>` | Objective-C messages                                                  |

The rest are in `src/testpage/index.ts`.

Some help has to be built in:

- Function names in stacks and profiles are only in `reflashed.wasm`; the released `reflashed.opt.wasm` has none. Use
  the first with `REFLASHED_WASM=$W/player/reflashed.wasm npm run play -- ...`.
- `LINK_MAP=1 bash native/build/player.sh $W` writes `$W/player/reflashed.map`.
- `KEEP_IR=1` makes `retarget.sh` keep the module's final IR.
- `AIR_TRACE='<regular expression>'` makes `retarget.sh` log every call of the functions whose names match. Open the
  page with `trace` to see them.

If something goes wrong in Firefox only after a while, set `javascript.options.wasm_baselinejit` to `false`. If it then
goes wrong at once, you are looking at a bug in Firefox's optimising compiler.

## Test movies

`tests/movies/` is arranged by how a movie is judged:

- `corpus/`: the movie turns green when all is well.
- `adobe/`: what Adobe's player traced is in a `.txt` file beside the movie.
- `avm1/`: checks that a condition that doesn't hold isn't taken.
- Those directly in the folder belong to the tests that name them.

The sources are in the `src/` folder beside each group. For ActionScript 3 they are Haxe, so you need Haxe 4
(`apt-get install haxe`). For ActionScript 1 and 2 they are TypeScript that writes the SWF (`tests/lib/swf`), with
scripts that it compiles.

```bash
npm run movies                      # rebuilds all committed movies
npm run movies -- fxbench keys      # rebuilds these; ones that aren't committed go to build/movies/
```

The first lines of a Haxe source say how to build it:

```haxe
// movie: name=workers swf=32 size=320:240 fps=24 colour=ffffff defs=dontWaitStage
```

One source can produce several movies, each with a line and a `name` of its own. Without a `name` the movie is called
after the file. Haxe sets `stage.align` to the top left by itself, and `defs=dontWaitStage` stops it from doing so.

The sources are formatted with [haxe-formatter](https://github.com/HaxeCheckstyle/haxe-formatter) and
`tests/hxformat.json`.

A few movies are for comparing two builds, and only their sources are committed: `fxbench` (blend modes and filters),
`rasterfuzz` (random shapes, with flashVars such as `from=0&count=1500`), `rastertiles`, and `kids` (removing many
children). The last three trace checksums.

Two more are for comparing players by hand. `tests/movies/adobe/as2stress` has its own README. The scripts
`tests/movies/src/*-as2.as` go into the first frame of a movie with
[FFDec](https://github.com/jindrapetrik/jpexs-decompiler).

## Changing how AIR behaves

To replace one of AIR's C++ functions:

1. In `native/retarget/ir-patches.txt`, rename the definition in its module to `air_orig_<name>` and add a `declare`
   with the original name. There are plenty of examples in the file.
2. Write your function under the original name in `native/platform/`. It can still call `air_orig_<name>`.
3. Run `retarget.sh` for the module, then `player.sh`.

If another object defines the same function too, use `weak-symbols.txt` instead.

The ActionScript half of AIR's built-in classes is changed in `native/as3-api/`. `flash_api.tsv` says which names a
movie can see, and `class_bodies.py` supplies the bodies of methods that AIR leaves empty. These scripts list the
differences between AIR's classes and Flash Player's:

```bash
llvm-dis-18 $W/bitcode/armv7/AbcData.bc -o /tmp/abcdata.ll && llvm-dis-18 $W/bitcode/armv7/PlayerAvmCore.bc -o /tmp/avmcore.ll
python3 -I native/as3-api/diff_api.py /tmp/abcdata.ll /tmp/avmcore.ll ~/reflashed-build/flash-player-35/fp35dbg_arm64 --swf 32
python3 -I native/as3-api/diff_bodies.py $W/player/as3-api/avmglue_abc.c ~/reflashed-build/flash-player-35/fp35dbg_arm64 avmglue
```

If you change `native/avmplus/air32.patch` or `native/avmplus/config/`, check that the structures still match AIR's.
Here `ir` is a folder with AIR's modules as `.ll` files:

```bash
export AVMPLUS=~/reflashed-build/avmplus
hcc="bash native/build/compile-avmplus.sh"
python3 -I native/avmplus/checks/force_layout.py ir native/build/compile-avmplus.sh /tmp/force.cpp
$hcc /tmp/force.cpp -fsyntax-only -Xclang -fno-access-control -Xclang -fdump-record-layouts > /tmp/force.dump
python3 -I native/avmplus/checks/check_layouts.py ir /tmp/force.dump
python3 -I native/avmplus/checks/check_vtables.py ir native/build/compile-avmplus.sh avmplus::AvmCore avmplus::Toplevel
```

## ActionScript 1 and 2

`all.sh` lifts the code out of Flash Player 35 again whenever `native/avm1/` has changed. The tables, the log and the
result (`fp35.tsv`, `fp35lift.log`, `fp35.bc`) are in `~/reflashed-build/flash-player-35`.

Two files in `native/avm1/tables/` are for corrections:

- `calls.tsv`, if a call should go to a different function than AIR's of the same name.
- `layout_fixes.tsv`, if a field was matched to the wrong place. The last columns of `fp35.tsv` say how each field was
  found, and from which functions.

## Comparing with Adobe's players

Adobe's standalone players ("projectors") for Windows and Linux decide what is right. We can't put them in the
repository, so you have to find them yourself. The Windows one runs under Wine, and on a server without a screen, under
Xvfb:

```bash
sudo dpkg --add-architecture i386 && sudo apt-get update
sudo apt-get install -y --no-install-recommends wine wine32:i386 xvfb xdotool imagemagick
Xvfb :77 -screen 0 1400x1100x24 &
mkdir -p -m 700 /run/user/$UID
XDG_RUNTIME_DIR=/run/user/$UID WINEPREFIX=~/flash-wine WINEARCH=win32 DISPLAY=:77 wine flashplayer_32_sa.exe 'Z:/path/movie.swf'
```

`xdotool` can click and type in it, and `import -window root shot.png` takes a screenshot. For `trace()` output use the
debug version, which writes `flashlog.txt`. The release version traces nothing, but the movie can save its log in a
SharedObject.

Save what the player printed as `tests/movies/adobe/<name>.txt`.

## Video, sockets, RTMP

### FFmpeg

FFmpeg decodes H.264, AAC and MP3 whenever the browser's own decoder isn't used. We patch it slightly. To change the
patch, edit the clone in `~/reflashed-build/ffmpeg` and run:

```bash
git -C ~/reflashed-build/ffmpeg diff > native/codecs/ffmpeg.patch
git -C ~/reflashed-build/ffmpeg checkout . && bash native/build/ffmpeg.sh ~/reflashed-build/ffmpeg $W
```

The way we configure it, FFmpeg is under the LGPL 2.1 and is linked into the player. If you distribute a build you have
to follow that licence: say that it contains FFmpeg, offer FFmpeg's source along with `ffmpeg.patch`, and offer a way to
link a changed version.

### Test clips and hardware decoding

Add `?hwvideo=0` to the address (or set the option `hwVideo: false`) to keep the browser's decoder out of it. With
`?hwvideo=any` its software decoder is used too, which lets you test that path without a graphics card.

These commands make the clips that `tests/movies/src/video*.hx` play. Put them beside the movie:

```bash
G="-f lavfi -i testsrc2=s=320x240:r=25:d=3 -f lavfi -i sine=f=440:r=44100:d=3 -map_metadata -1 -fflags +bitexact"
ffmpeg $G -c:v flv1 -g 12 -b:v 500k -c:a libmp3lame -b:a 64k a.flv
ffmpeg $G -c:v libx264 -g 25 -bf 2 -pix_fmt yuv420p -b:v 300k -c:a aac -b:a 64k b.flv
ffmpeg -i b.flv -c copy -movflags +faststart c.mp4
```

### The socket proxy

Web pages can't open TCP connections, so sockets and RTMP go through a proxy, which only connects to what `--allow`
names:

```bash
npm run socket-proxy -- --allow game.example.com:9339,843 --origin https://mysite.example
```

Tell the player where it is with the `socketProxy` option ([API.md](API.md#network)).

## Site, extension and userscript

```bash
npm run build:site           # build/site and build/reflashed-site.zip
npm run build:extension      # build/extension: a folder and a zip for each of the four packages
npm run build:userscript     # build/reflashed.user.js (the site gets a copy too)
npm run icons                # the extension's PNG icons, from extension/icons/reflashed.svg
```

The site and the extension need the released player, and the one for older browsers if they are to support those. The
userscript downloads the player from `REFLASHED_SITE`, which is reflashed.pages.dev if you don't set it.

The site has compressed `.br` copies of its large files. `serve.py` sends those, and nginx does with `brotli_static on`.
Compressing the players takes minutes, so the results are kept in the work folder and only made again when a player
changes.

### Notes for site owners

- The movie, and everything it loads, comes through the browser's `fetch()`. Files on another site need CORS headers
  there.
- Cookies are sent as Flash did. If the other server's CORS answer doesn't allow that, a GET is repeated without them.
- A movie only sees the response headers of another site that `Access-Control-Expose-Headers` lists there.
- A movie can't set headers that belong to the browser, such as Cookie, Host, Origin, Referer and User-Agent.

### Using several processors

The player can spread its drawing over several processors, but browsers only allow that on pages sent with these
headers:

```
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

They come at a price. Whatever such a page loads from other sites needs CORS or `Cross-Origin-Resource-Policy` headers
there, and the page loses its connection to windows of other sites (`window.opener`). On Cloudflare Pages,
`site/_headers` sends them.

## Building and deploying on GitHub

A commit with `[build]` in its message makes GitHub build everything from the sources, run the tests, and put the site,
the extensions and the userscript on the run's page under Artifacts (`.github/workflows/build.yml`), where they stay for
a week. You can also start it with "Run workflow" on the Actions page. If the native sources haven't changed since an
earlier run, that run's player is used. The tests are split into two shards; `npm test -- --shard=1/2` runs the first of
them on your machine.

If you tick "deploy" when you start it by hand, the site is published to reflashed.pages.dev once the tests pass. The
userscript takes its player from that address. For this you need:

- a Cloudflare Pages project named `reflashed` that takes direct uploads (not one connected to Git), with `main` as its
  production branch
- the repository secrets `CLOUDFLARE_ACCOUNT_ID` and `CLOUDFLARE_API_TOKEN`; the token needs the permission Account,
  Cloudflare Pages, Edit

Keep in mind that what gets published contains code derived from Adobe's AIR SDK and Flash Player, and Microsoft's
`ding.wav`.
