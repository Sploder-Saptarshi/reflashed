# Putting the player on a page

One tag replaces every Flash `<object>` and `<embed>` on the page, also those added later by scripts such as SWFObject:

```html
<script src="https://example.com/flash/reflashed.js"></script>
```

Without hosting anything, take it from the project's site, as one takes Ruffle from unpkg:

```html
<script src="https://reflashed.pages.dev/reflashed.js"></script>
```

The player takes its own files from where the script came from. It does nothing where a real Flash Player is installed.
The files next to the script (`js/`, `assets/`) come from the site zip that `npm run build:site` makes; `publicPath`
says where they are if they live elsewhere. A page of another site needs CORS headers on them
(`Access-Control-Allow-Origin: *`, which `serve.py` and Cloudflare Pages send).

## Configuration

Three places, the later ones winning:

```html
<script>
  window.Reflashed = { config: { storage: 'allow', socketProxy: 'wss://example.com/proxy' } }; // 1. the whole page, before the script
</script>
<script src="flash/reflashed.js"></script>

<reflashed-player socket-proxy="wss://example.com/proxy" autoplay="on"></reflashed-player>
<!-- 2. an attribute -->

<script>
  const p = Reflashed.createPlayer({ autoplay: 'on', flashVars: { level: 3 } }); // 3. one player
  document.body.append(p);
  p.load('game.swf', { config: { volume: 0.5 } });
</script>
```

