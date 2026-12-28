# The browser extension

The extension plays Flash on the pages you visit. It works in Chrome, Edge and other Chromium browsers from version 95,
and in Firefox from version 115. On pages that come with Ruffle, or if you have the Ruffle extension, Reflashed plays
the movies instead.

## Installing

Take the package for your browser from the [downloads page](https://reflashed.pages.dev/downloads), or build it (below).

| Browser                   | Package      |
| ------------------------- | ------------ |
| Chrome, Edge 112 or later | `chrome`     |
| Chrome, Edge 95 to 111    | `chrome95`   |
| Firefox 121 or later      | `firefox`    |
| Firefox 115 to 120        | `firefox115` |

**In Chrome or Edge**, unzip it, open `chrome://extensions`, turn on Developer mode, choose Load unpacked and pick the
folder.

**In Firefox**, open `about:debugging`, choose This Firefox, then Load Temporary Add-on, and pick the zip. Firefox
forgets it when it closes, because only extensions signed by Mozilla can be installed for good.

## Using it

The toolbar button turns the player off, for one site or for all of them, and opens a movie from your computer. The
settings page has sound, quality, stored data, the camera, links, and the proxy that multiplayer games and RTMP need
(`npm run socket-proxy`, or websockify).

A few sites are left alone from the start. The list is Ruffle's.

Some Newgrounds games can only be played there with the Newgrounds Player for Windows. With the extension they play on
their own page: press Play Game. The userscript does this too.

## Building

```bash
npm run build:extension
```

This makes a folder and a zip for each of the four packages in `build/extension`. It needs the native player
([docs/HOWTO.md](../docs/HOWTO.md)), and for `chrome95` and `firefox115` also the build without tail calls
(`bash native/build/no-tail-calls.sh $W`). Each package holds one build of the player, about 7 MB.

`chrome95` has a version 2 manifest, because those browsers can't run WebAssembly in a version 3 extension. The Chrome
Web Store no longer accepts such extensions.

## How it works

The entry points are in `src/` here. Code shared with the userscript and the site is in the repository's `src/takeover/`
and `src/options-page/`.

| Script                           | Runs in                                                  | What it does                                                                                                            |
| -------------------------------- | -------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------- |
| `page.js`, `player/reflashed.js` | the page, before the page's own scripts                  | The same player as on a website. Also answers to `window.RufflePlayer`, which keeps the page's own copy of Ruffle quiet |
| `bridge.js`                      | the content script world                                 | Gives `page.js` the player's files, and compiles WebAssembly where the page isn't allowed to                            |
| `background.js`                  | the background                                           | Registers the scripts, opens `.swf` addresses in `player.html`, loads files from other sites                            |
| `player.html`                    | a page of the extension                                  | Plays a movie from an address or a file                                                                                 |
| `legacy.js`                      | content script, Firefox before 128 and Chrome before 112 | Gets the scripts into the page where the browser can't do it for us                                                     |
| `oldchrome.js`                   | everywhere in `chrome95`                                 | Makes up for extension functions that Chrome didn't have yet                                                            |

### Loading from other sites

The Flash plug-in didn't need CORS headers, and old movies count on that. The extension therefore loads files that the
page itself couldn't, following Flash's rules (`src/takeover/policy.ts`):

- Pictures, sound, video and other movies may come from anywhere.
- Other data may only come from the movie's own site, or from one whose `crossdomain.xml` allows it.
- Your cookies are never sent along.
- Nothing on your local network can be reached.

A movie opened in `player.html` has the rights of the site it came from, not those of the extension.

In the `chrome` package `player.html` paints with several processors, which helps large windows. Movies inside web pages,
and the Firefox packages, paint with one.

### Pages that forbid WebAssembly

A page's Content-Security-Policy can forbid compiling WebAssembly. In Chrome the content script does it for the page.
Firefox won't pass the compiled module on, so there the movie plays in a frame of `player.html` instead. It works, but
it can't talk to the page through ExternalInterface. Chrome 95 to 111 use a frame as well.

## Tests

They are in `tests/extension` and run in Chromium and Firefox: `npm test -- extension`.
