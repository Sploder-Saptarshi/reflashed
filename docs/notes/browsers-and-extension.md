# Browsers, the extension and the userscript

What each browser needs, how the extension and the userscript work on other people's pages, and what we learned from
particular sites. The last part is about our own website.

## Which browsers run the player

We tested the released site with 41 API checks, Stage3D, a tone, Sorenson and H.264 video, About and the menu.

| Browser  | Passes                               | Fails                                                |
| -------- | ------------------------------------ | ---------------------------------------------------- |
| Chromium | 95, 97, 102, 109, 111, 112, 159      | 90 (no wasm exceptions, no SIMD), 94 (no exceptions) |
| Firefox  | 100, 113, 115, 120, 121, 140         | 99 (no exceptions); 88 and 89 didn't start here      |
| WebKit   | 17.4, 18.0, 18.2, 26 and a later one | 15.4, 16.0 (no SIMD)                                 |

WebKit means Playwright's Linux builds, not Safari itself. The 16.4 build ran the wasm but had no WebGL2 here, so
support for Safari 16.4 is inferred from its engine's features and hasn't been seen.

A browser that is too old gets a message in plain words ("Reflashed needs a newer browser: ...") instead of the
compiler's error.

**Firefox 100** has no `new CSSStyleSheet()`, so the menu and the dialogs didn't load. They now fall back to a `<style>`
in each shadow tree.

**Firefox warns that wasm's `try` is deprecated.** The warning is harmless. The replacement, `try_table`, would need
Chrome 137, Firefox 131 and Safari 18.4. When the time comes, Binaryen 134 can convert the player
(`wasm-opt --translate-to-exnref --emit-exnref` takes 8 s and the result validates), and the `try` that the JIT writes
(`native/jit/method_code.cpp`) has to change too.

### The player without tail calls

Firefox has wasm tail calls from version 121, Safari from 18.2. Older ones reject the normal player with "unrecognized
opcode: 13 0" (`return_call_indirect`). Everything else the player uses is in Firefox 115: SIMD128, bulk memory, the
older wasm exceptions, non-trapping float-to-int, sign extension and mutable globals. We checked this with
`wasm-opt --detect-features` and a scan for newer opcodes. The JIT's modules use nothing newer either.

Leaving tail calls out costs 6 to 10% in a drawing benchmark (32.7 to 34.0 frames a second instead of 36.2). So there
are two players: `reflashed.wasm` with tail calls, and `reflashed_nt.wasm` without. `reflashed.js` validates a 26-byte
module that contains one `return_call`, and loads the second player if the browser rejects it.

### WebKit crashes in its own compiler

With the tail-call player, WebKit builds 2083 (18.0), 2123 (18.2) and 2215 lost the page now and then (3 of 5, 2 of 7
and 2 of 2 runs), always at the same place in JavaScriptCore. Without tail calls it was none of 4, 2 of 10 (plus one
failed start) and none of 3. With `JSC_useOMGJIT=0`, 18.2 didn't crash in 6 runs, which points at its optimising
compiler. Build 2248 ran both players without a crash, twice each. Safari therefore always gets `reflashed_nt.wasm`, and
18.2 may still crash.

### The size of the download

The player shrank from 14.33 to 13.76 MB (with brotli from 3.05 to 3.01) by leaving out code that never ran: H.264 of 12
and 14 bits, FFmpeg's transforms for doubles and integers (AAC asks for floats), and the names and producers sections of
the wasm. Nothing is compiled for size. Six AAC and MP3 clips came out the same sample for sample, twelve clips and
movies pixel for pixel, and the speed is the same within the noise.

Two ideas were dropped. Binaryen 134 saves another 0.1% for four times the build time. Removing unused tables from the
fonts would mean renaming them, as the Liberation licence requires.

## The extension

`extension/` is a Manifest V3 extension for Chromium and Firefox around the same element (`src/element/`) that websites
use. Only fetching and compiling are replaced, through `host`.

**Compiling where the page forbids it.** A page whose Content-Security-Policy lacks `wasm-unsafe-eval` forbids
`new WebAssembly.Module` in its own world. In Chromium the extension's isolated world may still compile, and the
`detail` of a synchronous CustomEvent carries the module over, so the JIT runs at full speed. Firefox refuses to clone a
module across principals (`cloneInto` throws, `postMessage` gives `messageerror`), so there the movie plays in a frame
with the extension's `player.html`.

