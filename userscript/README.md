# The userscript

Plays Flash on web pages with a userscript manager, for those who cannot or do not want to install
[the extension](../extension/README.md). It is one file, `reflashed.user.js`.

**To install it**, open <https://reflashed.pages.dev/reflashed.user.js> in a browser with one of these; it asks whether
to install, and looks for new versions there later.

- [Violentmonkey](https://violentmonkey.github.io/) works as it is.
- [Greasemonkey](https://www.greasespot.net/) works as it is.
- [Userscripts](https://github.com/quoid/userscripts) for Safari (macOS and iOS): save the file into its folder, or open
  the address and install it from the extension's menu. It asks its background page for the scripts before it runs them,
  so a site's own Ruffle can be there first. It runs this one apart from the page, which the script enters with a
  `<script>` element: a page whose Content-Security-Policy forbids inline scripts gets no player. There is no switching
  off for a site. Tested with a stand-in in Chromium, not in Safari.
- [Tampermonkey](https://www.tampermonkey.net/) works, with two things to know. It asks before a script's first request
  to another site: say "Always allow", or the movie does not load. On pages with their own Ruffle it often starts the
  script too late: the movie then starts in Ruffle and again in Reflashed. In Chrome, user scripts have to be allowed
  for it (`chrome://extensions`, its Details).

```bash
npm run build:userscript                                          # build/reflashed.user.js
REFLASHED_SITE=https://flash.example/ npm run build:userscript    # with the player from your own site
```

`npm run build:site` puts it into the site as well: set `REFLASHED_SITE` to where that will be. The site has to send
`Access-Control-Allow-Origin: *` (`serve.py` and Cloudflare Pages do), or movies lack their device fonts.

## What the extension does better

- Pages whose Content-Security-Policy forbids WebAssembly: a userscript has no way around it.
- `.swf` addresses opened by themselves: managers run scripts on web pages only.
- Its settings are on the site (`settings.html`; **Global Settings...** opens it): the extension's options page, but for
  opening `.swf` addresses. They hold for every site, and only that page changes them. In Greasemonkey and Userscripts
  there is no switching off there: they cannot read the settings before a page runs.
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
