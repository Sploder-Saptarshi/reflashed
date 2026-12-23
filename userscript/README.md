# The userscript

Plays Flash on web pages with a userscript manager, for those who cannot or do not want to install
[the extension](../extension/README.md). It is one file, `reflashed.user.js`.

**To install it**, open <https://reflashed.pages.dev/reflashed.user.js> in a browser with one of these; it asks whether
to install, and looks for new versions there later.

| Manager                                           |                                                                                                                                                                                                                                                                                                                            |
| ------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| [Violentmonkey](https://violentmonkey.github.io/) | works as it is                                                                                                                                                                                                                                                                                                             |
| [Tampermonkey](https://www.tampermonkey.net/)     | plays movies of the page's own site. Not finished: it asks before a script's first request to another site, and playing after that has not been seen to work; on pages with their own Ruffle the player has not started every time. In Chrome, user scripts have to be allowed for it (`chrome://extensions`, its Details) |
| [Greasemonkey](https://www.greasespot.net/)       | works as it is                                                                                                                                                                                                                                                                                                             |

```bash
npm run build:userscript                                          # build/reflashed.user.js
REFLASHED_SITE=https://flash.example/ npm run build:userscript    # with the player from your own site
```

`npm run build:site` puts it into the site as well: set `REFLASHED_SITE` to where that will be. The site has to send
`Access-Control-Allow-Origin: *` (`serve.py` and Cloudflare Pages do), or movies lack their device fonts.

## What the extension does better

- Pages whose Content-Security-Policy forbids WebAssembly: a userscript has no way around it.
- `.swf` addresses opened by themselves: managers run scripts on web pages only.
- Settings for all sites, and a switch for each. Here the player's Global Settings window keeps them for one site, and
  the manager has the switch.
- Safety: the script runs among the page's own, so a malicious page could get around the rules for loading across sites.
  It never gets the visitor's cookies for them.

## How it works

It is the extension's page code (`extension/src/page/`) with a userscript manager where the extension would be.
`index.ts` answers that code's questions (`extension/src/channel.ts`): the player's files come from the site, and what
movies load from other sites goes through `GM_xmlhttpRequest` (`manager.ts`) by the extension's rules
(`extension/src/policy.ts`).

Tests: `tests/userscript`, in Chromium with a stand-in for a manager, and in Firefox with the real ones:

```bash
FIREFOX=<firefox> VIOLENTMONKEY=<.xpi> TAMPERMONKEY=<.xpi> GREASEMONKEY=<.xpi> npm test -- userscript
```
