# Browsers, extension and userscript

What each browser needs, and playing Flash on pages that are not ours.

## Firefox 115 and Safari 14: no wasm tail calls

- **Firefox 115 ESR** ("wasm validation error: unrecognized opcode: 13 0", i.e. return_call_indirect): llc had
  `+tail-call`, so LLVM turned tail calls into return_call (5,542 in the release build; 9,030 before wasm-opt). Firefox
  has wasm tail calls from 121, Safari from 18.2. Everything else the release uses is in Firefox 115 (checked with
  `wasm-opt --detect-features` and a scan for newer opcodes): SIMD128, bulk memory, legacy wasm exceptions, non-trapping
  float-to-int, sign extension, mutable globals. The JIT's modules use none of the newer ones. Without tail calls the
  render benchmark drops from 36.2 to 32.7-34.0 presents/s (6-10%), so there are two players: `reflashed.wasm` (tail
  calls, the default) and `reflashed_nt.wasm` (`no-tail-calls.sh $W nt`; its objects are in `$W/no-tail-calls`).
  reflashed.js validates a 26-byte module with one return_call and loads the nt player when the browser rejects it. The
  objc framework objects ($W/player/apple) are only rebuilt when their sources change: delete them when switching flags.
- **Safari before 16.4** is not supported: it lacks SIMD, and older ones wasm exceptions (15.2), bulk memory and
  non-trapping conversions (15).

## The extension

`extension/` is an MV3 extension for Chromium and Firefox around the same `src/element/` (its `host` glue replaces
fetching and compiling).

- A page's Content-Security-Policy that lacks `wasm-unsafe-eval` forbids `new WebAssembly.Module` in the page's world.
  In Chromium the isolated world may compile, and a synchronous CustomEvent's detail carries the module over, so the JIT
  works at full speed. Firefox refuses to clone a module across principals (cloneInto throws, postMessage gives
  `messageerror`): a frame of `player.html` there. The element puts the frame in itself (the extension only makes it),
  so that the turn that ends a load ends a frame's too: destroy() or another movie takes the frame away, whose movie
  would else go on with its sound behind the next.
- `player.html` is an extension page: a plain fetch there has the extension's host permissions and the visitor's
  cookies. Movies in it load through `src/takeover/policy.ts` with the rights of their own address, and
  allowScriptAccess is never.
- Any page can frame `player.html` with any text after the `#`, so of the options in it only those that the takeover's
  own frame sends count (`src/takeover/frame-request.ts`): `camera: 'allow'` there would skip the player's question.
- `RufflePlayer` is a fixed accessor whose `invoked` is true: a copy of Ruffle that loads later leaves the page's movies
  alone.
- Tests with Ruffle 0.8.0 on the page, in Chromium and Firefox 162 (WebDriver BiDi over Node's WebSocket, no
  geckodriver).

## The extension in Firefox 115 to 127

**The extension in Firefox 115 to 127**: the build without wasm tail calls goes into the Firefox package, and
`legacy.ts` stands in for content scripts in the page's world (new in 128): `window.eval` in the page at document_start,
or a `<script>` of the extension's where the page's policy forbids eval (Firefox lets it through). The player's scripts
come the same way from the bridge. `sender.origin` came in 126, so the bridge says when its page has none. Firefox
before 127 leaves "access your data for all websites" of a new extension to the visitor: the options page asks at the
installation.

## A manifest Firefox 115 refuses

- **Firefox 115**: 115.15 refuses an extension whose manifest has `data_collection_permissions` (115.47 only warns);
  `AMO=1 scripts/extension.ts` adds it for addons.mozilla.org. Turn updates off for a test copy
  (`distribution/policies.json`, `DisableAppUpdate`): ours had become 153. Its automation sends no pointer events, so
  the menu's test there uses xdotool.

## Which browsers run it

