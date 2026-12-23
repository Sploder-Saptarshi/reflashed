# The browser extension

Plays Flash on web pages in Chrome, Edge and other Chromium browsers (112 or later) and in Firefox (115 or later), in place of Flash Player and
of Ruffle, whether Ruffle comes with the site or as another extension.

```bash
bash tools/make_extension.sh          # build/extension/{chrome,firefox} and a zip of each; needs the released player
```

- **Chrome:** `chrome://extensions`, Developer mode, Load unpacked, `build/extension/chrome`.
- **Firefox:** `about:debugging`, This Firefox, Load Temporary Add-on, `build/extension/firefox/manifest.json`. A permanent install needs Mozilla's signature.

The toolbar button switches the player off everywhere or on one site and opens a movie from the computer. The settings page has sound,
quality, stored data, camera, links and the socket proxy (`tools/socketproxy.js` or websockify) for multiplayer games and RTMP.

## How it works

| File | Runs in | Does |
| --- | --- | --- |
| `page.js`, `player/reflashed.js` | the page's world, before its scripts | the same player as on a site; `window.RufflePlayer` answers with Ruffle's API and keeps other copies quiet |
| `bridge.js` | the content script world | gives `page.js` the player's files, compiles WebAssembly where the page's policy forbids it |
| `background.js` | background | registers the scripts, sends `.swf` addresses to `player.html`, loads across sites |
| `policy.js` | background, `player.html` | what a movie may load across sites |
| `player.html` | the extension's page | a movie by its address or from a file |

**Cross-site loads.** Flash needed no CORS headers, so the extension loads what the page cannot, by Flash's rules: media from anywhere, other
data only from a site the movie came from or whose `crossdomain.xml` allows it, never with the visitor's cookies, and nothing on the
local network. A movie opened in `player.html` gets the rights of its own site, not the extension's.

**Strict pages.** Where a Content-Security-Policy forbids WebAssembly, Chrome lets the content script compile for the page. Firefox does not
let modules pass, so there the movie plays in a frame of `player.html`, without ExternalInterface.

Excluded sites are Ruffle's own list. Tests: `tools/tests/extension`.