The element puts that frame into the page itself; the extension only makes it. That way, whatever ends a load also
removes the frame. Otherwise the old movie would go on playing its sound behind the next one.

**`player.html` has more rights than the page.** A plain fetch there has the extension's host permissions and the
visitor's cookies. So movies in it load through `src/takeover/policy.ts` with the rights of their own address, and
`allowScriptAccess` is always "never". Any page can also frame `player.html` with whatever it likes after the `#`.
Options therefore only count if they come from the takeover's own frame (`src/takeover/frame-request.ts`). Otherwise a
page could write `camera: 'allow'` and skip the player's question.

**Helper threads in `player.html`.** The `chrome` package's manifest isolates the extension's pages
(`cross_origin_embedder_policy`, `cross_origin_opener_policy`), and carries `reflashed_mt.wasm`. The extension's policy
forbids a worker made from text, so the helpers come from `player/js/helper.js`. Movies that play in the web page stay
on one thread: only the page's server can isolate it. Firefox has no way to isolate an extension's pages
([bug 1673477](https://bugzilla.mozilla.org/show_bug.cgi?id=1673477), still open in December 2026), and the Chrome 95
package is Manifest V2 with a player that has no threads.

**A page with its own Ruffle.** `RufflePlayer` is a fixed accessor whose `invoked` is true, so a copy of Ruffle that
loads later leaves the page's movies alone. We tested this with Ruffle 0.8.0 on the page, in Chromium and Firefox.

### Two packages for each browser

**Chrome 95 to 111.** Chrome 95 and 97 refuse a manifest with `'wasm-unsafe-eval'`, and a version 3 extension can't run
wasm without it. The `chrome95` package has a version 2 manifest instead, and `extension/src/oldchrome.ts` stands in for
`chrome.scripting`, `storage.session` and the promises. It fetches the page's scripts with a synchronous request before
the page's first script runs, so sites that look for Flash find it. Versions 95, 97, 102 and 111 pass all 18 checks.

**Firefox.** Each package holds one build of the player, which makes 6.9 MB instead of 11.2 MB for both.

### Firefox 115 to 127

Content scripts can only run in the page's world from Firefox 128 on. For older versions `legacy.ts` calls `window.eval`
in the page at document_start, or adds a `<script>` of the extension's where the page's policy forbids eval; Firefox
lets that through. The player's scripts come the same way from the bridge.

Other things that are missing there:

- `sender.origin` arrived in 126, so the bridge says when its page has none.
- Before 127, a new extension doesn't get "access your data for all websites" by itself. The options page asks for it
  after the installation.
- 115.15 refuses an extension whose manifest has `data_collection_permissions` (115.47 only warns).
  `AMO=1 scripts/extension.ts` adds that key, for addons.mozilla.org only.

If you keep a Firefox 115 for testing, turn its updates off (`DisableAppUpdate` in `distribution/policies.json`), or it
will be the latest version before long. Its automation sends no pointer events, so the menu's test uses xdotool.

**The visitor's Ruffle extension wins.** Our player (a site's own, the extension or the userscript) stands aside for it
(`page/ruffle-extension.ts`). Its content script runs at `document_start` but loads `ruffle.js` only after reading its
options, so we usually start first: the sign is the `ruffle_page` `load` message that the content script posts, or
`RufflePlayer.sources.extension` where that was earlier. Then our players stop, the page gets its own `<object>` and
`<embed>` back, and `RufflePlayer` is Ruffle's to set. Ruffle also registers `ruffle.js` to run at `document_start`, and
then it can hear the message before we do and register with our stand-in, which says it has started: that object is
handed back to it as not started. Our stand-in plug-in takes Ruffle's file name: Ruffle takes any other for real Flash
and leaves the page alone, and it adds its own only where there is none, so pages always find Flash. Players that a
page's script made with `createPlayer` stay. A site whose scripts look for `<reflashed-player>` finds none then. A
Ruffle that is turned off, or off for the page, sends no message.

## Ruffle's API

Many sites are written for Ruffle, so the extension offers the whole API of Ruffle 0.8 (`load` settles once the movie is
on its way, `metadata` has every field, and there are `traceObserver`, `onFSCommand`, `sources.extension` and so on).
Where a page uses Ruffle, our elements carry its names (`ruffle-player`, `ruffle-embed`, `ruffle-object`), and the
attributes are copied.

As in Ruffle, setting a new `src`, `data` or `movie` loads another movie, and an element taken out of the page stops.
`.spl` files, YouTube's `/v/` embeds, and Flash inside `<video>` and `<audio>` are left to the browser.

ooooooooo.ooo keeps its movies in archives and answers `window.fetch` itself. So if a page that uses Ruffle has replaced
`fetch`, movies are asked for through that, with a `Request`, as Ruffle does.

**Only on pages that use Ruffle.** Flash does some of this differently, or not at all. So these wait until the page has
asked for a player, or has set or read Ruffle's `config` (`page.usesRuffle` in `src/takeover/page/ruffle/config.ts`):
the page's own `fetch`, keys and focus from events that a script made (emulators' touch buttons send those), and names
that Ruffle's element has and the plug-in's hadn't, like `reload` or `suspended`. The element's names (`ruffle-embed`)
and `window.RufflePlayer` are always there, because a page may look for them before it uses anything.

