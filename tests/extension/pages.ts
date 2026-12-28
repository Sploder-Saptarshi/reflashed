// Web pages with Flash as sites have it, for the extension. The movie a test looks at has the id "movie".

import path from 'node:path';
import { EXTENSIONS, fromRoot } from '../../scripts/paths';
import { TestServer } from '../lib/server';

const PAGE_API = '/movies/pageapi.swf';
const TRIANGLE = '/movies/st3dtri60.swf';
const RUFFLE_OPT = '/movies/ruffleopt.swf';

const embed = (src: string, more = '') =>
  `<embed id="movie" src="${src}" width="200" height="100" allowscriptaccess="always" ${more}>`;

/** A page that makes its players itself, as scripts written for Ruffle do. */
const withRuffleApi = (config: object, script: string) => `
  <script>
    window.RufflePlayer = window.RufflePlayer || {};
    window.RufflePlayer.config = ${JSON.stringify(config)};

    function addPlayer(id, width, height) {
      const player = window.RufflePlayer.newest().createPlayer();
      player.id = id;
      if (width) player.style.width = width + 'px';
      if (height) player.style.height = height + 'px';
      document.body.append(player);
      return player;
    }

    window.addEventListener('load', () => {${script}});
  </script>`;

/** window.seen: what showed, state by state, before the movie did. */
const splashPage = (splashScreen: boolean) => `
  <style>body { background: #456 }</style>
  <script>window.seen = [];</script>
  ${withRuffleApi(
    { polyfills: false, splashScreen },
    `
      const player = addPlayer('movie', 300, 200);
      const root = player.shadowRoot;

      const isClear = (element) => getComputedStyle(element).backgroundColor === 'rgba(0, 0, 0, 0)';
      const whatShows = () => {
        if (player.ov && !player.ov.hidden) return 'screen';
        const isEmpty = root.querySelector('iframe') || getComputedStyle(root.querySelector('.stage')).opacity === '0';
        return isClear(player) && isEmpty ? 'page' : 'box';
      };

      const look = () => {
        if (player.instance && player.instance.player && player.instance.player.frames) return;
        const now = whatShows();
        if (!window.seen.includes(now)) window.seen.push(now);
      };
      // every change of the element's look, also one that lasts for a frame or two only
      const changes = new MutationObserver(look);
      for (const node of [player, root]) {
        changes.observe(node, { subtree: true, childList: true, attributes: true });
      }

      look();
      player.ruffle().load({ url: '${RUFFLE_OPT}', autoplay: 'on' });`,
  )}`;

// "a" as Newgrounds loads its movies, "b" with no options, "c" with every option that has an effect here
const RUFFLE_OPTIONS_PAGE = withRuffleApi(
  { polyfills: false },
  `
    const load = (id, options, ownConfig) => {
      const player = addPlayer(id, 300, 100);
      if (ownConfig) player.config = ownConfig;
      player.ruffle().load({ url: '${RUFFLE_OPT}', allowScriptAccess: true, autoplay: 'on', ...options });
    };

    load('a', {
      allowFullScreen: true,
      forceScale: true,
      scale: 'showAll',
      letterbox: 'on',
      warnOnUnsupportedContent: false,
      publicPath: '/x/',
      parameters: { a: '1 & 2' },
    });
    load('b', {});
    load(
      'c',
      {
        url: '/old/ruffleopt.swf?x=1',
        urlRewriteRules: [
          ['/ruffleopt.swf', '/wrong'],
          [location.origin + '/old/ruffleopt.swf?x=1', '${RUFFLE_OPT}'],
        ],
        frameRate: 50,
        playerVersion: 9,
        maxExecutionDuration: { secs: 40, nanos: 0 },
        contextMenu: 'rightClickOnly',
        gamepadButtonMapping: { south: 32 },
        scrollingBehavior: 'always',
        parameters: 'show=1',
        fontSources: ['/fonts/LiberationMono-Regular.ttf'],
        defaultFonts: { sans: ['No Such Font', 'Liberation Mono'] },
      },
      { letterbox: 'on' },
    );`,
);

// a and b get their size after load(), as on Newgrounds (b by a style sheet), c none, d and e a width alone, f long
// after the start
const LATE_SIZE_PAGE = `
  <style id="styles"></style>
  ${withRuffleApi(
    { polyfills: false },
    `
      const load = (id) => {
        const player = addPlayer(id);
        player.ruffle().load({
          url: '${RUFFLE_OPT}',
          autoplay: 'on',
          allowScriptAccess: true,
          forceScale: true,
          scale: 'showAll',
        });
        return player;
      };

      Object.assign(load('a').style, { width: '300px', height: '200px' });
      load('b');
      document.getElementById('styles').textContent = '#b { width: 260px; height: 130px }';
      load('c');
      load('d').style.width = '240px';
      load('e').setAttribute('width', '180');
      const late = load('f');
      setTimeout(() => Object.assign(late.style, { width: '220px', height: '160px' }), 4000);`,
  )}`;

export const LATE_SIZES = {
  a: '300x200',
  b: '260x130',
  c: '100x50',
  d: '240x120',
  e: '180x90',
  f: '220x160',
};

