# Putting the player on a page

- [Adding it](#adding-it)
- [Setting options](#setting-options)
- [The options](#the-options)
- [Parameters from the HTML](#parameters-from-the-html)
- [Controlling a movie from JavaScript](#controlling-a-movie-from-javascript)
- [The plug-in's own methods](#the-plug-ins-own-methods)
- [Global Settings](#global-settings)

## Adding it

One script tag is enough:

```html
<script src="https://reflashed.pages.dev/reflashed.js"></script>
```

It replaces every Flash `<object>` and `<embed>` on the page, including any that a script such as SWFObject adds later.
If the visitor's browser still has the real Flash Player, Reflashed stays out of the way. Frames of your own site get
the script too, with the same options. A page in a frame that should be left alone says so with
`<html data-reflashed-optout>`.

To host it yourself, unzip [reflashed-selfhost.zip](https://reflashed.pages.dev/downloads/reflashed-selfhost.zip) on
your server (or build the site with `npm run build:site`) and point the tag at its `reflashed.js`. The zip's
`reflashed-config.js` lists every option at its default, for a page to load before that tag
([reflashed.pages.dev/selfhost](https://reflashed.pages.dev/selfhost) says the same for website owners):

```html
<script src="/flash/reflashed.js"></script>
```

The script loads the rest of the player from the `js/` and `assets/` folders beside it. If you keep those somewhere
else, say where with the `publicPath` option. If they are on a different domain from the page, that server has to send
`Access-Control-Allow-Origin: *`.

The movie and the files it loads go through the browser's `fetch()`, so files on other domains need CORS headers too.
[HOWTO.md](HOWTO.md#notes-for-site-owners) has the details, and the two headers that let the player
[use several processors](HOWTO.md#using-several-processors).

## Setting options

There are three places to set an option. If the same one is set in several, the player's own configuration wins over the
attribute, and the attribute over the page's configuration.

For the whole page, before the script tag:

```html
<script>
  window.Reflashed = { config: { storage: 'allow', socketProxy: 'wss://example.com/proxy' } };
</script>
<script src="/flash/reflashed.js"></script>
```

For one player in the HTML, as an attribute. `socketProxy` is written `socket-proxy`, and so on:

```html
<reflashed-player socket-proxy="wss://example.com/proxy" autoplay="on"></reflashed-player>
```

For one player made by a script:

```html
<script>
  const player = Reflashed.createPlayer({ autoplay: 'on', flashVars: { level: 3 } });
  document.body.append(player);
  player.load('game.swf', { config: { volume: 0.5 } });
</script>
```

Visitors can choose some of these for themselves (see [Global Settings](#global-settings)), and their choice wins over
yours. An option can't undo a visitor's refusal, either: if they turned storage or the camera off in the Settings panel,
it stays off whatever the page says.

## The options

### Taking over the page

| Option        | Default             |                                                                                                 |
| ------------- | ------------------- | ----------------------------------------------------------------------------------------------- |
| `polyfills`   | `true`              | Replace the page's `<object>` and `<embed>` tags. With `false`, only `<reflashed-player>` works |
| `spoofPlugin` | `true`              | Make scripts that look for Flash find version 32                                                |
| `favorFlash`  | `true`              | Do nothing if the browser has the real Flash Player                                             |
| `publicPath`  | the script's folder | Where the `js/` and `assets/` folders are                                                       |

### Starting and appearance

| Option           | Default          |                                                                            |
| ---------------- | ---------------- | -------------------------------------------------------------------------- |
| `autoplay`       | `'auto'`         | `'on'`, `'off'` (show a play button) or `'auto'`, explained below          |
| `showLoading`    | `true`           | Show the loading screen                                                    |
| `volume`         | `1`              | From 0 to 1                                                                |
| `contextMenu`    | `true`           | Show Flash's menu on a right-click                                         |
| `letterbox`      | `'off'`          | `'on'` covers whatever lies outside the movie's stage with black bars      |
| `forceScale`     | `false`          | Keep the page's `scale`, even if the movie sets `Stage.scaleMode`          |
| `forceAlign`     | `false`          | Keep the page's `salign`, even if the movie sets `Stage.align`             |
| `frameRate`      | the movie's      | Frames per second                                                          |
| `windowColor`    | Windows 7's blue | Colour of the About window and the other Windows 7 windows, as `'#rrggbb'` |
| `fonts`          | built in         | Fonts for device text: `{ 'Font name': 'address of a TrueType file' }`     |
| `globalSettings` | built in         | A function to call when the visitor picks **Global Settings...**           |

With `autoplay: 'auto'`, a movie starts at once if the browser will let it play sound, and otherwise waits for a click.
Movies that nobody could click also start at once: ones that are tiny, transparent, or placed outside the page.

With `showLoading: false`, the page shows through until the movie draws its first frame. Errors and the play button
still appear. If you'd rather draw a loading screen of your own, turn ours off and listen for `reflashed-progress`.

`letterbox` applies while the movie is centred and scaled with `showAll`. Flash itself shows what is outside the stage.

`fonts` also accepts the names `_sans`, `_serif` and `_typewriter`.

### What a movie may do

| Option        | Default   |                                                                                         |
| ------------- | --------- | --------------------------------------------------------------------------------------- |
| `storage`     | `'ask'`   | Saving SharedObjects: `'ask'`, `'allow'`, `'deny'`, a number of bytes, or a function    |
| `store`       | `'local'` | Where they are kept: `'local'`, `'session'`, `'none'`, or an object like `localStorage` |
| `camera`      | `'ask'`   | Camera and microphone: `'ask'`, `'allow'`, `'deny'`, or a function                      |
| `openUrl`     | `'allow'` | Opening links: `'allow'`, `'confirm'`, `'deny'`, or a function `(url, target, post)`    |
| `scriptStuck` | `'ask'`   | A script that won't finish: `'ask'`, `'stop'`, `'continue'`, or a function              |

`storage: 'ask'` does what Flash Player does: a site gets 100 KB, and the visitor is asked when a movie wants more. To
decide yourself, pass a function `({ url, need, used }) => true` (or `false`). The sizes are in bytes, and it may return
a promise.

`camera: 'ask'` shows Flash Player's question. A function `({ url }) => true` replaces it, and may also return a
promise. Whatever you set, the browser asks its own question as well. Browsers only offer cameras and microphones on
`https:` pages and localhost, and a page inside a frame needs `allow="camera; microphone"` on that frame.

`scriptStuck` is about ActionScript 1 and 2 scripts that have been running for 15 seconds. `'ask'` shows Flash Player's
"running slowly" question, and a function `({ url }) => true` stops the script. In ActionScript 3 the script gets error
#1502, as it does in Flash.

### Network

| Option           | Default  |                                                                                           |
| ---------------- | -------- | ----------------------------------------------------------------------------------------- |
| `baseUrl`        | the page | What a movie's relative addresses are relative to                                         |
| `urlRewrites`    | none     | Replacements for the addresses a movie asks for                                           |
| `showRewrites`   | `false`  | The movie sees the replaced addresses, and the links it opens are replaced too            |
| `upgradeToHttps` | `true`   | On an `https:` page, load `http:` addresses over https                                    |
| `fetch`          | none     | A function like the browser's `fetch(url, init)`, to add headers or a cache, for instance |
| `socketProxy`    | none     | Address of a WebSocket proxy for sockets and RTMP                                         |

`urlRewrites` is either a list, of which the first match is used, or a function that returns the new address:

```js
const urlRewrites = [
  ['http://old.example/', '/files/'],
  [/\?v=\d+/, ''],
];
```

For `socketProxy` you can run the one in this repository ([`npm run socket-proxy`](HOWTO.md#video-sockets-rtmp)) or
websockify.

### Player behaviour

| Option          | Default     |                                                                                        |
| --------------- | ----------- | -------------------------------------------------------------------------------------- |
| `playerVersion` | `32`        | The version a movie sees in `Capabilities.version` and `$version`                      |
| `scriptSeconds` | none        | End an ActionScript 1 or 2 script after this long, unasked                             |
| `workers`       | `true`      | ActionScript Workers, in browsers that can run them (Chrome and Edge 137, Firefox 153) |
| `hwVideo`       | `true`      | Use the browser's hardware decoder for H.264 if it has one                             |
| `jit`           | `true`      | Compile ActionScript 3. With `false` it is interpreted, which is much slower           |
| `wheel`         | the movie's | `'page'` makes the mouse wheel scroll the page as well                                 |
| `gamepad`       | none        | Gamepad buttons as keys: `{ south: 32, 'dpad-left': 37 }`                              |
| `trace`         | `false`     | Send `trace()` output to `reflashed-trace` events                                      |
| `verbose`       | `false`     | Log to the browser's console                                                           |

`gamepad` uses Ruffle's names for the buttons and Flash's key codes.

## Parameters from the HTML

The plug-in's HTML parameters are read from the page's markup and mean what they always did. You can also set them as
options, for players you make in a script: `flashVars` (a string or an object), `scale`, `salign`, `bgcolor`, `menu`,
`wmode`, `quality`, `base`, `play`, `loop`, `allowScriptAccess`, `allowNetworking`, `allowFullScreen` and
`allowFullScreenInteractive`.

A few that tend to surprise people:

- `allowScriptAccess` defaults to `sameDomain`. A movie from another domain needs `always` before it can call the page.
- Full screen needs `allowFullScreen="true"`, and a click or key press in the movie.
- `wmode="transparent"` lets the page show through the empty parts of the movie. `opaque`, `direct` and `gpu` all look
  the same here.
- Relative addresses in a movie are relative to the _page_, not to the movie. That is how the plug-in worked. `base="."`
  makes them relative to the movie. FLV files played through NetStream always are.

## Controlling a movie from JavaScript

`<reflashed-player>` is an ordinary element. Give it a movie by address, or as bytes you already have:

```js
await player.load('game.swf', { config: { volume: 0.5 }, params: { flashVars: 'level=3' } });
await player.load({ bytes, name: 'game.swf', url: 'https://example.com/game.swf' });
```

| Method                        |                                                                                                                      |
| ----------------------------- | -------------------------------------------------------------------------------------------------------------------- |
| `load(movie, options)`        | Load and start a movie. Returns a promise                                                                            |
| `play()`                      | Start it, as a click on the play button does. Returns a promise                                                      |
| `pause()`, `resume()`         | Halt the movie and let it go on                                                                                      |
| `destroy()`                   | Stop the movie and free its memory                                                                                   |
| `callExternal(name, ...args)` | Call a function that the movie registered with `ExternalInterface.addCallback`. `player.name(...args)` does the same |

If you call `destroy()`, load another movie, or take the player out of the page while a movie is still starting, that
start is abandoned. Its promise resolves without the movie running; it doesn't reject.

| Property     |                                                                                    |
| ------------ | ---------------------------------------------------------------------------------- |
| `volume`     | From 0 to 1                                                                        |
| `isPlaying`  | Whether the movie is running                                                       |
| `readyState` | 0 idle, 1 loading, 2 waiting for a click, 3 starting, 4 running, -1 after an error |
| `metadata`   | From the movie's header: size, SWF version, frame rate and so on                   |
| `callbacks`  | Names the movie registered with `ExternalInterface.addCallback`                    |

| Event                              |                                                     |
| ---------------------------------- | --------------------------------------------------- |
| `loadedmetadata`                   | The movie's size is known                           |
| `ready`                            | The movie is running                                |
| `playing`, `pause`, `volumechange` | As for a `<video>`                                  |
| `reflashed-progress`               | Loading has moved on                                |
| `reflashed-state`                  | The player changed its state (`state`, `message`)   |
| `reflashed-resize`                 | The player changed its size                         |
| `reflashed-callback`               | The movie registered a callback                     |
| `reflashed-trace`                  | A line of `trace()` output, with the `trace` option |

The `detail` of `reflashed-progress` has `fraction` (0 to 1), a `message`, and the `loaded` and `total` bytes of the
current download, which are 0 while unknown.

`Reflashed.players` lists the players that are in the page, and `Reflashed.newest()` returns the one added last. A
player you remove from the page leaves the list, and returns to it if you put it back.

## The plug-in's own methods

A page written for the Flash plug-in can keep calling it. The replaced `<object>` or `<embed>` keeps its `id` and
`name`, and scripts find it as they did the plug-in's: by its id, as `document.name` or `window.name`, in
`document.embeds` and with `getElementsByTagName('embed')`. It has the plug-in's methods:

`GetVariable`, `SetVariable`, `Back`, `CallFunction`, `CurrentFrame`, `Forward`, `GotoFrame`, `IsPlaying`, `LoadMovie`,
`Pan`, `PercentLoaded`, `Play`, `Rewind`, `SetZoomRect`, `StopPlay`, `TotalFrames`, `Zoom`, `TCallFrame`, `TCallLabel`,
`TCurrentFrame`, `TCurrentLabel`, `TGetProperty`, `TGetPropertyAsNumber`, `TGotoFrame`, `TGotoLabel`, `TPlay`,
`TSetProperty`, `TStopPlay`

As in Flash, `GetVariable` and `SetVariable` only reach ActionScript 1 and 2 variables. Use ExternalInterface for
ActionScript 3.

You can call them as soon as the element is on the page. `SetVariable` then sets the variable before the movie's first
frame, and the other calls wait until the movie is there. Methods that return something about the movie have nothing to
say until then: `TotalFrames()` is 0, and so is `PercentLoaded()`, except that it says 100 for a movie that has loaded
and waits for a click.

When the movie calls `fscommand`, the page's function `<name>_DoFSCommand(command, args)` is called, or
`<id>_DoFSCommand` if there is none.

## Global Settings

Flash Player's Global Settings used to be a page on Adobe's site, which is gone. Reflashed has its own, behind **Global
Settings...** in the right-click menu, `Security.showSettings("settingsManager")` and the "?" of the Settings panel.
What opens depends on how the visitor got the player:

- With the extension, it is the extension's settings page. Those settings apply to every site.
- With the userscript, it is the same page on the player's site (`settings.html`), and also applies to every site.
- On a site that includes the player itself, it is a window over the movie. A page can't keep settings for other sites,
  so these apply to that site only.

The window covers how movies start, the loading screen, volume, quality, hardware video, storage, camera and microphone,
links, the socket proxy and the window colour. It also lists the sites whose movies have stored data, and can delete it.

The visitor's choices take effect the next time the page loads, and win over the page's configuration. There is one
exception. If a site sets `windowColor`, its colour is used unless the visitor has said that theirs should apply
everywhere.

The choices are kept in `localStorage`, under `reflashed.settings:<origin>`. To open a settings page of your own, set
`globalSettings` to a function that does so.
