// The userscript (userscript/), on some of the pages that the extension is tested with.

import path from 'node:path';
import { expect, test } from '@playwright/test';
import { WEB } from '../../scripts/paths';
import {
  type ExtensionBrowser,
  movieState,
  type MovieElement,
  type PlaywrightBrowser,
  type Tab,
} from '../extension/browser';
import { type Sites, startSites } from '../extension/pages';
import { MANAGERS, offerScript } from './managers';

/** Whether the site's own Ruffle has put its element in the movie's place. Ours has a state. */
async function ruffleWasFirst(tab: Tab): Promise<boolean> {
  const element = () =>
    tab.evaluate(() => {
      const movie = document.getElementById('movie') as MovieElement;
      return movie.localName === 'embed' ? 'none' : movie.state ? 'ours' : "Ruffle's";
    });
  await expect.poll(element).not.toBe('none');
  return (await element()) === "Ruffle's";
}

for (const { name, missing, start, allowOtherSites, noSwitches } of MANAGERS) {
  test.describe(name, () => {
    // one browser for them all
    test.describe.configure({ mode: 'default' });
    test.skip(!start, missing);

    let browser: ExtensionBrowser;
    let sites: Sites;
    let script: Awaited<ReturnType<typeof offerScript>>;
    test.beforeAll(async () => {
      sites = await startSites();
      script = await offerScript(sites.server);
      browser = await start!(sites.server, script.file);
    });
    test.afterAll(async () => {
      await browser?.close();
      await sites?.close();
      await script?.remove();
    });

    for (const [address, what] of [
      ['/plain', 'an <embed>'],
      ['/cross', 'a movie of another site, without CORS headers'],
      ['/late', 'a movie that a script adds later'],
      ['/ruffle', "the site's own Ruffle stands back"],
      ['/ruffle-api', "Ruffle's JavaScript API"],
    ]) {
      test(what, async () => {
        const open = () => browser.open(sites.server.url(address));
        let tab = await open();
        if (address === '/ruffle') {
          // where the manager starts the script too late, the site's Ruffle has the movie, and may keep it
          for (let i = 0; i < 5 && (await ruffleWasFirst(tab)); i++) {
            await tab.close();
            tab = await open();
          }
        }

        if (address === '/cross') {
          await allowOtherSites?.(browser);
        }

        expect(await movieState(tab)).toBe('running');
        const frames = () =>
          tab.evaluate(() => (document.getElementById('movie') as MovieElement).TotalFrames());
        await expect.poll(frames).toBeGreaterThan(0);
        await tab.close();
      });
    }

    // only Userscripts' stand-in can be made to start late
    if (noSwitches) {
      test("starting after the site's own Ruffle, takes its movie", async () => {
        const tab = await browser.open(sites.server.url('/ruffle?late-script'));
        // Ruffle's first, ours then
        expect(await ruffleWasFirst(tab)).toBe(true);
        await expect.poll(() => ruffleWasFirst(tab), { timeout: 20_000 }).toBe(false);
        expect(await movieState(tab)).toBe('running');
        await tab.close();
      });
    }

    // what is left needs no real manager: the stand-ins only
    if (missing !== undefined) {
      return;
    }

    for (const [system, notice] of [
      ['another system', '<div class="flash-unsupported"><h3>This content uses Adobe Flash</h3></div>'],
      [
        'Windows',
        '<div class="flash-unsupported"><a href="newgroundsplayer:1">Launch in Newgrounds Player</a></div>',
      ],
      ['Windows, the longer link', '<div><a href="newgroundsplayer:1__1">Launch</a></div><p>Flash</p>'],
    ]) {
      test(`Newgrounds' notice on ${system} becomes the game`, async () => {
        const { context } = browser as PlaywrightBrowser;
        // a stand-in for their page: the notice comes with a click, and the answer is what their Player is told
        const site = 'https://www.newgrounds.com/portal/';
        const page = `<!doctype html><div id="embed_sizer"><button>Play Game</button></div>
          <script>document.querySelector('button').onclick = () =>
            (document.getElementById('embed_sizer').innerHTML = ${JSON.stringify(notice)});</script>`;
        // their upload server, which lets any page read
        const swf = 'https://uploads.ungrounded.net/0/1_game.swf';
        const bytes = Buffer.from(await (await fetch(sites.server.url('/movies/pageapi.swf'))).arrayBuffer());
        const headers = { 'access-control-allow-origin': '*' };
        await context.route(swf, (route) => route.fulfill({ body: bytes, headers }));
        const meta = { id: 1, swf, width: '320', height: '240' };
        await context.route(site + 'view/1', (route) =>
          route.fulfill({ contentType: 'text/html', body: page }),
        );
        await context.route(site + 'swf-player-meta/1', (route) => route.fulfill({ json: meta }));
        const tab = await context.newPage();
        await tab.goto(site + 'view/1');
        await tab.click('button');
        const movie = tab.locator('#game_drop');
        // the player itself comes first
        const state = () => movie.evaluate((el) => (el as MovieElement).state);
        await expect.poll(state, { timeout: 30_000 }).toBe('running');
        await expect(movie).toHaveCSS('width', '320px');
        await tab.close();
        // its own routes only: the stand-in has one too
        for (const route of [site + 'view/1', site + 'swf-player-meta/1', swf]) {
          await context.unroute(route);
        }
      });
    }

    test('the settings page holds for every site', async () => {
      const { context } = browser as PlaywrightBrowser;
      const page = await context.newPage();
      // by the address that Cloudflare Pages sends it on to
      sites.server.file('/settings', path.join(WEB, 'settings.html'));
      await page.goto(sites.server.url('/settings'));
      // the same page by another name is another site
      const movie = async () => {
        const tab = await context.newPage();
        await tab.goto(sites.server.url('/plain').replace('localhost', '127.0.0.1'));
        const look = () =>
          tab.evaluate(() => {
            const element = document.getElementById('movie') as MovieElement;
            return element.localName === 'embed' ? 'left alone' : String(element.option('volume'));
          });
        // Where it can be switched off, the script runs before the page's own, which notes whether there is a plug-in.
        // Switched on, the player takes the movie's place a moment later.
        const isOn =
          noSwitches || (await tab.evaluate(() => !!(window as unknown as { plugin?: string }).plugin));
        if (isOn) {
          await expect.poll(look).not.toBe('left alone');
        }

        const answer = await look();
        await tab.close();
        return answer;
      };

      await page.waitForSelector('body[data-ready]');
      await expect(page.locator('[data-only="extension"]')).toHaveCount(0);
      await page.selectOption('[data-opt="volume"]', '0.25');
      await expect.poll(movie).toBe('0.25');
      if (!noSwitches) {
        await page.click('#enabled');
        await expect.poll(movie).toBe('left alone');
        await page.click('#enabled');
      }

      await page.selectOption('[data-opt="volume"]', '');
      await page.close();
    });

    // nothing shows where the script cannot run code in the page
    if (!noSwitches) {
      test('a page that forbids WebAssembly says what would play there', async () => {
        const tab = await browser.open(sites.server.url('/csp'));
        expect(await movieState(tab)).toMatch(/^error[^]*browser extension/);
        await tab.close();
      });
    }
  });
}
