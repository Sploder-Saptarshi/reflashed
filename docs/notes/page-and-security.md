# The page, security, files and network

How a movie talks to its page and to other movies, which address and rights it has, where its saves go, and how it loads
things.

## ExternalInterface

AIR for iOS leaves out the platform's side: `available` is false, and `CTPlayer::CallOut`, `EvalJS` and `AddCallback`
are empty. `platform/page/external_interface.c` supplies it.

CallOut and EvalJS go to the page (`src/player/host/`), which takes a dotted name or an expression, in Flash's XML
format. AddCallback defines `player.name(...)`. That calls `reflashed_ei_callin(xml)`, which reaches
`ExternalInterfaceGlobalData::CallIn` inside the player. `objectID` is the element's `name`, as with the plug-in, and
only without one its `id`.

**A callback that throws** used to unwind past our code with nothing to catch it, and the next call hung the page.
`do_callin` now holds avmplus's own TRY. The page gets the plug-in's `Error calling method on NPObject!`.

## The plug-in's JavaScript methods and HTML parameters

GetVariable, SetVariable, TGotoLabel and the rest go through `reflashed_page_call`. [API.md](../API.md) describes them.
We compared them with Adobe's plug-in, 32.0.0.465, in Pale Moon on Linux. It still plays movies from a site that its
`mms.cfg` allows (`EnableAllowList`, `AllowListUrlPattern`).

**Early calls.** The plug-in was there as soon as its element was, and pages call SetVariable in the next `<script>`.
The movie then has the variable in its first frame. Our player has to load first, so `flash-api.ts` keeps such calls.
Variables of the main timeline join the FlashVars; everything else runs once the movie has frames. An ActionScript 3
movie's variables don't join them, because it would see them in `loaderInfo.parameters`.

The HTML parameters (`platform/page/page_parameters.c`) scale, salign, bgcolor, menu, wmode, quality, base, play and
loop are set before the movie's first frame. The page's `bgcolor` beats the movie's (`DisplayList::SetBackgroundColor`).

**wmode=transparent.** Byte 4 of DisplayList makes the rasteriser leave out the background, but the framebuffer is still
cleared with the movie's colour unless the view's render mode is 5, a transparent window. `reflashed_view_mode` answers
5 to the rasteriser and to `clearFrameBuffer` only. Stage3D asks too and must not see it.

**Relative addresses** are resolved against the page, as the browser plug-in did, and `base` changes that. NetStream
stays relative to the movie. In AIR, slot 98 of the virtual table (ResolveURL) is the one iOS uses, and slot 100
(ResolveURL2) is the page's. This follows Adobe's documentation and Ruffle.

**FlashVars** (`platform/page/flash_vars.c`) are never cut. Adobe's documentation mentions 64 KB, but that is about what
browsers allow in attributes. The player's own code copies the string at any length. A variable that is also in the
movie's address (`movie.swf?a=1`) has the value from the FlashVars. The player reads the address itself; when we added
its variables to the FlashVars as well, the address won.

## LocalConnection

AIR for iOS has `flash.net.LocalConnection` only as an ActionScript stub, but links the C++ LocalConnectionObject.
`native/as3-api/patch_avmglue.py` makes the stub's 10 methods native again in a copy of AIR's ABC, and turns
`isSupported` on. `ir-patches.txt` points AIR at that copy and sends its one call of `fillInMethods` to
`reflashed_fillInMethods` (`platform/script/native_methods.c`), which adds the glue. Two details matter there: the
parser rejects native methods that have bodies, and the ABC has to keep the size AIR expects.

The manager in use, OsXLocalConnectionManager, keeps its "shared memory" (a block of 64,528 bytes) inside one process.
`local_connection.c` wraps its lock. The outermost lock copies the page's master block in, and the last unlock sends
back the bytes that changed. There is one master for each page. Tabs send each other changes over BroadcastChannel. A
new tab asks for the block, a tab that creates one announces it, and a block that arrives late is merged. The time of a
lock comes from the wall clock (`host_lc_ticks`, 1/60 s), so tabs agree on how old a message is.

## The movie's address and its sandbox

AIR thinks our movie is the app's own SWF, at `app:/<name>`. Left like that it runs in AIR's "application" sandbox,
where `Security.allowDomain` throws error #3207 (this stopped Sploder's Physics Puzzle Maker), and `loaderInfo.url` is
an `app:/` address, which fails every sitelock.

Every security context gets its address in `SecurityContextTable::GetContextForURLCore`. `platform/system/sandbox.c`
changes an `app:/` address there to the web address it stands for (`host_map_url`). The movie is then an ordinary SWF
from the web in every respect: the sandbox is "remote", with its own site and path, and relative addresses and policy
files go by the real address. The address may be of any length, such as one with a long query or a `data:` URL. One that
was left as `app:/` for lack of room would get the application sandbox.

