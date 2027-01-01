<img src="extension/icons/reflashed.svg" alt="" width="96">

# Reflashed

Reflashed plays Flash movies and games in a current browser, without a plug-in. You can use it for the sites you visit
or put it on your own.

Under the hood it is Adobe's own player. The runtime from the last AIR SDK that Adobe released itself, version 32, is
translated to WebAssembly, and ActionScript 1 and 2 are carried over from Flash Player 35. Old movies therefore behave
the way they did in Flash Player, right down to the bugs they came to depend on.

There is a demo at [reflashed.pages.dev](https://reflashed.pages.dev/).

## Using it

**To play Flash on sites you visit**, install the browser extension from the
[downloads page](https://reflashed.pages.dev/downloads), which has the steps for Chrome, Edge and Firefox. If you can't
install extensions, or you use Safari, there is a [userscript](userscript/README.md) that does nearly the same.

**To play Flash on your own site**, add one line to the page:

```html
<script src="https://reflashed.pages.dev/reflashed.js"></script>
```

It finds the Flash `<object>` and `<embed>` tags on the page and plays them in place. You can also host the files
yourself; [docs/API.md](docs/API.md) covers that, the options, and how to control a movie from JavaScript.

**To play a file from your computer**, open it on the [demo page](https://reflashed.pages.dev/demo) or from the
extension's toolbar button.

### Browsers

|              | Script and userscript | Extension |
| ------------ | --------------------- | --------- |
| Chrome, Edge | 95                    | 95        |
| Firefox      | 100                   | 115       |
| Safari       | 16.4                  | none      |

These are the oldest versions that work. Anything older is missing WebAssembly features the player can't do without.

## What works and what doesn't

ActionScript 1, 2 and 3 run, as do Stage3D, video, sound, camera and microphone, saved games (SharedObjects) and most of
the rest of the API. These don't, or only partly:

- DRM-protected video doesn't play.
- Sockets and RTMP need a small proxy server, because a web page can't open TCP connections. One is included
  (`npm run socket-proxy`).
- ActionScript Workers need Chrome 137 or Firefox 153. In other browsers movies are told that Workers aren't supported.
- Publishing H.264 video needs a browser with `VideoEncoder`. Elsewhere the older Sorenson codec is sent.

## Building it

You need Ubuntu 24.04 and about 7 GB of free disk space:

```bash
bash native/build/all.sh
```

This installs the tools it needs, downloads the AIR SDK from Adobe and Flash Player 35 from archive.org, and builds
everything. On four cores that takes 10 to 20 minutes. The result is `build/reflashed-site.zip`: unzip it, run
`python3 serve.py` inside, and open http://localhost:8080.

Adobe's SDK and Flash Player are not in this repository. The build fetches them on your machine.

To work on Reflashed, read [docs/HOWTO.md](docs/HOWTO.md) next. It says what to rebuild after which change, how to run
the tests and how to debug a movie.

## Finding your way around

| Folder        |                                                                                                    |
| ------------- | -------------------------------------------------------------------------------------------------- |
| `src/`        | The browser side, in TypeScript: the `<reflashed-player>` element, WebGL, input, menus and windows |
| `native/`     | The player itself, in C, C++ and Objective-C ([native/README.md](native/README.md))                |
| `extension/`  | The browser extension ([extension/README.md](extension/README.md))                                 |
| `userscript/` | The userscript ([userscript/README.md](userscript/README.md))                                      |
| `site/`       | reflashed.pages.dev                                                                                |
| `scripts/`    | Build scripts for everything except `native/`, and the socket proxy                                |
| `tests/`      | The tests and the movies they play                                                                 |
| `docs/`       | The documentation                                                                                  |

## Documentation

- [Putting the player on a page](docs/API.md): options, methods and events
- [Building, testing and debugging](docs/HOWTO.md)
- [How it works](docs/ARCHITECTURE.md)
- [Notes](docs/notes/README.md): what we learned about Flash along the way, and the reasons behind odd-looking code

## License

Reflashed's code and artwork are under the [Mozilla Public License 2.0](LICENSE). Third-party parts, and what a built
player contains of Adobe's and Microsoft's, are not: see [NOTICE.md](NOTICE.md).

Reflashed is not affiliated with Adobe.