/** The site keeps its files in an archive, and answers fetch() itself. */
const OWN_FETCH_PAGE = `
  <script>
    const realFetch = window.fetch;
    window.fetch = async (request, options) => {
      const url = typeof request === 'string' ? request : request.url || String(request);
      return url.includes('virtual.swf') ? realFetch('${PAGE_API}') : realFetch(request, options);
    };
  </script>
  ${withRuffleApi(
    {},
    `
      const player = addPlayer('movie', 200, 100);
      player.addEventListener('loadedmetadata', () => { window.movieData = player.ruffle().metadata; });
      player.ruffle().load({ url: '/virtual.swf' }).then(() => { window.loaded = true; });`,
  )}`;

export interface Sites {
  /** The site with the pages. */
  server: TestServer;
  close(): Promise<void>;
}

export async function startSites(): Promise<Sites> {
  const server = await new TestServer().start();
  // another site: its files have no CORS headers
  const other = await new TestServer().start();

  const page = (address: string, body: string, headers = {}) =>
    server.page(address, `<!doctype html><title>t</title><body>${body}`, headers);

  page('/empty', '');
  page(
    '/plain',
    embed(PAGE_API) +
      '<script>window.plugin = (navigator.plugins["Shockwave Flash"] || {}).description;</script>',
  );
  // sets its options as pages with their own copy of the player do
  page(
    '/own-config',
    '<script>window.Reflashed = window.Reflashed || {}; window.Reflashed.config = { upgradeToHttps: false };</script>' +
      embed(PAGE_API),
  );
  // has the player itself, and looks for its element by name, for instance to send the movie keys
  server.folder('/own-player/', path.join(EXTENSIONS, 'chrome', 'player'));
  page('/own-player', '<script src="/own-player/reflashed.js"></script>' + embed(PAGE_API));
  // the same, but written for Ruffle too
  page(
    '/own-player-ruffle',
    '<script>window.RufflePlayer = { config: {} };</script><script src="/own-player/reflashed.js"></script>' +
      embed(PAGE_API),
  );
  // knows nothing of Ruffle, and has a fetch() of its own for its statistics
  page(
    '/flash-only',
    `<script>
      window.fetched = [];
      const realFetch = window.fetch;
      window.fetch = (...request) => { window.fetched.push(String(request[0])); return realFetch(...request); };
    </script>
    ${embed(RUFFLE_OPT)}`,
  );
  page('/csp', `<embed id="movie" src="${TRIANGLE}" width="200" height="200">`, {
    'content-security-policy': "default-src 'none'; script-src 'self'; object-src 'self'; style-src 'none'",
  });
  page('/cross', embed(other.url(PAGE_API, '127.0.0.1')));
  page(
    '/late',
    `<div id="here"></div>
    <script>
      setTimeout(() => {
        document.getElementById('here').innerHTML =
          '<object id="movie" type="application/x-shockwave-flash" data="${PAGE_API}" width="200" height="100"></object>';
      }, 500);
    </script>`,
  );
  // a movie of one pixel far outside the page, there for its scripts, and one to see
  page(
    '/helper',
    `<div style="position: absolute; left: -9999px; width: 1px; height: 1px; overflow: hidden; opacity: 0">
      <embed id="movie" src="${PAGE_API}" width="1" height="1" allowscriptaccess="always">
    </div>
    <embed id="visible" src="${PAGE_API}" width="200" height="100">`,
  );
  page(
    '/forms',
    `<script>window.RufflePlayer = { config: {} };</script>
    <embed src="${TRIANGLE}" width="50" height="50">
    <ruffle-embed id="movie" src="${PAGE_API}" width="200" height="100"></ruffle-embed>
    <video width="100" height="50"><embed id="in-video" src="${PAGE_API}"></video>
    <embed id="youtube" type="application/x-shockwave-flash" src="https://www.youtube.com/v/x" width="100" height="50">`,
  );

  // sites that have Ruffle themselves
  const RUFFLE = '<script src="/ruffle/ruffle.js"></script>';
  server.folder('/ruffle/', fromRoot('node_modules/@ruffle-rs/ruffle'));
  page('/ruffle', RUFFLE + embed(PAGE_API));
  page(
    '/ruffle-api',
    withRuffleApi(
      { autoplay: 'on', salign: 'tl' },
      `addPlayer('movie', 200, 100).ruffle().load({ url: '${PAGE_API}', parameters: { a: '1' } });`,
    ) + RUFFLE,
  );

  server.folder('/fonts/', fromRoot('src/assets/fonts'));
  page('/ruffle-options', RUFFLE_OPTIONS_PAGE);
  // ?<port> of a WebSocket server for game.example:6112
  page(
    '/ruffle-socket',
    withRuffleApi(
      {},
      `const proxyUrl = 'ws://127.0.0.1:' + location.search.slice(1);
      RufflePlayer.config.socketProxy = [{ host: 'game.example', port: 6112, proxyUrl }];
      addPlayer('movie', 100, 50).ruffle().load({
        url: '/movies/xmlsocket.swf', autoplay: 'on', allowScriptAccess: true,
        parameters: { host: 'game.example', port: '6112' },
      });`,
    ),
  );
  page('/late-size', LATE_SIZE_PAGE);
  page('/own-fetch', OWN_FETCH_PAGE);

  page('/splash', splashPage(true));
  page('/no-splash', splashPage(false));
  // WebAssembly is forbidden here
  page('/no-splash-csp', splashPage(false), { 'content-security-policy': "script-src 'unsafe-inline'" });

  return {
    server,
    async close() {
      await server.stop();
      await other.stop();
    },
  };
}

/** A file of tests/movies, on this computer. */
export const movieFile = (name: string) => path.join(fromRoot('tests/movies'), name);