- **Tested** with the released site (41 API checks, Stage3D, a tone, Sorenson and H.264 video, About, the menu):
  Chromium 90 and 94 fail (no wasm exceptions; 90 no SIMD either), 95, 97, 102, 109, 111, 112 and 159 pass. Firefox 99
  fails (no exceptions), 100, 113, 115, 120, 121 and 140 pass; 88 and 89 did not start here. WebKit (Playwright's Linux
  builds, not Safari itself): 15.4 and 16.0 fail (no SIMD); 17.4, 18.0, 18.2, 26 and a later one run. The 16.4 build ran
  the wasm but had no WebGL2 here, so Safari 16.4 is from its engine's features, not seen.
- **WebKit crashes in its own compiler.** Builds 2083 (18.0), 2123 (18.2) and 2215 lost the page now and then with the
  tail-call player (3 of 5, 2 of 7, 2 of 2 runs), always at the same place in JavaScriptCore. The build without tail
  calls: none of 4, 2 of 10 (and one failed start), none of 3. With `JSC_useOMGJIT=0` 18.2 had no crash in 6 runs, so it
  is its optimising compiler. 2248 ran both builds without one (2 runs each). Safari therefore always gets
  `reflashed_nt.wasm`; 18.2 may still crash.
- **Firefox 100** has no `new CSSStyleSheet()`: the menu and the dialogs did not load. They fall back to a `<style>` in
  each shadow tree.
- **Too old a browser** is told so in words ("Reflashed needs a newer browser: ..."), not with the compiler's error.
- Firefox warns that wasm's `try` is deprecated. It is harmless; `try_table` would need Chrome 137, Firefox 131, Safari
  18.4. Binaryen 134 converts the player (`wasm-opt --translate-to-exnref --emit-exnref`, 8 s, the result validates);
  the JIT's own `try` (jit/method_code.cpp) would have to change too.

## Chrome 95 to 111; smaller downloads

- **Two Chrome packages.** Chrome 95 and 97 refuse a manifest with `'wasm-unsafe-eval'`, and a version 3 extension can't
  run wasm without it, so `chrome95` has a version 2 manifest and `extension/src/oldchrome.ts` stands in for
  `chrome.scripting`, `storage.session` and the promises. 95, 97, 102 and 111 pass all 18 checks. The page's own scripts
  are asked for by a synchronous request before the page's first script, so sites that look for Flash find it.
- **Two Firefox packages.** One held both builds of the player (11.2 MB); now each holds one (6.9 MB).
- **Smaller player, same speed**: 14.33 -> 13.76 MB, with brotli 3.05 -> 3.01 MB. Only code that never ran went: H.264
  of 12 and 14 bits, FFmpeg's transforms for doubles and integers (AAC asks for floats), and names and producers in the
  wasm. Nothing is compiled for size (`-Os`).