**Pages with their own copy of the player** that have not asked for Ruffle get `<reflashed-player>`, as without the
extension: their scripts find the movie by that name, for instance to pass it a controller's keys. The sign is a
`<script>` whose address ends in `reflashed.js` (`replacementTag`), which copies that sites already have carry too. A
movie above that tag is replaced before the tag is read, and keeps Ruffle's name.

**Ruffle's own tests.** Its `web/packages/selfhosted/test` drives real pages with WebdriverIO. It runs against our
extension when its Chrome starts with `--load-extension`, and most of it passes. What doesn't is about Ruffle itself:
its context menu, its device fonts, its translations, a `#container` in its shadow root, and whether the page scrolls
too when a movie takes the wheel. It also expects a `trace()` of several lines in one piece. Flash Player splits it into
lines, so we do too.

What Ruffle's options do here is in [page-and-security.md](page-and-security.md#ruffles-options).

## Finding Flash on a page

**The markup** is judged by `src/element/page/flash-markup.ts`. Old pages nest an `<embed>` for Netscape in an
`<object>` for Internet Explorer. One of the two is replaced, and the outer one, which often has the id, passes the
plug-in's methods on.

**The ways to a movie** besides its id were made for `<object>` and `<embed>`: `document.embeds`, `document.name`,
`getElementsByTagName`. `src/element/page/lookups.ts` makes them find our element.

**Frames.** The extension runs in every frame. A site's own copy puts the script into those of the same site
(`src/element/page/frames.ts`). Three things went wrong there. A new frame has an empty page first, whose window the
frame's own page then takes over, so a mark on the window doesn't mean that the script is there. Chrome replaces that
empty page even in a frame without an address, and `document.write()` replaces it too; either one drops a script that is
still loading, with no event. And `document.write()` ends every MutationObserver of the page, so we begin to watch again
after one.

**Scripts that keep the element.** sonicrelvl.pages.dev looks its `<embed>` up once and then scales it to the screen
with a `transform`. We used to replace the element a few milliseconds after that, so the style went to one that was no
longer in the page, and the game was too large on phones. Now we replace it at once, and what a script still does to the
old one's style is copied (`followStyle`).

**Scripts that test for Flash.** 4399.com writes a movie of 10 by 10 pixels into the page and calls its ActionScript
function every 0.1 s. After six tries it puts a notice, "this browser has no Flash", in the game's place. The plug-in
answered at once. We waited for the rest of the page, up to a second, and then for the loading screen of another movie.
So now a movie too small to see starts as soon as it is there (`isTiny`), a movie takes its turn only after its loading
screen, and the extension compiles the player when the first Flash shows up, not when a movie starts. Our answer now
comes after 0.3 to 0.4 s, on a computer without a graphics card. The site also covers the game until `PercentLoaded()`
says 100, so it says that for a movie that waits for a click, as Ruffle's does.

## Pages that replace the browser's own functions

The player runs among the page's scripts, so it gets whatever they have put in place of the browser's functions. The
build gives all our scripts the browser's own `Map`, `Promise`, `URL` and so on (`src/common/natives.ts`), from an empty
frame if the page was faster. `localStorage`, `WebSocket` and `AudioContext` stay the page's, and so does `fetch` where
the page uses Ruffle, since pages replace those on purpose, to change the volume for instance.