The Settings panel's movie is the only one that stays at `app:/` (`appSandbox: true`), because its buttons ignore clicks
in the remote sandbox. Two older patches, which name the application sandbox "remote" and let `allowDomain` pass there,
now only matter for such content.

**Mapping `app:/` to the remote realm in `GetRealmForURL`** looks simpler, but don't do it. The realm also picks the
SecurityDecisionCallout, and SharedObjects would move to a different folder.

**After a redirect**, `loaderInfo.url` is the final address, for the main movie too, and HTTPStatusEvent says
`redirected=true`, as in Flash Player 32's projector. A main movie's SharedObjects therefore belong to the site it was
redirected to. What the page's `urlRewrites` do stays hidden from the movie (`src/common/final-address.ts`), unless
`showRewrites` is on, as it is for Ruffle's `urlRewriteRules`. Those also apply to links, and a query that they add
becomes the loaded movie's parameters.

**An address with `.` or `..` folders** (`com/../playlist.php`, as animyspace's music player asks) is given back
resolved, as the browser asked the server for it. The player takes the headers of an answer whose address still has
them, and then fails the load (`XML.onLoad(false)`). The plug-in only ever saw the browser's addresses.

**A file that the visitor opens** has the address `file:///<name>` and the sandbox `localTrusted`, as in Adobe's
projector. Some games, such as SonicSpindrift.swf, stop when they are neither on their own site nor a local file. The
extension still refuses such a movie the computer's files and the local network (`src/takeover/policy.ts`).

**Links and calls to the page** (`platform/page/navigation.c`) are allowed or refused by allowScriptAccess,
allowNetworking and the sites of page and movie, with errors #2051, #2060, #2137, #2146 and #2149.

The corpus movie `sec_sandbox` checks the sandbox and the addresses.

## SharedObjects

AIR runs Flash Player's own SharedObject code, so files have Flash's format and rules. We supply the address, the limit,
the request for more, and the place where files are kept.

**Folder.** `Documents/#SharedObjects/<random>/<host>/<swf path>/<name>.sol`, as in Flash Player, with `#localhost` for
localhost. `localPath` has to be a prefix of the SWF's path, and "/" shares a site's saves. Secure SharedObjects are
only for movies from https. Bad names, foreign paths and secure ones on http throw #2134.

**Store.** `src/player/host/` keeps everything under `#SharedObjects` in localStorage for the page's whole origin
(`reflashed:so:<path>`), so that movies of one site can share saves. The app's other files belong to one movie
(`reflashed:<swf url>:<path>`). Changed files are written once a frame and read back before the first frame, since a
movie may read a SharedObject in frame 1.

**Limit.** AIR's `GetDiskUsageLimit` always said "no limit" (-2). `platform/system/shared_object_limits.c` replaces it
with the visitor's setting for the movie's host, 100 KB by default as in Flash Player.

**Asking for more.** AIR's `UpdateClient` returns 0 if the data doesn't fit, because Flash Player's step of asking was
removed. It now returns -1, which code still in AIR turns into "pending". The page is asked through
`host_storage_request`, and the answer (`reflashed_storage_answer`) calls Flash Player's own DiskUsageCallback, which
flushes and sends `SharedObject.Flush.Success` or `SharedObject.Flush.Failed`.

The question itself is the Settings panel's movie in Mode 1 ("Allow <host> to store information on your computer?").
Allow calls `pop_changeKlimit(-2)`, meaning "what was asked for", and Deny only answers "ok". So an "ok" after a limit
of -2 is Allow. The host's limit then goes to the first level that holds the request. If `settings.swf` is missing, an
HTML dialog asks. Test pages answer at once (`&storage=allow`, otherwise deny).

The corpus movie `so_rules` checks the rules above.

**Differences that remain.** Limits and saves are kept by page origin in localStorage, where Flash Player has them for
the whole computer (the limits under `macromedia.com/support/flashplayer/sys/`). "Never ask again" in the Local Storage
tab isn't tied to the request.

## Starting, stopping and replacing a movie

**Stopping.** `player.stop()` ends an instance for good. It removes the input listeners, closes the AudioContext, so
that queued sound stops at once, and drops the WebGL context, so that a page that loads many movies stays under the
browser's limit. The element's `destroy()` also closes an open Settings panel. If a player fails to start, the same
clean-up runs, as nothing else would do it.

**When something overtakes a load.** While a movie loads or starts, the page may call `destroy()` or `load()`, set a new
`src`, or take the element away. The counter `_turn` (`src/element/lifecycle.ts`, which also lists the states) goes up
each time, and every step after an `await` gives up if it has changed. An engine that was already starting is stopped as
soon as it arrives, and a wait for a click ends too, or it would start the old movie from the new one's screen. The
promise that was overtaken resolves without a movie. It doesn't reject, because the page asked for what overtook it.

**A request that the movie closes** (`URLLoader.close`, seeking in a stream, stopping the player) is cancelled only once
its answer has begun. Before that, the page can't know whether the server has received it, and movies do send a score
and close at once. So we don't use an AbortController.

## Loading from other sites

AIR adds `x-flash-version` and its own `User-Agent` to requests. The first makes the browser ask the other site for
permission beforehand (a CORS preflight), which servers that merely send `Access-Control-Allow-Origin: *` don't answer.
Such files never loaded. The page now leaves the User-Agent to the browser and sends `x-flash-version` to its own site
only. With that, missing, empty and broken pictures, movies, sounds and texts on another site give the same events and
status codes as in Adobe's player, in the same order.

Signed Flex libraries (`.swz`) load with their digest and signature check (`platform/system/signed_libraries.c`).

**If you serve the player yourself:** browsers only accept `Content-Encoding: br` over https or from localhost. For
other addresses `site/serve.py` unpacks the `.br` file, if Python has the brotli module.

## Hidden movies

sploder.net's physics creator keeps a transparent 1x1 movie outside the visible page, which paints textures for its
HTML5 test. With `autoplay: 'auto'` it waited for a click that nobody could make. A movie that can't be clicked (under
16 pixels, transparent, `pointer-events: none`, or left of or above the page) now starts at once. Its sound still waits
for a gesture.

