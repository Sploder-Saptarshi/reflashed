// The extension in every browser it is made for: Chromium, and those whose program is named by FIREFOX, FIREFOX115 and
// CHROME95. `npm run build:extension` first.

import { setTimeout as sleep } from 'node:timers/promises';
import { expect, test } from '@playwright/test';
import type { Settings } from '../../extension/src/settings';
import { BROWSERS, type ExtensionBrowser, movieState, type MovieElement, type Tab } from './browser';
import { LATE_SIZES, type Sites, startSites } from './pages';

/** The players on the page. A screen of its own tells ours from Ruffle's. */
const playersOf = (tab: Tab) =>
  tab.evaluate(() =>
    [
      ...document.querySelectorAll<MovieElement>(
        'reflashed-player, ruffle-embed, ruffle-object, ruffle-player',
      ),
    ].map((player) => (player.ov ? 'ours' : 'not ours')),
  );

/** The page of the extension's that shows movies, looked at from inside. */
const ownPlayerState = () => {
  const player = window.Reflashed?.players[0];
  return `${player?.state} ${player?.instance?.player.error}`;
};

for (const { name, variable, start } of BROWSERS) {
  test.describe(name, () => {
    // one browser for them all
    test.describe.configure({ mode: 'default' });
    test.skip(!start, `set ${variable} to test in it`);

    let browser: ExtensionBrowser;
    let sites: Sites;
    test.beforeAll(async () => {
      sites = await startSites();
      browser = await start!();
    });
    test.afterAll(async () => {
      await browser?.close();
      await sites?.close();
    });

    const open = (address: string) => browser.open(sites.server.url(address));

    test('an <embed> plays, and scripts see Flash at once', async () => {
      const tab = await open('/plain');
      expect(await movieState(tab)).toBe('running');
      expect(await tab.evaluate(() => (window as unknown as { plugin: string }).plugin)).toContain('32');
      const frames = () =>
        tab.evaluate(() => (document.getElementById('movie') as MovieElement).TotalFrames());
      await expect.poll(frames).toBeGreaterThan(0);
      await tab.close();
    });

    for (const [address, what] of [
      ['/cross', 'a movie of another site, without CORS headers'],
      ['/late', 'a movie that a script adds later'],
      ['/ruffle', "the site's own Ruffle stands back"],
      ['/ruffle-api', "Ruffle's JavaScript API"],
    ]) {
      test(what, async () => {
        const tab = await open(address);
        expect(await movieState(tab)).toBe('running');
        expect(await playersOf(tab)).toEqual(['ours']);
        await tab.close();
      });
    }

    test('a strict Content-Security-Policy', async () => {
      const tab = await open('/csp');
      expect(await movieState(tab)).toBe('running');
      if (name === 'Chromium') {
        const error = () => (document.getElementById('movie') as MovieElement).instance?.player.error;
        // its JIT compiles in the first seconds
        await sleep(3000);
        expect(await tab.evaluate(error)).toBeNull();
      } else {
        await expect.poll(() => tab.evaluateInFrame(ownPlayerState)).toBe('running null');
        await sleep(3000);
        expect(await tab.evaluateInFrame(ownPlayerState)).toBe('running null');
      }

      await tab.close();
    });

    test("the page's size, set after load()", async () => {
      const tab = await open('/late-size');
      const sizes = () =>
        tab.evaluate(() =>
          Object.fromEntries(
            [...'abcdef'].map((id) => {
              const player = document.getElementById(id)!;
              return [id, `${player.offsetWidth}x${player.offsetHeight}`];
            }),
          ),
        );
      await expect.poll(sizes, { timeout: 40_000 }).toEqual(LATE_SIZES);
      await tab.close();
    });

    for (const address of ['/no-splash', '/no-splash-csp']) {
      test(`Ruffle's splashScreen: false (${address})`, async () => {
        const tab = await open(address);
        expect(await movieState(tab)).toBe('running');
        expect(await tab.evaluate(() => (window as unknown as { seen: string[] }).seen)).toEqual(['page']);
        await tab.close();
      });
    }

    test("the menu's Global Settings opens the extension's page", async () => {
      const tab = await open('/plain');
      await movieState(tab);
      // the menu comes from the movie
      await sleep(1000);

      const [x, y] = await tab.evaluate(() => {
        const { left, top } = document.getElementById('movie')!.getBoundingClientRect();
        return [left + 60, top + 60];
      });
      await tab.click(x, y, 'right');

      const itemPlace = () =>
        tab.evaluate(() => {
          const menu = document.getElementById('flash-ctxmenu-host')?.shadowRoot;
          const item = [...(menu?.querySelectorAll('[role=menuitem]') ?? [])].find((item) =>
            item.textContent?.startsWith('Global Settings'),
          );
          if (!item) {
            return null;
          }

          const { left, top } = item.getBoundingClientRect();
          return [left + 40, top + 10];
        });
      await expect.poll(itemPlace).not.toBeNull();
      const [itemX, itemY] = (await itemPlace())!;
      await tab.click(itemX, itemY);

      await expect
        .poll(async () => (await browser.tabs()).filter((url) => url.endsWith('/options.html')).length)
        .toBe(1);
      await tab.close();
    });

    test('a .swf address opens in its player', async () => {
      const tab = await open('/movies/pageapi.swf');
      await expect.poll(() => tab.url()).toMatch(/^(chrome|moz)-extension:.*\/player\.html#http/);
      await expect.poll(() => tab.evaluate(ownPlayerState), { timeout: 40_000 }).toBe('running null');
      await tab.close();
    });

    test("the visitor's settings", async () => {
      // the extension's own page tells its address, and may change its settings
      const own = await open('/movies/pageapi.swf');
      await expect.poll(() => own.url()).toContain('player.html');
      const change = async (changes: Partial<Settings>) => {
        await own.evaluate((changes) => chrome.storage.sync.set(changes), changes);
        await sleep(500);
      };

      /** On the page now: 'player', or the page's own 'embed'. */
      const look = async () => {
        const tab = await open('/plain');
        await sleep(900);
        const found = await tab.evaluate(() => {
          const { localName } = document.getElementById('movie')!;
          return window.Reflashed && localName !== 'embed' ? 'player' : localName;
        });
        await tab.close();
        return found;
      };

      await change({ off: { localhost: true } });
      expect(await look(), 'off on this site').toBe('embed');
      await change({ off: {} });
      expect(await look(), 'and on again').toBe('player');

      await change({ enabled: false });
      expect(await look(), 'off everywhere').toBe('embed');
      await change({ enabled: true });

      await change({ opts: { volume: 0.25 } });
      const tab = await open('/plain');
      await movieState(tab);
      expect(await tab.evaluate(() => (document.getElementById('movie') as MovieElement).volume)).toBe(0.25);
      await tab.close();
      await own.close();
    });
  });
}
