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
    window.movie = window.Reflashed!.createPlayer!() as typeof window.movie;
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
    window.movie = window.Reflashed!.createPlayer!() as typeof window.movie;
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