- **Prototype.js 1.6 and MooTools** put a `reduce` without a function on arrays, an `Array.from` for one argument, an
  `Element` of their own, and a `toJSON` that makes `JSON.stringify` write arrays as text. The linter refuses what they
  break. `sum()` and `toJSON()` in `src/common/` stand in.
- **kongregate.com** has Prototype.js 1.7.3 around its games. Its `Array.from` ignores the second argument, so
  `Array.from({ length }, make)` gives a list of `undefined`, and the player's script failed. `listOf()`
  (`src/common/list-of.ts`) makes such lists now, and the linter refuses the other form. Prototype's `map`, `find`,
  `some`, `every`, `reverse` and `Object.values` do what we need.
- **flashlegacy.com** has a `Proxy` in place of `localStorage` to notice saves. It passes `Reflect.get` itself as the
  receiver, so reading `length` throws "Illegal invocation", while methods and `Object.keys` work. We only use those. If
  anything else goes wrong while files are restored, it is logged and the movie starts without them.

## The userscript

`userscript/` is the extension's page code with a different answering side. Managers give scripts a window of their own,
so the page part is called with the page's window as `window`, `self` and `globalThis`. Greasemonkey runs scripts in
another world, so there the code goes in as text. The player's files come from our site and not as `@resource`, because
Violentmonkey would copy those into every page.

