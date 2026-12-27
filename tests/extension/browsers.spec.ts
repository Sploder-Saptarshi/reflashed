// The extension in every browser it is made for: Chromium, and those whose program is named by FIREFOX, FIREFOX115 and
// CHROME95. `npm run build:extension` first.

import { expect, test } from '@playwright/test';
import type { Settings } from '../../src/options-page/settings';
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
  // the page sets window.Reflashed for its config before the player's script has made the list
  const player = window.Reflashed?.players?.[0];
  return `${player?.state} ${player?.instance?.player.error}`;
};

/** Null until the movie has played a while, by when a JIT has compiled what it runs; then its error, or ''. */
const errorAfterAWhile = () => {
  const player = window.Reflashed?.players?.[0]?.instance?.player;
  return player && (player.error || player.frames > 90) ? (player.error ?? '') : null;
};

for (const { name, missing, start } of BROWSERS) {
  test.describe(name, () => {
    // one browser for them all
    test.describe.configure({ mode: 'default' });
    test.skip(!start, missing);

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
      // the others play it in a frame of the extension's
      const error = () =>
        name === 'Chromium' ? tab.evaluate(errorAfterAWhile) : tab.evaluateInFrame(errorAfterAWhile);
      await expect.poll(error, { timeout: 45_000 }).not.toBeNull();
      expect(await error()).toBe('');

      await tab.close();
    });

    // where the page forbids WebAssembly the movie is in a frame of the extension's: only Firefox's way
    test.describe('the frame of a strict Content-Security-Policy', () => {
      test.skip(!name.startsWith('Firefox'), 'this browser lets the extension compile for the page');

      const openFramed = async () => {
        const tab = await open('/csp');
        expect(await movieState(tab)).toBe('running');
        return tab;
      };
      const frames = (tab: Tab) =>
        tab.evaluate(() => document.getElementById('movie')!.shadowRoot!.querySelectorAll('iframe').length);

      test('destroy() takes it away', async () => {
        const tab = await openFramed();
        expect(await frames(tab)).toBe(1);
        await tab.evaluate(() => (document.getElementById('movie') as MovieElement).destroy());
        expect(await frames(tab)).toBe(0);
        await tab.close();
      });

      test('another movie takes its place', async () => {
        const tab = await openFramed();
        await tab.evaluate(() => {
          document.getElementById('movie')!.setAttribute('src', '/movies/pageapi.swf');
        });
        expect(await movieState(tab)).toBe('running');
        expect(await frames(tab)).toBe(1);
        await tab.close();
      });

      // the next call comes while the frame's address is asked for, or while the frame loads
      for (const moment of ['asked for', 'loading']) {
        for (const next of ['destroy()', 'load()']) {
          test(`${next} while the frame is ${moment}`, async () => {
            const tab = await openFramed();
            const state = await tab.evaluate(
              async (moment: string, next: string) => {
                const player = document.getElementById('movie') as MovieElement;
                const movie = '/movies/st3dtri60.swf';
                player.destroy();

                let second: Promise<unknown> | undefined;
                let done = false;
                const interrupt = () => {
                  if (!done) {
                    done = true;
                    if (next === 'destroy()') {
                      player.destroy();
                    } else {
                      second = player.load('/movies/pageapi.swf');
                    }
                  }
                };
                if (moment === 'loading') {
                  const stage = player.shadowRoot!.querySelector('.stage')!;
                  new MutationObserver(interrupt).observe(stage, { childList: true });
                } else {
                  // an option that is read for the frame only, just before its address is asked for
                  const option = player.option;
                  player.option = (key: Parameters<typeof option>[0]) => {
                    if (key === 'gamepad') {
                      queueMicrotask(interrupt);
                    }

                    return option.call(player, key);
                  };
                }

                await player.load(movie);
                await second;
                return player.state;
              },
              moment,
              next,
            );
            expect(state).toBe(next === 'destroy()' ? 'idle' : 'running');
            expect(await frames(tab)).toBe(next === 'destroy()' ? 0 : 1);
            await tab.close();
          });
        }
      }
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
      // the menu comes from the movie, which has to have started
      await expect
        .poll(() =>
          tab.evaluate(() => (document.getElementById('movie') as MovieElement).instance?.player.frames ?? 0),
        )
        .toBeGreaterThan(1);

      // counted now: looking through the tabs later would take the focus from this one, and the menu with it
      const optionsPages = async () =>
        (await browser.tabs()).filter((url) => url.endsWith('/options.html')).length;
      const before = await optionsPages();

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

      await expect.poll(optionsPages).toBe(before + 1);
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
      // the extension acts on a change a moment later: each look() below is repeated until it has
      const change = (changes: Partial<Settings>) =>
        own.evaluate((changes) => chrome.storage.sync.set(changes), changes);

      /** On the page now: 'player', or the page's own 'embed'. */
      const look = async () => {
        const tab = await open('/plain');
        // set by the page's own script, which runs after the extension's, if it has any there
        const isOn = await tab.evaluate(() => !!(window as unknown as { plugin?: string }).plugin);
        if (isOn) {
          await expect
            .poll(() => tab.evaluate(() => document.getElementById('movie')!.localName))
            .not.toBe('embed');
        }

        await tab.close();
        return isOn ? 'player' : 'embed';
      };

      await change({ off: { localhost: true } });
      await expect.poll(look, 'off on this site').toBe('embed');
      await change({ off: {} });
      await expect.poll(look, 'and on again').toBe('player');

      await change({ enabled: false });
      await expect.poll(look, 'off everywhere').toBe('embed');
      await change({ enabled: true });
      await expect.poll(look, 'on everywhere again').toBe('player');

      await change({ opts: { volume: 0.25 } });
      const tab = await open('/plain');
      await movieState(tab);
      expect(await tab.evaluate(() => (document.getElementById('movie') as MovieElement).volume)).toBe(0.25);
      await tab.close();
      await own.close();
    });
  });
}
