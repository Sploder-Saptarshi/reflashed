# CLAUDE.md

Guidance for Claude Code (claude.ai/code) in this repository. The documentation for people is the documentation here
too: read `docs/ARCHITECTURE.md` first (how it works), `docs/HOWTO.md` (every command), and the file of `docs/notes/`
about the area you change.

Reflashed plays Flash on WebAssembly: Adobe AIR 32's iOS runtime retargeted from its armv7 LLVM bitcode, ActionScript 1
and 2 lifted from Flash Player 35, and an ActionScript 3 JIT.

## Hard rules

- **Never commit anything from the AIR SDK, Flash Player binaries, their bitcode or data derived from them** (FP35
  tables, `global.swf`, field maps), nor Microsoft's `ding.wav`. They stay in the work folder, `$W`.
- **Never commit third-party SWFs or corpus data.** Run Python that parses untrusted files with `python3 -I`.
- Behave as Adobe's Flash Player does. Check against its projectors or recorded output when in doubt, and do not change
  what movies in the wild may rely on. An optimisation must give the same pixels and samples.
- Oldest browsers: Chrome 95, Firefox 100 (the extension: 115), Safari 16.4.

## Layout

- `src/`: the page's side, TypeScript. `docs/ARCHITECTURE.md` lists its folders; `player/host/` has the functions the
  wasm imports.
- `native/`: what becomes `reflashed.wasm`; `native/README.md` lists its folders and those of the build output, `$W`.
- `extension/` (its `src/page/` is the userscript's too), `userscript/`, `site/`, `scripts/`, `tests/`.

## Commands

```bash
export W=~/reflashed-build/work CHROME=<chromium>            # W: after native/build/all.sh
bash native/build/player.sh $W && bash native/build/release.sh $W      # after a change of native/apple, platform, runtime
W=$W bash native/retarget/retarget.sh $W/bitcode/armv7/<module>.bc $W/objects   # after a change of ir-patches.txt; then the line above
npm run typecheck && npm run lint && npm run format
npm run test:unit                                   # tests/unit: no browser, no $W, seconds
npm test                                            # builds what it tests; npm test -- corpus drawing external-interface: a part
```

Prefer retargeting one module; `all-modules.sh` does those that are out of date, all 1134 in a minute or two.

Before committing a change of the player or its host, at least: `npm test -- corpus drawing external-interface`. Every
movie of the corpus has to pass, with the JIT and with the interpreter.

When you finish a piece of work, write down what was found and why it is done so in the file of `docs/notes/` about that
subject (not what the diff shows), correct what it makes wrong there, and update `README.md`, `docs/HOWTO.md` and
`docs/ARCHITECTURE.md` where they changed.

## Known gaps

DRM video; H.264 publishing in browsers without `VideoEncoder` (Sorenson is sent); browsers without wasm exceptions or
SIMD. Browsers without wasm tail calls (Chrome before 112, Firefox before 121) and Safari get `reflashed_nt.wasm`.
Helper threads (`reflashed_mt.wasm`) need a cross-origin isolated page, so not the extension. ActionScript Workers need
JSPI (Chrome 137, Firefox 153). Sockets and RTMP need a WebSocket proxy (`npm run socket-proxy`).
