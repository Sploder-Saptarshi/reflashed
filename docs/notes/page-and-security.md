# The page, security, files and network

ExternalInterface, LocalConnection, HTML parameters, sandboxes, SharedObjects, loading, sockets.

## ExternalInterface, LocalConnection, FlashVars

**ExternalInterface** (`platform/page/external_interface.c`, `ir-patches.txt` renames): AIR iOS compiles the platform
side out (`available()` false, CTPlayer::CallOut/EvalJS/AddCallback empty). Ours: CallOut/EvalJS go to the page
(src/player/host/: dotted name or expression, Flash's XML invoke format), AddCallback defines `player.name(...)`, which
calls `reflashed_ei_callin(xml)` -> ExternalInterfaceGlobalData::CallIn inside the player (reflashed_key_event mode 4
enters the player). objectID from the canvas id / `objectId` option. eitest 14/14.

**LocalConnection.** AIR iOS ships flash.net.LocalConnection as an AS3 stub (empty methods, isSupported false) but links
the C++ LocalConnectionObject. `native/as3-api/patch_avmglue.py` (player.sh, from AIR's PlayerAvmCore) writes a copy of
avmglue's ABC with LC's 10 methods native (bodies removed; the parser rejects native methods with bodies; same size,
zero padded) and isSupported's pushfalse -> pushtrue; `ir-patches.txt` points avmglue_abc_data at the copy and sends the
one fillInMethods call to `reflashed_fillInMethods` (`platform/script/native_methods.c`), which adds thunks
(GprMethodProc: argv[0] this, typed args unboxed, rest args as (argv+n, argc-n), void -> undefinedAtom 4). The manager
in use is OsXLocalConnectionManager (OSXLocalConnection, linked whole for its Obj-C): in-process "shared memory",
64528-byte block at manager+36, lock time at +40, LcdLock/LcdUnlock return the depth. Between players:
local_connection.c wraps LcdLock/LcdUnlock (`ir-patches.txt` renames): outermost lock pulls the page's master copy into
the block, last unlock pushes the bytes that changed (diff against what was pulled). Master is per page (in the page);
tabs exchange diffs over BroadcastChannel, a new tab asks for the block (`hello`) and a tab that creates one announces
it (`full`); a block arriving late is merged (the receiving tab's own changes since its first block stay). Lock time
comes from the wall clock (host_lc_ticks, 1/60 s) so tabs agree on message age. Results: one player both roles got=1
status=status; recv tab + send tab got=1 (green), sender status; sender alone status=error (as native). **FlashVars**:
CTStageView sets "" ; CTPlayer::GetFlashVarsString (what ScriptPlayer::PushDataBuf asks for the root movie) is renamed
and `platform/page/flash_vars.c` returns the page's (`?flashvars=` in air.html, `flashVars` option, string or object).
They are not cut at any length. Adobe's documentation speaks of 64 KB, "all browsers support string sizes up to", which
is about the browsers' attributes: the player's own code copies the string (NsSetFlashVars, CreateStr) and
DecodeQueryString makes its buffers as long as it is.

## The "remote" sandbox and the movie's address

creator5_b15.swf (Sploder's Physics Puzzle Maker) stopped with `uncaught SecurityError: Error #3207` at
`Security.allowDomain`. AIR packages our movie as the app's own SWF (app:/<name>), so it ran in AIR's "application"
realm, where SystemSecurityGlue's allowDomain / allowInsecureDomain throw #3207 (the only two throw sites of 3207 in the
runtime) and Security.sandboxType reads "application".

- First try: `SecurityContextTable::GetRealmForURL` mapped app:/ (UrlResolution kind 5) to realm 0, "remote". It worked,
  but the realm also picks the SecurityDecisionCallout (GetDomainForURL: realm 5 ->
  ApplicationFileSecurityDecisionCallout, 1-3 LocalFile, 4 ApolloRuntime, 0 none), and with none SharedObjects moved
  from `Library/Application Support/com.example.Local Store/#SharedObjects/` to
  `Documents/#SharedObjects/<random>/app:/<swf>/`: every existing save would have vanished. Dropped.
- Kept: the realm stays "application" inside the runtime (storage, LocalConnection names, load permissions as before);
  what the movie sees is the remote sandbox. `ir-patches.txt`: SecurityDomain::GetRealmName's switch table names realm 5
  "remote" (SecurityContext module), and the two realm-5 tests in SystemSecurityGlue compare with -1, so allowDomain /
  allowInsecureDomain return normally. Realm names: 0 remote, 1 localWithFile, 2 localWithNetwork, 3 localTrusted, 5
  application.
- `loaderInfo.url` / `loaderURL` said app:/<name>; sitelocks compare them with their sites. platform/system/sandbox.c
  wraps AIR's two getters (renamed by `ir-patches.txt`, LoaderInfoGlue) and turns app:/ into the web address
  (src/player/host/ `host_map_url`: the page's SWF URL for the main movie, other files relative to it). Relative loads
  still resolve against app:/ inside the runtime and go through the VFS (fetchSync next to the SWF), as before. The
  address has room for any length (a long query, a data: URL): an address left as app:/ would give a web movie the
  "application" sandbox.
- creator5: no error; served as www.sploder.com (Chromium `--host-resolver-rules`) its sitelock passes and the editor
  opens. From another host it shows its own "Sitelock activated." screen, as Flash Player would.
- New corpus test `sec_sandbox` (sandboxType "remote", allowDomain / allowInsecureDomain / loadPolicyFile don't throw,
  loaderInfo.url is http). SharedObject path unchanged (sharedobj with `&verbose=1`).
- After a redirect, `loaderInfo.url` of a movie or a picture is the final address, for the main movie too, and
  HTTPStatusEvent says `redirected=true` (Flash Player 32's projector, `redirect.swf`). So a main movie's SharedObjects
  belong to the site it was redirected to. Before 2026-12-27 the address asked for was given wherever the player's
  element was used. What the page's `urlRewrites` do stays hidden (`src/common/final-address.ts`).
- no-tail-calls.sh also retargets the modules `ir-patches.txt` / `weak-symbols.txt` name when those lists changed.
- site/serve.py: browsers offer `Content-Encoding: br` only over https or to localhost, so a plain-http host name got
  HTTP 406 for the player; serve.py now unpacks the .br itself when Python has the brotli module.

## SharedObjects

AIR runs Flash Player's own SharedObject code (sharedobject module: ResolvePersistentStore, UpdateClient,
DiskUsageCallback, the .sol writer); what differed was the movie's address, the storage limit and the request.

- **Address.** Every security context gets its URL in `SecurityContextTable::GetContextForURLCore`;
  platform/system/sandbox.c (`ir-patches.txt` rename) changes an app:/ URL in place to the web address it stands for
  (`host_map_url`). The movie is then a web page's SWF in every respect: realm "remote" (no SecurityDecisionCallout),
  its site and path, relative URLs and policy files against the real address, loaderInfo.url from the context. The
  earlier patches (realm 5 named "remote", allowDomain's realm-5 test) now only matter for content that stays app:/: the
  Settings movie, which src/settings/ starts with `appSandbox: true` (in the remote realm its buttons ignore clicks: its
  nativeVisibleCheck wants the player-UI context). Ordinary AS2 mouse input works in the remote realm (tested).
- **Folder.** Flash Player's layout from the real URL: `Documents/#SharedObjects/<random>/<host>/<swf path>/<name>.sol`
  (`#localhost` for localhost, as Flash Player's code does), `localPath` a prefix of the SWF's path ("/" shares a site's
  saves), secure SharedObjects only for https SWFs, bad names / foreign paths / secure on http throw #2134.
  src/player/host/ keeps everything under `#SharedObjects` for the whole page origin (`reflashed:so:<path>`), so movies
  of one site share saves through localPath; the app's other files stay per movie (`reflashed:<swf url>:<path>`).
- **Limit.** AIR's `SettingsManager::GetDiskUsageLimit` (privacyui) always said -2 (no limit).
  platform/system/shared_object_limits.c replaces it (`weak-symbols.txt`): the page's Local Storage setting for the
  movie's host, 100 KB by default (Flash Player's), -2 for unlimited (`host_storage_limit` ->
  `FlashSettings.limitBytes(url)`, per host now). The host store layer no longer enforces a limit of its own.
- **Pending.** AIR's `UpdateClient` returns 0 when the data does not fit (Flash Player's request step was taken out).
  `ir-patches.txt`: that case returns -1 (DispatchProc then answers "pending", already in AIR's code), and
  `reflashed_so_need` records the bytes needed and free. shared_object_limits.c gives the SharedObject a request id
  (offset 168, the field `SharedObjectList::DiskUsageCallback` matches) and asks the page (`host_storage_request`); the
  answer (`reflashed_storage_answer`) calls Flash Player's DiskUsageCallback, which flushes and sends netStatus
  `SharedObject.Flush.Success` (status) or `SharedObject.Flush.Failed` (error). - **The request.** src/settings/
  `requestStorage` plays the Settings movie with inputState.Mode 1 (its pop_storage frame: "Allow <host> to store
  information on your computer?"). Allow calls `pop_changeKlimit(-2)` ("what was asked for") and Deny only answers 'ok',
  so 'ok' with klimit -2 is Allow; the movie runs without remembered settings for a request (`store: null`). Allow sets
  the host's limit to the first level that holds the request. Without settings.swf an HTML dialog asks. Test pages
  (air.html `?test`) answer at once (`&storage=allow`, otherwise deny).
- **.sol format** unchanged from Flash Player's writer: `00 BF <len> 'TCSO' 00 04 00 00 00 00 <name> 00 00 00 03` then
  AMF3 entries (checked byte by byte on a small save).
- site/index.html passes `?swf=` movies with their URL (`load({ bytes, name, url })`), so they get their real folder;
  dropped files keep the page's address.
- New corpus test `so_rules` (flushed, localPath "/", #2134 cases, pending + Flush.Failed).

Still differs: the Settings panel keeps the limits in the page's localStorage per page origin and host, not in Flash
Player's `#SharedObjects/<random>/macromedia.com/support/flashplayer/sys/` files; saves are per browser origin
(localStorage), where Flash Player's are per computer; "Never ask again" in the Local Storage tab is not tied to the
request.

## Loading another SWF

**Loading another SWF.** site/index.html refused a second pick ("reload the page"). Now a pick (or drop) destroys the
running element and makes a new one; a movie replaced while it loads is destroyed when its load returns, and the file
input is cleared so the same file can be picked again. player.stop() now ends the instance for good: input listeners,
the host's AudioContext (closed, so queued sound stops at once; host.close()) and the WebGL context (WEBGL_lose_context,
so a page that loads many movies stays under the browser's live-context limit); the element's destroy() also removes an
open Settings panel. Checked: five picks in a row (dojo, rainbow, hover, st3dtri60 twice) and three picks 400 ms apart:
one player each time, the last one running.

**A request that is closed** (URLLoader.close, a stream's seek, the player's stop) has its download cancelled, but only
once the answer has begun; until then the fetch goes on and the answer is left unread. The page cannot tell whether the
server has the request yet, and movies send a score and close. So no AbortController. The same release as stop()'s runs
when a player fails to start: nothing else would ever close its host or drop its WebGL context.

**The element's turns.** A load or a start can be overtaken at any of its steps: destroy(), a new `src`, another load()
or the element leaving the page. One counter (`_turn` in element/lifecycle.ts, which also lists the states) goes up for
each of these, and every step after an `await` gives up if it has moved on, so that no movie comes to life behind the
page's back. An engine that was already starting is stopped as soon as it arrives. A wait for a click is ended too, or
its listener would start the old load from the screen of the new one. The overtaken promise resolves without a movie
rather than rejecting: the page asked for what overtook it.

## File dialogs

**File dialogs** (platform/page/file_dialogs.c, file_system.c). iOS has none. FileReference's browse, load, save,
download and upload use the page's: `fileDialog` in src/player/ opens a file input or saves a download, and AIR's file
threads run once it answers. The input is kept in a set until then: it is not in the page, and a browser that collects
it drops its dialog with it, so the movie never hears back (seen about once in 60 dialogs).

## Loading, full screen, sockets

**Loading.** .sol files are read before the first frame (a movie may read a SharedObject in frame 1). Signed Flex
libraries (.swz) load with their digest and signature check (platform/system/signed_libraries.c).

**Full screen** (platform/page/full_screen.c). `allowfullscreen`/`allowfullscreeninteractive`, a user's click or key
within Flash's time, fullScreenSourceRect, Escape. fscommand goes to the page (`onFSCommand`, `<id>_DoFSCommand`). The
user-action rule holds for clipboard writes and pop-ups as well.

**Sockets** (platform/system/sockets.h, src/player/host/). Socket, SecureSocket, XMLSocket and RTMP(S) go through a
WebSocket proxy (`scripts/socket-proxy.ts` or websockify); TLS is the proxy's work, its certificate result is passed on.
Policy files are asked for on port 843 and the socket's own port as in Flash. RTMPT and RTMPS over HTTPS use fetch and
need CORS. AIR's RTMP code waits in blocking loops: they are coroutines (ThreadCoro.cpp). iOS asks SCNetworkReachability
first; that answers "reachable".

## HTML parameters and the plug-in's JavaScript methods

**HTML parameters** (platform/page/page_parameters.c): scale, salign, bgcolor, menu, wmode, quality, base, play and loop
are set before the movie's first frame. A page's bgcolor has a higher priority than the movie's
(DisplayList::SetBackgroundColor).

- wmode=transparent: DisplayList byte 4 makes the rasterizer leave the background out, but the GL framebuffer is still
  cleared with the movie's colour unless the view's render mode is 5 (a transparent window). `reflashed_view_mode`
  answers 5 to the rasterizer and to clearFrameBuffer only: Stage3D asks as well and must not see it.
- Relative addresses are resolved against the page, as the browser plug-in did, not the movie; `base` changes that.
  NetStream stays relative to the movie. The iOS code resolves through vtable slot 98 (ResolveURL); slot 100
  (ResolveURL2) is the page's. This follows the documented behaviour and Ruffle's; no browser with the plug-in was at
  hand to compare.

**The plug-in's JavaScript methods** (GetVariable, SetVariable, TGotoLabel, ...) go through `reflashed_page_call`.
Volume was never connected: it is a master gain now. docs/API.md describes the configuration. The engine runs for some
frames before it has a main movie, and a call then does nothing. PercentLoaded said 100 already in that time, so a page
that waited for it, as pages did for the plug-in, could still lose its call (a LoadMovie test that failed now and then
was this).

## Cross-site loads; hidden helper movies

**Cross-site loads**: AIR adds `x-flash-version` and its own `User-Agent`. To another site the first makes the browser
ask before the request (a CORS preflight), which servers that merely send `Access-Control-Allow-Origin: *` do not
answer, so such files never loaded. src/player/host/ leaves the User-Agent to the browser and sends `x-flash-version` to
the page's own site only. With that, missing, empty and broken pictures, movies, sounds and texts on another site give
the events and status codes of Adobe's player, in the same order.

**Hidden helper movies**: sploder.net's physics creator keeps a 1x1 transparent movie outside the page that paints
textures for the HTML5 test through ExternalInterface. With `autoplay: 'auto'` it waited for a click nobody could make.
A movie that cannot be clicked (under 16 pixels, transparent, `pointer-events: none`, left of or above the page) starts
at once now; its sound still waits for a gesture. The creator's own bug, the same in Adobe's player: after "Test Flash"
`BackgroundEffect.skip` is 2 and a still effect (stars) in the background dialog is drawn only every second time.

## Movies from the computer; Ruffle's options; the page's size

- **"Open a file"**: SonicSpindrift.swf asks where it runs and stops when it is neither its site nor a local file. It
  had the page's address; now `file:///<name>` and the sandbox `localTrusted`, as in Adobe's projector
  (platform/system/sandbox.c). The extension still refuses such a movie files of the computer and the local network
  (`src/takeover/policy.ts`).
- **A tiny movie on Newgrounds** (Super Mario 63): its page asks Ruffle for `forceScale`, which we dropped, so the
  movie's own `noScale` held. Flash has no such parameter: Adobe's plug-in would show it just as small.
- **The other half of it: the page's size.** Newgrounds adds the player, calls `load()` and sets width and height after
  that. We had written a placeholder size on the element and, when the header came, the movie's own size over the
  page's. Our size is a `:host` rule now, which anything the page says beats, at any time (test `latesize`). With
  Newgrounds' own loader page, AS2 movies that set `noScale`, `exactFit` or `align` look as in Ruffle.
- **Ruffle's other options**, from its 0.8 sources: `letterbox`, `frameRate`, `playerVersion`, `maxExecutionDuration`,
  `scrollingBehavior`, `gamepadButtonMapping`, `urlRewriteRules` with exact addresses, `fontSources`, `defaultFonts`,
  `backgroundExecutionMode`, `fullScreenAspectRatio`, defaults in `loadedConfig`, and keys that a page makes itself
  (on-screen buttons). The new ones are options of our own player too (docs/API.md). Without a meaning here:
  `preferredRenderer`, `deviceFontRenderer`, `logLevel`, `publicPath`, `warnOnUnsupportedContent`, `unmuteOverlay`,
  `compatibilityRules`, `playerRuntime`. `window.RufflePlayer` is the extension's: a site that hosts Reflashed itself
  uses docs/API.md.