| Option                     | Default             | Meaning                                                                                                                                                                                                                                                                                                                     |
| -------------------------- | ------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `polyfills`                | `true`              | replace `<object>`/`<embed>`; `false` leaves only `<reflashed-player>`                                                                                                                                                                                                                                                      |
| `spoofPlugin`              | `true`              | tell detection scripts that Flash 32 is installed                                                                                                                                                                                                                                                                           |
| `favorFlash`               | `true`              | leave the page alone where the browser really has Flash Player                                                                                                                                                                                                                                                              |
| `publicPath`               | the script's folder | where `js/` and `assets/` are                                                                                                                                                                                                                                                                                               |
| `autoplay`                 | `'auto'`            | `'on'`, `'off'` (a play button), `'auto'` (at once if the browser lets sound play, or if nobody could click the movie: tiny, transparent or outside the page)                                                                                                                                                               |
| `showLoading`              | `true`              | the loading screen; with `false` nothing shows until the movie's first frame, only the page behind; errors and the play button still show (Ruffle's `splashScreen: false`, which the extension takes for this). To draw your own, use the `reflashed-progress` event                                                        |
| `volume`                   | `1`                 | 0 to 1; also `player.volume`                                                                                                                                                                                                                                                                                                |
| `contextMenu`              | `true`              | Flash's right-click menu                                                                                                                                                                                                                                                                                                    |
| `globalSettings`           | built in            | a function to run for **Global Settings...** in place of the player's own window (see [Global Settings](#global-settings))                                                                                                                                                                                                  |
| `storage`                  | `'ask'`             | SharedObjects: `'ask'` as Flash Player does above 100 KB, `'allow'` without asking, `'deny'`, a number of bytes, or a function `({ url, need, used }) => true/false` (or a promise of it; sizes in bytes) in place of Flash's question                                                                                      |
| `store`                    | `'local'`           | where SharedObjects are kept: `'local'`, `'session'`, `'none'`, or an object with localStorage's methods                                                                                                                                                                                                                    |
| `camera`                   | `'ask'`             | camera and microphone: `'ask'` with Flash Player's question, `'allow'` without it, `'deny'`, or a function `({ url }) => true/false` (or a promise of it) in its place. The browser always asks its own question as well, and has devices only for `https:` pages and localhost; a frame needs `allow="camera; microphone"` |
| `openUrl`                  | `'allow'`           | links a movie opens: `'allow'`, `'confirm'`, `'deny'`, or a function `(url, target, post)`                                                                                                                                                                                                                                  |
| `socketProxy`              | none                | WebSocket proxy for Socket, XMLSocket and RTMP: `npm run socket-proxy` ([HOWTO](HOWTO.md#video-sockets-rtmp)) or websockify                                                                                                                                                                                                 |
| `workers`                  | `true`              | ActionScript Workers (Chrome and Edge 137, Firefox 153 and later)                                                                                                                                                                                                                                                           |
| `urlRewrites`              | none                | `[['http://old.example/', '/files/'], [/\?v=\d+/, '']]` (the first that matches) or a function `(url) => url`                                                                                                                                                                                                               |
| `fetch`                    | none                | a function like the browser's `fetch(url, init)` that makes the movie's requests (own headers, a cache, ...)                                                                                                                                                                                                                |
| `upgradeToHttps`           | `true`              | on an https page load `http:` addresses over https                                                                                                                                                                                                                                                                          |
| `scriptStuck`              | `'ask'`             | an ActionScript 1 or 2 script that runs for 15 seconds: `'ask'` with Flash Player's question, `'stop'`, `'continue'`, or a function `({ url }) => true` to stop it. (ActionScript 3 gets error #1502, as in Flash)                                                                                                          |
| `forceScale`, `forceAlign` | `false`             | keep `scale` (or `salign`) as the page gives it: the movie's own `Stage.scaleMode` (or `Stage.align`) has no effect. Ruffle's options; Flash had none like them                                                                                                                                                             |
| `letterbox`                | `'off'`             | `'on'`: black bars over what lies outside the movie's stage (Flash shows it) while the movie is scaled with `showAll` and centred                                                                                                                                                                                           |
| `frameRate`                | the movie's         | frames a second, whatever the movie says                                                                                                                                                                                                                                                                                    |
| `playerVersion`            | `32`                | the version number a movie sees (`Capabilities.version`, `$version`)                                                                                                                                                                                                                                                        |
| `scriptSeconds`            | `15`                | how long a script may run before Flash's question (ActionScript 1 and 2) or error #1502 (ActionScript 3)                                                                                                                                                                                                                    |
| `wheel`                    | the movie's         | `'page'`: the wheel also scrolls the page                                                                                                                                                                                                                                                                                   |
| `gamepad`                  | none                | a pad's buttons as keys: `{ south: 32, 'dpad-left': 37 }` (Ruffle's button names, Flash's key codes)                                                                                                                                                                                                                        |
| `windowColor`              | Windows 7's blue    | the glass of the About window and the player's other Windows 7 windows, as `'#rrggbb'`                                                                                                                                                                                                                                      |
| `baseUrl`                  | the page            | what relative addresses in a movie are relative to; see below                                                                                                                                                                                                                                                               |
| `fonts`                    | built in            | `{ 'Font name': 'address of a TrueType file' }`, for device text; also `_sans`, `_serif` and `_typewriter`                                                                                                                                                                                                                  |
| `hwVideo`                  | `true`              | the browser's H.264 decoder where it has one                                                                                                                                                                                                                                                                                |
| `jit`                      | `true`              | compile ActionScript 3; `false`: interpret it                                                                                                                                                                                                                                                                               |
| `trace`                    | `false`             | send `trace()` output to `reflashed-trace` events                                                                                                                                                                                                                                                                           |
| `verbose`                  | `false`             | log to the browser's console                                                                                                                                                                                                                                                                                                |

The HTML parameters of the plug-in are options too, for pages that do not give them in the markup: `flashVars` (text or
an object), `scale`, `salign`, `bgcolor`, `menu`, `wmode`, `quality`, `base`, `play`, `loop`, `allowScriptAccess`,
`allowNetworking`, `allowFullScreen`, `allowFullScreenInteractive`. They mean what they meant to the plug-in:

- `allowScriptAccess` is `sameDomain` when absent: a movie from another domain needs `always` to call the page.
- Full screen needs `allowFullScreen="true"` and a click or key press in the movie.
- `wmode="transparent"` shows the page through the empty parts of the movie; `opaque`, `direct` and `gpu` are the same
  here.
- Relative addresses in a movie are relative to the _page_, as they were in browsers. `base="."` makes them relative to
  the movie; FLV files for NetStream are relative to the movie anyway.

An option never widens what the visitor has narrowed: storage set to "None" and a camera set to "Deny" in the Settings
panel stay so.

## The player element

`<reflashed-player>` takes `load(address, { config, params })` or `load({ bytes, name, url })`.

|                                                              |                                                                                                                                                                                                                                                                                    |
| ------------------------------------------------------------ | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `load()`, `play()`, `pause()`, `resume()`, `destroy()`       | `load` and `play` return promises                                                                                                                                                                                                                                                  |
| `volume`, `readyState`, `isPlaying`, `metadata`, `callbacks` | `readyState`: 0 idle, 1 loading, 2 waiting for a click, 3 starting, 4 running, -1 error                                                                                                                                                                                            |
| `callExternal(name, ...args)`                                | what the movie registered with `ExternalInterface.addCallback`; `player.name(...args)` works as well                                                                                                                                                                               |
| events                                                       | `loadedmetadata`, `ready`, `playing`, `pause`, `volumechange`, `reflashed-state`, `reflashed-progress` (`detail`: `fraction` 0 to 1, `message`, `loaded` and `total` bytes of the present download, 0 when not known), `reflashed-callback`, `reflashed-trace`, `reflashed-resize` |

`Reflashed.players` lists the players that are in the page, `Reflashed.newest()` is the one last put there. A player
taken out of the page leaves the list and comes back when it is put in again.

`destroy()`, another movie and taking the player out while it runs or starts end what is under way: a `load` or `play`
promise then resolves without the movie running.

## The plug-in's own methods

An `<object>` or `<embed>` keeps its `id` and `name`, and has the methods of the Flash plug-in once the movie runs:

`GetVariable`, `SetVariable`, `GotoFrame`, `IsPlaying`, `LoadMovie`, `Pan`, `PercentLoaded`, `Play`, `Rewind`,
`SetZoomRect`, `StopPlay`, `TotalFrames`, `Zoom`, `TCallFrame`, `TCallLabel`, `TCurrentFrame`, `TCurrentLabel`,
`TGetProperty`, `TGetPropertyAsNumber`, `TGotoFrame`, `TGotoLabel`, `TPlay`, `TSetProperty`, `TStopPlay`

`GetVariable` and `SetVariable` reach ActionScript 1 and 2 variables, as in Flash; use ExternalInterface for
ActionScript 3. A call before the movie is there is lost, as with the plug-in: wait until `PercentLoaded()` is 100.
`fscommand` calls `<id>_DoFSCommand(command, args)`.

## Global Settings

Adobe's Global Settings was a page of its web site, which is gone. **Global Settings...** in the menu,
`Security.showSettings("settingsManager")` and the "?" of the Settings panel now open:

- **with the browser extension**: the extension's settings page, which holds for every site;
- **with the userscript**: the same page on the player's site, `settings.html`, also for every site;
- **on a site that brings the player itself**: a window over the movie, for all movies of that site (a page cannot keep
  settings for other sites). It has how movies start, the loading screen, volume, quality and hardware video; storage,
  camera and microphone, links and the socket proxy; the window colour; and the sites whose movies stored data, with
  their size, camera answer and a Delete button.

What the visitor chooses there comes before the page's own configuration, from the next load of the page. The one
exception is the window colour: a site that sets `windowColor` keeps it, unless the visitor chooses to use their own
there too. What they choose is kept in `localStorage` under `reflashed.settings:<origin>`. To use a settings page of
your own, set `globalSettings: () => { ... }`.
