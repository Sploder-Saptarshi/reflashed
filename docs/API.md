# Putting the player on a page

One tag replaces every Flash `<object>` and `<embed>` on the page, also those added later by scripts such as SWFObject:

```html
<script src="https://example.com/flash/flashwasm.js"></script>
```

It does nothing where a real Flash Player is installed. The files next to the script (`js/`, `assets/`) come from the site
zip that `tools/make_site.sh` makes; `publicPath` says where they are if they live elsewhere. Another site's page needs CORS
headers on them.

## Configuration

Three places, the later ones winning:

```html
<script>
  window.FlashWasm = { config: { storage: 'allow', socketProxy: 'wss://example.com/proxy' } };   // 1. the whole page, before the script
</script>
<script src="flash/flashwasm.js"></script>

<flash-wasm-player socket-proxy="wss://example.com/proxy" autoplay="on"></flash-wasm-player>      <!-- 2. an attribute -->

<script>
  const p = FlashWasm.createPlayer({ autoplay: 'on', flashVars: { level: 3 } });                   // 3. one player
  document.body.append(p);
  p.load('game.swf', { config: { volume: 0.5 } });
</script>
```

| Option | Default | Meaning |
|---|---|---|
| `polyfills` | `true` | replace `<object>`/`<embed>`; `false` leaves only `<flash-wasm-player>` |
| `spoofPlugin` | `true` | tell detection scripts that Flash 32 is installed |
| `favorFlash` | `true` | leave the page alone where the browser really has Flash Player |
| `publicPath` | the script's folder | where `js/` and `assets/` are |
| `preloadRuntime` | `true` | fetch the menu's style sheet at once |
| `autoplay` | `'auto'` | `'on'`, `'off'` (a play button), `'auto'` (at once if the browser lets sound play, or if nobody could click the movie: tiny, transparent or outside the page) |
| `showLoading` | `true` | the progress bar |
| `volume` | `1` | 0 to 1; also `player.volume` |
| `contextMenu` | `true` | Flash's right-click menu |
| `storage` | `'ask'` | SharedObjects: `'ask'` as Flash Player does above 100 KB, `'allow'` without asking, `'deny'`, a number of bytes, or a function `({ url, need, used }) => true/false` (or a promise of it; sizes in bytes) in place of Flash's question |
| `store` | `'local'` | where SharedObjects are kept: `'local'`, `'session'`, `'none'`, or an object with localStorage's methods |
| `camera` | `'ask'` | camera and microphone: `'ask'` with Flash Player's question, `'allow'` without it, `'deny'`, or a function `({ url }) => true/false` (or a promise of it) in its place. The browser always asks its own question as well, and has devices only for `https:` pages and localhost; a frame needs `allow="camera; microphone"` |
| `openUrl` | `'allow'` | links a movie opens: `'allow'`, `'confirm'`, `'deny'`, or a function `(url, target, post)` |
| `socketProxy` | none | WebSocket proxy for Socket, XMLSocket and RTMP: `tools/socketproxy.js` or websockify |
| `workers` | `true` | ActionScript Workers (Chrome and Edge 137, Firefox 153 and later) |
| `urlRewrites` | none | `[['http://old.example/', '/files/'], [/\?v=\d+/, '']]` (the first that matches) or a function `(url) => url` |
| `fetch` | none | a function like the browser's `fetch(url, init)` that makes the movie's requests (own headers, a cache, ...) |
| `upgradeToHttps` | `true` | on an https page load `http:` addresses over https |
| `scriptStuck` | `'ask'` | an ActionScript 1 or 2 script that runs for 15 seconds: `'ask'` with Flash Player's question, `'stop'`, `'continue'`, or a function `({ url }) => true` to stop it. (ActionScript 3 gets error #1502, as in Flash) |
| `baseUrl` | the page | what relative addresses in a movie are relative to; see below |
| `fonts` | built in | `{ 'Font name': 'address of a TrueType file' }`, for device text |
| `hwVideo` | `true` | the browser's H.264 decoder where it has one |
| `jit` | `true` | compile ActionScript 3; `false`: interpret it |
| `trace` | `false` | send `trace()` output to `flashwasm-trace` events |
| `verbose` | `false` | log to the browser's console |

The HTML parameters of the plug-in are options too, for pages that do not give them in the markup: `flashVars` (text or an
object), `scale`, `salign`, `bgcolor`, `menu`, `wmode`, `quality`, `base`, `play`, `loop`, `allowScriptAccess`,
`allowNetworking`, `allowFullScreen`, `allowFullScreenInteractive`. They mean what they meant to the plug-in:

- `allowScriptAccess` is `sameDomain` when absent: a movie from another domain needs `always` to call the page.
- Full screen needs `allowFullScreen="true"` and a click or key press in the movie.
- `wmode="transparent"` shows the page through the empty parts of the movie; `opaque`, `direct` and `gpu` are the same here.
- Relative addresses in a movie are relative to the *page*, as they were in browsers. `base="."` makes them relative to the
  movie; FLV files for NetStream are relative to the movie anyway.

An option never widens what the visitor has narrowed: storage set to "None" and a camera set to "Deny" in the Settings panel stay so.

## The player element

`<flash-wasm-player>` takes `load(address, { config, params })` or `load({ bytes, name, url })`.

| | |
|---|---|
| `load()`, `play()`, `pause()`, `resume()`, `destroy()` | `load` and `play` return promises |
| `volume`, `readyState`, `isPlaying`, `metadata`, `callbacks` | `readyState`: 0 idle, 1 loading, 2 waiting for a click, 3 starting, 4 running, -1 error |
| `callExternal(name, ...args)` | what the movie registered with `ExternalInterface.addCallback`; `player.name(...args)` works as well |
| events | `loadedmetadata`, `ready`, `playing`, `pause`, `volumechange`, `flashwasm-state`, `flashwasm-callback`, `flashwasm-trace`, `flashwasm-resize` |

`FlashWasm.players` lists the page's players, `FlashWasm.newest()` is the latest one.

## The plug-in's own methods

An `<object>` or `<embed>` keeps its `id` and `name`, and has the methods of the Flash plug-in once the movie runs:

`GetVariable`, `SetVariable`, `GotoFrame`, `IsPlaying`, `LoadMovie`, `Pan`, `PercentLoaded`, `Play`, `Rewind`, `SetZoomRect`,
`StopPlay`, `TotalFrames`, `Zoom`, `TCallFrame`, `TCallLabel`, `TCurrentFrame`, `TCurrentLabel`, `TGetProperty`,
`TGetPropertyAsNumber`, `TGotoFrame`, `TGotoLabel`, `TPlay`, `TSetProperty`, `TStopPlay`

`GetVariable` and `SetVariable` reach ActionScript 1 and 2 variables, as in Flash; use ExternalInterface for ActionScript 3.
`fscommand` calls `<id>_DoFSCommand(command, args)`.