- **What Flash does with those streams** (an 8-bit clip with its SPS relabelled, in Adobe's Flash Player 32): 9 and 10
  bits in High 10 play; profile 244 shows nothing at any depth, 8 bits 4:2:0 included. Ours showed 244; now it does not.
  (12 bits in High 10, which the standard does not have, is solid green there and black here.)
- Checked old against new: six AAC and MP3 clips sample for sample, twelve clips and movies pixel for pixel. Busy time a
  picture: 720p H.264 12.1 -> 11.7 ms, Stick RPG 4.7 -> 4.3 ms, compiling 65 -> 60 ms: the same within the noise.
- **The site** has `.br` copies of scripts and fonts (reflashed.js 45 -> 14 KB, a font 411 -> 169 KB), and `serve.py`
  answers a returning visitor with 304 instead of the player again.
- Not done: Binaryen 134 (0.1% more for four times the build time), fonts without their unused tables (the Liberation
  licence asks for another name then).

## Everything Ruffle's API offers

- **The extension on sites written for Ruffle.** ooooooooo.ooo keeps its movies in archives and answers `window.fetch`
  itself: the extension used its own fetch and got a 404. Movies are now asked for through the page's fetch when it has
  replaced it, with a `Request` as Ruffle does. The whole API of Ruffle 0.8 is there (`load` settles once the movie is
  on its way, `metadata` with every field, `traceObserver`, `onFSCommand`, `sources.extension`, ...) and where a page
  uses Ruffle the elements carry its names (`ruffle-player`, `ruffle-embed`, `ruffle-object`), with the attributes
  copied.
- Also as in Ruffle: a new `src`/`data`/`movie` loads another movie, an element taken out of the page stops, `.spl`,
  YouTube's `/v/` embeds and Flash inside `<video>`/`<audio>` are left to the browser.

## Pages that replace the browser's own functions

The player runs among the page's scripts, so what they put in place of the browser's functions is what it gets.

- **kongregate.com** has Prototype.js 1.7.3 around its games. Its `Array.from` ignores the second argument, so a list
  made with `Array.from({ length }, make)` held `undefined` and the player's script failed ("Iterator value undefined is
  not an entry object"). `listOf()` (`src/common/list-of.ts`) makes such lists, and the linter refuses the other way.
  Prototype's `map`, `find`, `some`, `every`, `reverse` and `Object.values` do what is asked of them here.
- **flashlegacy.com** has a `Proxy` in `localStorage`'s place, to notice saves. It hands `Reflect.get` itself as the
  receiver, so `length` throws "Illegal invocation"; methods and `Object.keys` work. The store is still used through it.
  Whatever else goes wrong while files are restored is logged, and the movie starts without them.

## The userscript

- **The userscript** (`userscript/`) is the extension's page code with another answering side. Its page part is called
  with the page's window as `window`, `self` and `globalThis`, since managers give scripts one of their own;
  Greasemonkey's scripts are in another world, so there it goes in as text. Files come from the site and not as
  `@resource`, which Violentmonkey would copy into every page. In Firefox, Violentmonkey 2.50 and Greasemonkey 4.14 pass
  all the tests but the strict policy's page, where nothing showed (skipped there; not looked into). No manager was
  tried in Chromium.
- **Tampermonkey 5.5.1** asks before the first request to another site. "Always allow all domains" opens a `confirm()`
  of its own, which WebDriver dismisses, and Tampermonkey then takes the request as refused: the test presses "Always
  allow". On the page with its own Ruffle it starts the script too late so often that 4 of 15 runs lost all six tries
  (below), so that test fails there now and then.
- **A manager may start the script too late.** Violentmonkey did once in Firefox, on a busy machine, and Userscripts
  does as a rule: the page's own Ruffle has already put its elements in, and `RufflePlayer.invoked` comes too late. The
  player then turns `ruffle-object` and `ruffle-embed` back into what they replaced (`page-content.ts`), and the movie
  starts again in ours; Ruffle goes on replacing elements that are added later, which are taken back the same way. A
  player that the page's script made with `createPlayer` stays Ruffle's: the page holds it. The extension's scripts run
  before any of the page's.
- An error in the extension's frame for such pages left the player without a word; it shows now.
- **No `@inject-into`.** `auto` in the header broke every test with Tampermonkey 5.5.1 in Firefox ("Permission denied to
  access object" on pages), which `page` or no line does not; `page` breaks Userscripts. Run the manager tests with the
  real managers (`TAMPERMONKEY`, `VIOLENTMONKEY`, `GREASEMONKEY`: their `.xpi` from addons.mozilla.org) after any change
  of the header: the stand-ins do not see it.
- **Userscripts (Safari)**, by its source: `@inject-into page` strips every GM function, and `auto` with grants means a
  content world (`userscript/world.ts` then enters the page with a `<script>`). It has no `unsafeWindow`, `GM_getValue`
  or `anonymous`, and calls `finalUrl` `responseURL`. Its requests are `XMLHttpRequest` without credentials, which by
  the Fetch standard sends no cookies to other sites; not checked in Safari. It asks its background page before running
  scripts, so it is late. The stand-in is a DevTools isolated world: a Chrome V3 content script's inline `<script>` is
  under the extension's policy, not the page's, and Chromium loads no V2 extension any more.
- `npm test -- userscript extension` has one failure that the whole suite has not: the first stand-in test gets 404 for
  `js/player.js`. It does so without the Safari changes too; not looked into.

## Newgrounds' games for the Newgrounds Player

Games that Newgrounds does not run with Ruffle are not in their page at all. On Windows the page links to
`newgroundsplayer:<id>` (seen on game 571250) or `newgroundsplayer:<id>_<key>_1` (the key usually empty: 430011);
elsewhere it says the game cannot run on this device. The Newgrounds Player (1.0.6, disassembled) is a window around
Flash's ActiveX control: it takes the address `https://www.newgrounds.com/portal/swf-player-meta/<id>` from its string
table, with `_<key>` when there is one. The answer is JSON with `swf`, `width`, `height`, `title` and `flashVars` (also
as [NGPlayerNET](https://github.com/InvoxiPlayGames/NGPlayerNET) reads it). The page's script asks the same from the
game's own page (`src/element/page/newgrounds.ts`), so no user agent has to change, and puts an `<embed>` where the
notice was, with `base` at the movie's folder, as the Player has no page. Only the extension and the userscript do this:
it is not a player's business on anyone's own site. The answer for game 430011, from a visitor's browser, has `width`
and `height` as strings, `swf` on `uploads.ungrounded.net` with a query, and no `flashVars`. The game itself has not
been run from here (Newgrounds' bot protection refuses our requests): the test uses a stand-in page and answer.

## A size that changes while the player loads

The stage gets its size when the player is made, `player.resize` comes only when it has started, and the element knows
the player only then. A style sheet that arrives in between (seen on the demo page with the extension installed, which
puts its player in before the sheet) left the stage at the old size: the movie 640 pixels wide in a box of 683, black
beside it. The element therefore resizes once after the start if its size changed since before it (`player-element.ts`).

## The website

- **Pages** are `site/layout.html` around each file of `site/pages` (`scripts/site-pages.ts`); no generator, so that
  `npm run build:site` stays the only step. `site/viewer.html` plays a visitor's own file, `site/embed.html` has each
  kind of Flash markup.
- **The Downloads page offers the extensions' zips**, which `build:site` copies from `build/extension`: build those
  first, or build the site again after them, as CI does.
- **Complete at the first paint** (`site/first-paint.ts`, `scripts/first-paint.ts`). From page to page the dark theme's
  visitors saw the light one, the switch sliding over, and in Firefox the logo gone for a moment, though all of it was
  cached. A script at the end of the page is too late for the theme, so a small one in the head sets it, and ticks the
  switch from a `MutationObserver`: a script right after the switch was still seen for one frame in Chrome, which paints
  before it runs one. Cloudflare Pages sends `max-age=0, must-revalidate` with every file, so that a cached picture
  waits for the server's 304; `site/_headers` gives pictures an hour. A changed picture that must be seen at once needs
  a new name.
- **The background jumped from page to page** where a scroll bar takes room (Windows): Home and Demo fit a tall window,
  Downloads and Branding do not, so a `cover` background and the column had 17px more or less. A bar on every page
  (`overflow-y: scroll`) keeps it still, but the maintainer does not want one. Firefox on Linux lays its bar over the
  page; `widget.gtk.overlay-scrollbars.enabled` = false shows it there.
- **The demo's movie** (`site/assets/algorithmcrew.swf`) is in the repository by the maintainer's decision, who says
  they have the right to publish it: an exception to the rule against third-party SWFs, not a precedent. It calls
  `core.mochibot.com` when played. The window takes its shape, and any other movie's, from `loadedmetadata`.

The site's scripts are minified and have no source maps: a map holds the sources, and the site would serve it. The
extensions and the userscript stay readable, which their stores ask for.

For a website of one's own the build puts `downloads/reflashed-selfhost.zip` beside the extensions (`scripts/site.ts`):
the player without the site's pages and movies, and of the brotli copies the players' only, to stay under the 25 MiB a
file that Cloudflare Pages takes.

**Tap highlight.** Chrome on a phone flashes a blue box over what a tap lands on if it looks clickable, and the movie's
canvas takes the movie's pointer cursor, so the whole movie flashed. The element and the player's windows set
`-webkit-tap-highlight-color: transparent` on their hosts (inherited).
