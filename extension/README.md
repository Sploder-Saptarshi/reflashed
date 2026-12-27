# The browser extension

Plays Flash on web pages in Chrome, Edge and other Chromium browsers (95 or later) and in Firefox (115 or later), in
place of Flash Player and of Ruffle, whether Ruffle comes with the site or as another extension.

```bash
npm run build:extension            # build/extension/{chrome,firefox,chrome95,firefox115} and a zip of each; needs the released player
```

| Browser                   | Package      |
| ------------------------- | ------------ |
| Chrome, Edge 112 or later | `chrome`     |
| Chrome, Edge 95 to 111    | `chrome95`   |
| Firefox 121 or later      | `firefox`    |
| Firefox 115 to 120        | `firefox115` |

Each holds one build of the player (7 MB). `chrome95` and `firefox115` need the one without tail calls
(`bash native/build/no-tail-calls.sh $W`).

- **Chrome:** `chrome://extensions`, Developer mode, Load unpacked, `build/extension/chrome` or `chrome95`. `chrome95`
  has a version 2 manifest, which the Chrome Web Store no longer takes.
- **Firefox:** `about:debugging`, This Firefox, Load Temporary Add-on, `build/extension/firefox/manifest.json`. A
  permanent install needs Mozilla's signature.

The toolbar button switches the player off everywhere or on one site and opens a movie from the computer. The settings
page has sound, quality, stored data, camera, links and the socket proxy (`npm run socket-proxy` or websockify) for
multiplayer games and RTMP. The extension's pages are light or dark as the system is, until the switch in the settings'
header says otherwise.

## How it works

The scripts' entry points are in `src/` here; what the userscript and the site use too is in the repository's
`src/takeover/` and `src/options-page/`.

| Script (its source is in `src/`) | Runs in                              | Does                                                                                                       |
| -------------------------------- | ------------------------------------ | ---------------------------------------------------------------------------------------------------------- |
| `page.js`, `player/reflashed.js` | the page's world, before its scripts | the same player as on a site; `window.RufflePlayer` answers with Ruffle's API and keeps other copies quiet |
| `bridge.js`                      | the content script world             | gives `page.js` the player's files, compiles WebAssembly where the page's policy forbids it                |
| `oldchrome.js`                   | everywhere in `chrome95`             | the newer extension functions that the rest uses, from the older ones                                      |
| `background.js`                  | background                           | registers the scripts, sends `.swf` addresses to `player.html`, loads across sites                         |
| `policy.js`                      | background, `player.html`            | what a movie may load across sites                                                                         |
| `player.html`                    | the extension's page                 | a movie by its address or from a file                                                                      |

**Cross-site loads.** Flash needed no CORS headers, so the extension loads what the page cannot, by Flash's rules: media
from anywhere, other data only from a site the movie came from or whose `crossdomain.xml` allows it, never with the
visitor's cookies, and nothing on the local network. A movie opened in `player.html` gets the rights of its own site,
not the extension's.

**Strict pages.** Where a Content-Security-Policy forbids WebAssembly, Chrome lets the content script compile for the
page. Firefox does not let modules pass, so there the movie plays in a frame of `player.html`, without
ExternalInterface. Chrome 95 to 111 does the same.

**Newgrounds.** Its games that need the Newgrounds Player for Windows play on their own pages: press Play Game
([notes](../docs/notes/browsers-and-extension.md)). The userscript does the same.

Excluded sites are Ruffle's own list. Tests: `tests/extension`.
