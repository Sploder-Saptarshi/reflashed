// The userscript: the browser extension's player for a page (extension/src/page/), with a userscript manager in the
// extension's place. The player's files come from SITE.
//
// The manager runs it in the page's own world, but for Greasemonkey, whose scripts have one of their own: from there the
// page's part goes into the page as text.

import { answerQuestions } from '../extension/src/answering';
import { watchClicks } from '../extension/src/clicks';
import { type Access, fetchByRules } from '../extension/src/policy';
import { toBase64 } from '../src/common/base64';
import { fetchBytesSync } from '../src/common/fetch-sync';
import { managerFetch } from './manager';
import { addMenu, onSettingsPage, openSettings, readSettings, serveSettings, settingsNow } from './settings';
import { apart, pageWindow, runInPageWorld } from './world';

async function download(file: string): Promise<Response> {
  const response = await managerFetch(SITE + file);
  if (!response.ok) {
    throw new Error(`${SITE}${file}: HTTP ${response.status}`);
  }

  return response;
}

const fetchAsset = async (name: string) => (await download('assets/' + name)).arrayBuffer();

const notHere = (what: string) => async () => {
  throw new Error(what);
};

/** For as long as the page is open. */
const movieSites = new Map<string, string[]>();
const access: Access = {
  fetch: managerFetch,
  movieSites: async (document) => movieSites.get(document) ?? [],
  setMovieSites: async (document, sites) => void movieSites.set(document, sites),
};

function start(): void {
  const clicked = watchClicks();
  answerQuestions(
    {
      // Global Settings
      options: async () => {
        if (!clicked()) {
          throw new Error('only after a click or a key');
        }

        openSettings();
      },
      settings: async () => (await readSettings()).opts,
      player: async () => {
        // a page that forbids this forbids WebAssembly too
        runInPageWorld(await (await download('js/player.js')).text());
      },
      asset: ({ name }) => fetchAsset(name),
      module: async ({ name }) => WebAssembly.compile(await fetchAsset(name)),
      page: notHere('This page forbids WebAssembly. The Reflashed browser extension plays its movies.'),
      fetch: ({ url, method, headers, body }) =>
        fetchByRules(
          { url, method, headers, body: body ? toBase64(new Uint8Array(body)) : undefined },
          { origin: self.origin, url: location.href },
          access,
        ),
    },
    {
      compile: ({ bytes }) => new WebAssembly.Module(bytes),
      // managers have no request that waits: the site has to let other sites read its fonts
      asset: ({ name }) => fetchBytesSync(`${SITE}assets/${name}`),
    },
  );

  if (apart) {
    // the page's Reflashed cannot be seen from here: the check below is made there instead
    runInPageWorld(`if (!window.Reflashed) (${runInPage})(window, window, window)`);
  } else {
    runInPage(unsafeWindow, unsafeWindow, unsafeWindow);
  }
}

if (onSettingsPage()) {
  serveSettings();
} else {
  addMenu();
  const { enabled, off } = settingsNow();
  // a site with this player, or the extension, is served already
  if (enabled && !off[location.hostname] && !pageWindow.Reflashed) {
    start();
  }
}