**Managers we tested.** In Firefox, Violentmonkey 2.50 and Greasemonkey 4.14 pass everything except the page with a
strict policy, where nothing showed (we haven't looked into it, and the test is skipped). No manager was tried in
Chromium.

**Tampermonkey 5.5.1** asks before the first request to another site. "Always allow all domains" opens a `confirm()` of
its own, which WebDriver dismisses, and Tampermonkey then takes the request as refused, so the test presses "Always
allow". On the page with its own Ruffle it starts the script too late so often that 4 of 15 runs lost all six tries.
That test therefore fails now and then.

**A manager may start the script late.** Violentmonkey did once, on a busy machine, and Userscripts usually does. By
then the page's own Ruffle has put its elements in, and `RufflePlayer.invoked` comes too late. So the player turns
`ruffle-object` and `ruffle-embed` back into what they replaced (`page-content.ts`), and the movie starts again in ours.
Elements that Ruffle replaces later are taken back in the same way. A player that the page made with `createPlayer`
stays Ruffle's, because the page holds on to it. The extension doesn't have this problem, as its scripts run before any
of the page's.

**Don't add `@inject-into` to the header.** `auto` broke every test with Tampermonkey 5.5.1 in Firefox ("Permission
denied to access object"), and `page` breaks Userscripts. After any change of the header, run the tests with the real
managers (`TAMPERMONKEY`, `VIOLENTMONKEY`, `GREASEMONKEY`, each the path of its `.xpi` from addons.mozilla.org). The
stand-ins don't catch this.

### Userscripts for Safari

This is from reading its source; we have not tried it in Safari.

- `@inject-into page` takes away every GM function, and `auto` with grants means a content world. `userscript/world.ts`
  then enters the page with a `<script>`.
- It has no `unsafeWindow`, `GM_getValue` or `anonymous`, and calls `finalUrl` `responseURL`.
- Its requests are `XMLHttpRequest` without credentials, which by the Fetch standard sends no cookies to other sites.
- It asks its background page before running scripts, so it is late.

Its stand-in in the tests is a DevTools isolated world. An inline `<script>` added by a Chrome V3 content script would
be under the extension's policy instead of the page's, and Chromium no longer loads V2 extensions.

## Two or three of them at once

The extension, the userscript and a site's own copy of the player may all reach one page. The first takes it and the
others stand down (`isTaken` in `takeover/page/global.ts`): the site's own `reflashed.js` doesn't run where `Reflashed`
is already there, and a later extension or userscript doesn't touch a page that another has. Before this, the extension
threw "Cannot redefine property" where the userscript had run first.

The page's `window.Reflashed.config = {...}` is joined to the defaults, never put in their place. A page written for its
own copy does `window.Reflashed = window.Reflashed || {}` and then assigns the options, which used to wipe the defaults
here and leave every movie waiting for a click.

## Newgrounds games that need the Newgrounds Player

Games that Newgrounds doesn't run with Ruffle aren't in their page at all. On Windows the page links to
`newgroundsplayer:<id>` (seen on 571250) or `newgroundsplayer:<id>_<key>_1`, where the key is usually empty (430011).
Elsewhere it says that the game can't run on this device.

The Newgrounds Player (1.0.6, disassembled) is a window around Flash's ActiveX control. It asks
`https://www.newgrounds.com/portal/swf-player-meta/<id>`, with `_<key>` if there is one, and gets JSON with `swf`,
`width`, `height`, `title` and `flashVars`. [NGPlayerNET](https://github.com/InvoxiPlayGames/NGPlayerNET) reads it the
same way.

Our script asks for the same from the game's own page (`src/element/page/newgrounds.ts`), so no user agent has to
change. It puts an `<embed>` where the notice was, with `base` set to the movie's folder, since the Newgrounds Player
has no page. Only the extension and the userscript do this. A player on somebody's own site has no business doing it.

The answer for 430011, taken from a visitor's browser, has `width` and `height` as strings, `swf` on
`uploads.ungrounded.net` with a query, and no `flashVars`. We haven't run the game from here, because Newgrounds' bot
protection refuses our requests. The test uses a stand-in page and answer.

## A size that changes while the player loads

The stage gets its size when the player is made, but the element only hears of the player, and can resize it, once it
has started. If a style sheet arrives in between, the stage stayed at the old size. We saw this on the demo page with
the extension, which puts its player in before the sheet: the movie was 640 pixels wide in a box of 683, with black
beside it. So the element resizes once after the start if its size has changed (`player-element.ts`).

## Blue flashes on phones

Chrome on a phone flashes a blue box over whatever a tap lands on, if it looks clickable. The canvas has the movie's
pointer cursor, so the whole movie flashed. The element and the player's windows set
`-webkit-tap-highlight-color: transparent` on their hosts, and everything inside inherits it.

## The website

**Pages** are made of `site/layout.html` around each file of `site/pages` (`scripts/site-pages.ts`). There is no site
generator, so `npm run build:site` is the only step. The demo page plays a visitor's own file, and `site/embed.html` has
each kind of Flash markup.

**Downloads** are the extensions' zips, which `build:site` copies from `build/extension`. Build the extensions first.
`downloads/reflashed-selfhost.zip` (`scripts/site.ts`) is for people who want the player on a website of their own. It
leaves out the site's pages and movies, and of the brotli copies it only has the players', to stay under Cloudflare
Pages' limit of 25 MiB a file. Beside its folder is `reflashed-config.js`, with every option at its default, so that
replacing the folder for an update keeps a site's choices. The self-hosting page lists that file
(`site/reflashed-config.js`).

**Source maps** aren't published, because a map contains the sources. The site's scripts are minified. The extensions
and the userscript stay readable, as their stores ask.

**Compression and caching.** Scripts and fonts have `.br` copies (`reflashed.js` 14 KB instead of 45, a font 169 instead
of 411), and `serve.py` answers returning visitors with 304. Cloudflare Pages sends `max-age=0, must-revalidate` with
every file, which makes even a cached picture wait for the server. `site/_headers` gives pictures an hour. If a changed
picture has to be seen at once, give it a new name.

**The dark theme on the first paint** (`site/first-paint.ts`, `scripts/first-paint.ts`). When going from page to page,
visitors with the dark theme saw the light one for a moment, the switch slid over, and in Firefox the logo vanished
briefly. A script at the end of the page is too late to set the theme, so a small one in the head does it. It ticks the
switch from a `MutationObserver`. A script right after the switch was still visible for a frame in Chrome, which paints
before running it.

**A background that shifts between pages.** Where scroll bars take up room, as on Windows, pages that need one are 17
pixels narrower than pages that don't, and the `cover` background moves with them. Showing a scroll bar on every page
would fix it, but the maintainer doesn't want one. To see the effect in Firefox on Linux, set
`widget.gtk.overlay-scrollbars.enabled` to false.

**The demo's movie** (`site/assets/algorithmcrew.swf`) is an exception to the rule against committing third-party SWFs.
The maintainer decided on it and says they have the right to publish it. It isn't a precedent. The movie calls
`core.mochibot.com` when it plays. The demo's window takes its shape, and that of any other movie, from
`loadedmetadata`. Its height is limited by the browser window's (`vh`), which gets smaller as the page is zoomed in.
Without the least height in `site.css` the window kept its size while the page around it grew.
