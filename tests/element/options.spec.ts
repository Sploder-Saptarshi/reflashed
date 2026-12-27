// Options of the page that the player itself must get.

import { addPlayer, openPage } from '../lib/element';
import { expect, test } from '../lib/test';

const MOVIE = '/movies/pageapi.swf';

test.beforeEach(({ page, server }) => openPage(page, server, { address: '/movies/' }));

test('flashVars, urlRewrites and volume', async ({ page, server }) => {
  const requests: string[] = [];
  server.on('/movies/other.txt', (request, response) => {
    requests.push(request.url!);
    response.end('from=other');
  });
  await page.evaluate(async (swf) => {
    window.movie = window.Reflashed!.createPlayer();
    document.body.append(window.movie);
    await window.movie.load(swf, {
      config: {
        flashVars: { a: 'x y', score: 9 },
        urlRewrites: [[/vars\.txt$/, 'other.txt?1']],
        volume: 0.5,
      },
    });
  }, MOVIE);

  await expect.poll(() => page.evaluate(() => window.movie.GetVariable('from'))).toBe('other');
  expect(requests).toEqual(['/movies/other.txt?1']);
  expect(await page.evaluate(() => [window.movie.GetVariable('a'), window.movie.volume])).toEqual([
    'x y',
    0.5,
  ]);
});

test('fetch: gets what the movie loads', async ({ page }) => {
  await page.evaluate(async (swf) => {
    const asked: string[] = [];
    Object.assign(window, { asked });
    window.movie = window.Reflashed!.createPlayer();
    document.body.append(window.movie);
    await window.movie.load(swf, {
      config: {
        fetch: (url, init) => {
          asked.push(url.replace(/.*\//, ''));
          return url.endsWith('vars.txt') ? Promise.resolve(new Response('from=fetch')) : fetch(url, init);
        },
      },
    });
  }, MOVIE);

  await expect.poll(() => page.evaluate(() => window.movie.GetVariable('from'))).toBe('fetch');
  expect(await page.evaluate(() => (window as unknown as { asked: string[] }).asked)).toContain('vars.txt');
});

test('scriptSeconds and scriptStuck answer whether a long script ends', async ({ page }) => {
  /** The player asks each time a script has run for 15 seconds more. */
  const ask = () =>
    page.evaluate(() => {
      const { host_kill_script } = window.movie.instance!.player.host.imports.env;
      return Number((host_kill_script as () => number)());
    });

  await addPlayer(page, MOVIE, { config: { scriptSeconds: 40 } });
  expect([await ask(), await ask(), await ask()], 'after 15, 30 and 45 seconds').toEqual([0, 0, 1]);
  await addPlayer(page, MOVIE, { config: { scriptStuck: 'stop' } });
  expect(await ask()).toBe(1);
  await addPlayer(page, MOVIE, { config: { scriptStuck: 'continue' } });
  expect(await ask()).toBe(0);
});

// What pages in the wild do to the browser's own functions
test('plays where the page has replaced Array.from, as Prototype.js does (kongregate.com)', async ({
  page,
}) => {
  await page.evaluate(() => {
    Array.from = (list: ArrayLike<unknown>) => {
      const copy = new Array(list.length || 0);
      for (let i = copy.length; i--;) {
        copy[i] = list[i];
      }
      return copy;
    };
  });
  await addPlayer(page, MOVIE);
});

test('plays where localStorage is a Proxy without a length (flashlegacy.com)', async ({ page }) => {
  const key = 'reflashed:so:/Documents/#SharedObjects/x/y.sol';
  await page.evaluate((key) => {
    localStorage.setItem(key, btoa('kept'));
    const asked: unknown[] = [];
    const value = new Proxy(localStorage, {
      get(store, name, receiver) {
        const own = store[name as string] as unknown;
        return typeof own === 'function'
          ? (...args: unknown[]) => {
              asked.push(args[0]);
              return Reflect.apply(own, store, args);
            }
          : Reflect.get(store, name, receiver);
      },
    });
    Object.defineProperty(window, 'localStorage', { value });
    Object.assign(window, { asked });
  }, key);
  await addPlayer(page, MOVIE);
  expect(await page.evaluate(() => (window as unknown as { asked: string[] }).asked)).toContain(key);
});

test('an attribute with malformed JSON is ignored, with one warning', async ({ page }) => {
  const warnings: string[] = [];
  page.on('console', (message) => {
    if (message.type() === 'warning') {
      warnings.push(message.text());
    }
  });
  await addPlayer(page, MOVIE, { attributes: { 'url-rewrites': '[oops', fonts: '{' } });
  expect(await page.evaluate(() => window.movie.option('urlRewrites'))).toBe(null);
  expect(warnings.filter((text) => text.includes('url-rewrites'))).toHaveLength(1);
});
