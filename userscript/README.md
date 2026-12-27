# The userscript

The userscript plays Flash on the pages you visit, like [the extension](../extension/README.md), for when you can't or
don't want to install that. It needs a userscript manager.

## Installing

With a manager installed, open <https://reflashed.pages.dev/reflashed.user.js>. The manager asks whether to install the
script, and checks the same address for new versions later.

[Violentmonkey](https://violentmonkey.github.io/) and [Greasemonkey](https://www.greasespot.net/) need nothing else.

[Tampermonkey](https://www.tampermonkey.net/) needs a little help:

- It asks before a script's first request to another site. Choose "Always allow", or the movie won't load.
- In Chrome you first have to allow user scripts for it: open `chrome://extensions` and then Tampermonkey's Details.
- It often starts the script late. On a page that has its own Ruffle, the movie may start there first and then start
  again in Reflashed.

[Userscripts](https://github.com/quoid/userscripts) is for Safari on macOS and iOS. Save the file into its folder, or
open the address and install it from the extension's menu. It has some limits:

- It also starts scripts late, with the same effect on pages that have Ruffle.
- Pages whose Content-Security-Policy forbids inline scripts get no player.
- You can't turn Reflashed off for a single site.

We haven't tested this one in Safari itself, only with a stand-in for it in Chromium.

## Settings

**Global Settings...** in the right-click menu opens the settings page, which is on the player's site (`settings.html`).
What you choose applies to every site, and only that page can change it. Greasemonkey and Userscripts can't read the
settings before a page's scripts run, so in those two the page has no switch for turning the player off.

## Where the extension is better

- It works on pages whose Content-Security-Policy forbids WebAssembly. A userscript can't get around that.
- It plays `.swf` addresses that you open directly. Managers only run scripts on web pages.
- It is safer. The userscript runs among the page's own scripts, so a malicious page could get around the rules for
  loading from other sites. It could not get at your cookies that way, since they are never sent.

## Building

```bash
npm run build:userscript                                          # build/reflashed.user.js
REFLASHED_SITE=https://flash.example/ npm run build:userscript    # takes the player from your own site
```

`npm run build:site` puts the script into the site too. Set `REFLASHED_SITE` to where you'll publish it. That server has
to send `Access-Control-Allow-Origin: *`, which `serve.py` and Cloudflare Pages do. Without it, movies lack their device
fonts.

## How it works

The script contains the extension's page code (`src/takeover/page/`). Where that code would ask the extension for
something, `index.ts` answers. The player's files come from the site, and what a movie loads from other sites goes
through `GM_xmlhttpRequest` (`manager.ts`), by the same rules as in the extension (`src/takeover/policy.ts`).

## Tests

They are in `tests/userscript`. In Chromium they use a stand-in for a manager, and in Firefox the real ones:

```bash
FIREFOX=<firefox> VIOLENTMONKEY=<.xpi> TAMPERMONKEY=<.xpi> GREASEMONKEY=<.xpi> npm test -- userscript
```
