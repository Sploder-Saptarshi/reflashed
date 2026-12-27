# AGENTS.md

Reflashed plays Flash on WebAssembly: Adobe AIR 32's iOS runtime retargeted from its armv7 LLVM bitcode, ActionScript 1
and 2 lifted from Flash Player 35, and an ActionScript 3 JIT.

Before you change something, read:

- `docs/ARCHITECTURE.md`: how it works, and what each folder of `src/` is for.
- `docs/HOWTO.md`: every command, and what to run after which change.
- The file of `docs/notes/` about that area: what was tried, and why the code is as it is.

## Hard rules

- **Never commit anything from the AIR SDK or Flash Player, their bitcode, or data derived from them** (FP35 tables,
  `global.swf`, field maps), nor Microsoft's `ding.wav`. They stay in the work folder, `$W`.
- **Never commit third-party SWFs or corpus data.** Run Python that parses untrusted files with `python3 -I`.
- **Behave as Adobe's Flash Player does, its bugs included.** In doubt, compare with its projectors or their recorded
  output; do not guess, and do not "fix" what movies may rely on.
- An optimisation gives the same pixels and samples, and makes no other movie slower.
- Oldest browsers: Chrome 95, Firefox 100 (the extension: 115), Safari 16.4. Look up when a browser API arrived.
- Pages and movies are not trusted: check what comes from them (messages, storage, addresses) where it comes in.

## Layout

| Folder                     |                                                                                      |
| -------------------------- | ------------------------------------------------------------------------------------ |
| `src/`                     | the page's side, TypeScript; `player/host/` has the functions that the wasm imports  |
| `native/`                  | what becomes `reflashed.wasm`; its README lists its folders and those of `$W`        |
| `extension/`,`userscript/` | what is particular to each; they share `src/takeover/` and `src/options-page/`       |
| `site/`                    | reflashed.pages.dev                                                                  |
| `scripts/`                 | the builds of all but the native side                                                |
| `tests/`                   | `unit` and `native` need no browser; `movies/` has the test movies and their sources |

Folders of `src/` import one way only (`docs/ARCHITECTURE.md` has the order), which ESLint checks. List a new one in
`eslint.config.js`.

## Commands

```bash
export W=~/reflashed-build/work CHROME=<chromium>   # W: from native/build/all.sh
npm run typecheck && npm run lint && npm run format
npm run test:unit                                   # no browser, no $W: seconds
npm test -- corpus drawing external-interface       # files whose names contain these; without names, all
```

Tests build what they need from `src/`. The native player they take as it is, so build it after a change:

```bash
bash native/build/jit.sh $W                         # native/jit
W=$W bash native/retarget/retarget.sh $W/bitcode/armv7/<module>.bc $W/objects   # that module in ir-patches.txt
bash native/build/player.sh $W && bash native/build/release.sh $W      # always, last
```

`no-tail-calls.sh` and `threads.sh` then build the two other players, `reflashed_nt.wasm` (older browsers, Safari) and
`reflashed_mt.wasm` (helper threads, on cross-origin isolated pages).

## Before a commit

- Type check, linters, formatter and unit tests are clean.
- After a change of the player or its host, at least `npm test -- corpus drawing external-interface` passes: every movie
  of the corpus, with the JIT and with the interpreter. For the extension, the userscript and the element, their tests.
- A test checks what a user or a movie would notice, and fails without the change. Its expected value comes from Adobe's
  player, a specification or another implementation, not from our output. A test that fails at times has a cause: find
  it, do not retry or skip.
- What you found, and why it is done so, is in the file of `docs/notes/` on that subject, and what it makes wrong there
  is corrected. The diff shows the rest. `README.md` and `docs/` still say what is true.

## Style

- File names: `kebab-case` for TypeScript and shell, `snake_case` for C, C++ and Python.
- Comments say why, in plain words. No code for later, no unused helpers, no second copy of what is there already.
- An exception to a lint rule needs a reason beside it.

## Known gaps

- DRM video.
- H.264 publishing in browsers without `VideoEncoder`: Sorenson is sent.
- Browsers without wasm exceptions or SIMD.
- ActionScript Workers need JSPI (Chrome 137, Firefox 153).
- Sockets and RTMP need a WebSocket proxy (`npm run socket-proxy`).
