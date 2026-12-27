<img src="extension/icons/reflashed.svg" alt="" width="96">

# Reflashed

Plays Flash in today's browsers: ActionScript 1, 2 and 3, Stage3D, video, sound, camera and microphone, sockets and
Workers. It is not an emulator written anew but Adobe's own runtime, rebuilt for WebAssembly, so that movies behave as
they did in Flash Player.

It comes in four forms:

- **a script** that replaces the Flash content of a web page: [docs/API.md](docs/API.md)
- **a site** with a viewer, to put on a server or run locally
- **a browser extension**: [extension/README.md](extension/README.md)
- **a userscript** for Tampermonkey, Violentmonkey, Greasemonkey and Userscripts (Safari):
  [userscript/README.md](userscript/README.md)

Chrome and Edge 95, Firefox 100 and Safari 16.4 are the oldest browsers that run it (the extension: Chrome 95, Firefox
115).

## What does not work

- DRM-protected video.
- Publishing H.264 where the browser has no `VideoEncoder`: Sorenson is sent instead.
- ActionScript Workers in browsers without JSPI: Chrome before 137, Firefox before 153, Safari.
- Sockets and RTMP need a WebSocket proxy (`npm run socket-proxy`), since a page cannot open TCP connections.
- Browsers without WebAssembly's exceptions and SIMD, such as Safari before 16.4.

## Where the player comes from

The AIR SDK 32 has Adobe's iOS runtime as static libraries with LLVM bitcode in them. The build translates that bitcode
to WebAssembly, puts its own versions of Apple's frameworks under it, and adds what AIR for iOS lacks: a just-in-time
compiler for ActionScript 3, and ActionScript 1 and 2, lifted from Flash Player 35.
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) explains the parts.

Nothing of Adobe's is in this repository. The build downloads the SDK from Adobe, and Flash Player 35's standalone
debugger for macOS from archive.org.

## Building

On Ubuntu 24.04, with about 7 GB of free disk space:

```bash
bash native/build/all.sh
```

It installs the tools it needs, takes 10 to 20 minutes on four cores, and ends with `build/reflashed-site.zip`. Unzip
that, run `python3 serve.py` in it and open http://localhost:8080.

[docs/HOWTO.md](docs/HOWTO.md) has everything else: rebuilding after a change, the tests, debugging a movie.

## What is where

| Folder                      |                                                                                                                                     |
| --------------------------- | ----------------------------------------------------------------------------------------------------------------------------------- |
| `src/`                      | what runs in the page, in TypeScript: the player's host, the `<reflashed-player>` element, WebGL, the menu and settings windows     |
| `native/`                   | the native side, in C, C++ and Objective-C: the bitcode translation, the frameworks, the JIT ([native/README.md](native/README.md)) |
| `extension/`, `userscript/` | the browser extension, and the userscript made of the same code (`src/takeover/`)                                                   |
| `site/`                     | the website (`layout.html` + `pages/`), the .swf viewer and serve.py                                                                |
| `scripts/`                  | bundling, packing, the socket proxy                                                                                                 |
| `tests/`                    | the tests and their movies                                                                                                          |
| `docs/`                     | the documentation                                                                                                                   |

`npm run typecheck`, `npm run lint`, `npm run format` and `npm test` are what a change has to pass.

## Documentation

- [docs/API.md](docs/API.md): the player on your page: options, methods, events
- [docs/HOWTO.md](docs/HOWTO.md): building, testing, debugging
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): how it works
- [docs/notes](docs/notes/README.md): what was found out about Flash, by subject, and why things are as they are