The creator has a bug of its own, which Adobe's player shows too. After "Test Flash", `BackgroundEffect.skip` is 2, and
a still effect such as stars in the background dialog is only drawn every second time.

## The size a page gives the movie

Newgrounds adds the player, calls `load()`, and only then sets width and height. We used to write a placeholder size on
the element, and then the movie's own size over the page's, so Super Mario 63 came out tiny. Our size is a `:host` rule
now, which anything the page says beats, at any time. With Newgrounds' own loader page, ActionScript 2 movies that set
`noScale`, `exactFit` or `align` look as they do in Ruffle.

## Ruffle's options

These options of Ruffle 0.8 work: `forceScale`, `letterbox`, `frameRate`, `playerVersion`, `maxExecutionDuration`,
`scrollingBehavior`, `gamepadButtonMapping`, `urlRewriteRules`, `fontSources`, `defaultFonts`,
`backgroundExecutionMode`, `fullScreenAspectRatio`, defaults in `loadedConfig`, and keys that a page makes itself
(on-screen buttons). Our own player has options for the same things ([API.md](../API.md)). `forceScale` has no
equivalent in Flash, where Super Mario 63 on Newgrounds would be just as small.

These mean nothing here: `preferredRenderer`, `deviceFontRenderer`, `logLevel`, `publicPath`,
`warnOnUnsupportedContent`, `unmuteOverlay`, `compatibilityRules` and `playerRuntime`.

`window.RufflePlayer` only exists with the extension or the userscript. A site that hosts Reflashed itself uses the API
in [API.md](../API.md).

## File dialogs

iOS has none, so FileReference's browse, load, save, download and upload use the browser's
(`platform/page/file_dialogs.c`, `fileDialog` in `src/player/`). AIR's file threads run once the visitor has answered.
Until then the file input is kept in a set. It isn't in the page, and if the browser collects it, its dialog goes too
and the movie never hears back. That happened about once in 60 dialogs.

## Full screen

`platform/page/full_screen.c` handles `allowFullScreen` and `allowFullScreenInteractive`, `fullScreenSourceRect` and
Escape. It needs a click or key within the time Flash allows.

With `fullScreenSourceRect` (YouTube's players) Flash Player draws the rect at its own size and the display scales it,
so the View takes the mouse in the rect's pixels. AIR draws it scaled, but still takes the mouse that way, so buttons
reacted only where they would be unscaled; `full_screen.c` undoes the scale and the centring first. Clipboard writes and
pop-ups have the same rule. fscommand goes to the page (`onFSCommand`, `<name>_DoFSCommand`, `<id>_DoFSCommand`).

The display scales that picture smoothly: both projectors give exact bilinear steps (0, 64, 191, 255 at twice the size).
So the movie's controls look soft in full screen, not blocky. AIR's canvas took the nearest pixel; it now smooths, and
its texture has the stage's own size, so that nothing past its edges is sampled (`ir-patches.txt`).

## Sockets

Socket, SecureSocket, XMLSocket and RTMP(S) go through a WebSocket proxy (`scripts/socket-proxy.ts` or websockify). The
proxy does the TLS and passes on the result of its certificate check. Policy files are asked for on port 843 and on the
socket's own port, as in Flash. There is one exception: Ruffle never asks for them, so the servers in a page's
`RufflePlayer.config.socketProxy` may have none. Waddle Forever's login server hangs up on the question, and the game
waited for ever. For those servers `sockets.ts` answers it itself, with a policy that allows everything. RTMPT, and
RTMPS over HTTPS, use fetch and need CORS.

AIR's RTMP code waits in blocking loops, which are coroutines here (`ThreadCoro.cpp`). iOS first asks
SCNetworkReachability, and ours always answers "reachable".
