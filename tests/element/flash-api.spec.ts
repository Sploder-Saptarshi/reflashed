// The plug-in's JavaScript methods and HTML parameters, over pageapi.swf: a movie of 200 x 100 and five frames, blue
// (51, 102, 153), with a red clip at its left.

import type { Page } from '@playwright/test';
import { addPlayer, colorAt, openPage } from '../lib/element';
import { expect, test } from '../lib/test';

const MOVIE = '/movies/pageapi.swf';
const RED = [255, 0, 0, 255];
const BLUE = [51, 102, 153, 255];

/** Calls a method of the element. */
const call = (page: Page, name: string, ...args: unknown[]): Promise<unknown> =>
  page.evaluate(
    ({ name, args }) => {
      const methods = window.movie as unknown as Record<string, (...args: unknown[]) => unknown>;
      return methods[name](...args);
    },
    { name, args },
  );

const expectVariable = (page: Page, name: string) => expect.poll(() => call(page, 'GetVariable', name));

test.beforeEach(async ({ page, server }) => {
  // The movie loads vars.txt: from beside the page, or beside itself with a base.
  server.on('/site/vars.txt', (_request, response) => response.end('from=page'));
  server.on('/movies/vars.txt', (_request, response) => response.end('from=swf'));
  await openPage(page, server);
});

test('variables', async ({ page }) => {
  await addPlayer(page, MOVIE);
  // the first frame sets it, which may come after the player says that it is ready
  await expectVariable(page, 'score').toBe('5');
  expect(await call(page, 'GetVariable', '/clip:_name')).toBe('clip');
  expect(await call(page, 'GetVariable', 'nothing')).toBeNull();

  await call(page, 'SetVariable', 'score', 'hé 42');
  expect(await call(page, 'GetVariable', 'score')).toBe('hé 42');
  await call(page, 'SetVariable', '/clip:inner', 7);
  expect(await call(page, 'GetVariable', '_root.clip.inner')).toBe('7');
});

test('the time line', async ({ page }) => {
  await addPlayer(page, MOVIE);
  const frame = (target = '/') => call(page, 'TCurrentFrame', target);
  await expect.poll(() => call(page, 'IsPlaying')).toBe(false);
  expect(await call(page, 'TotalFrames')).toBe(5);
  expect(await call(page, 'PercentLoaded')).toBe(100);
  expect(await frame()).toBe(0);
  expect(await call(page, 'TCurrentLabel', '/')).toBe('');

  await call(page, 'GotoFrame', 2);
  expect(await frame()).toBe(2);
  expect(await call(page, 'TCurrentLabel', '/'), 'the last label before it').toBe('second');
  await expectVariable(page, 'three').toBe('yes');
  await call(page, 'TGotoLabel', '/', 'second');
  expect(await frame()).toBe(1);
  expect(await call(page, 'TCurrentLabel', '/')).toBe('second');

  await call(page, 'Play');
  expect(await call(page, 'IsPlaying')).toBe(true);
  await expect.poll(() => call(page, 'IsPlaying'), 'to its end').toBe(false);
  expect(await frame()).toBe(4);
  await call(page, 'Rewind');
  expect([await frame(), await call(page, 'IsPlaying')]).toEqual([0, false]);
});

test("a clip's time line and properties", async ({ page }) => {
  await addPlayer(page, MOVIE);
  // the clip is there once the first frame has run
  await expectVariable(page, 'score').toBe('5');
  const frame = (target: string) => call(page, 'TCurrentFrame', target);
  await call(page, 'TGotoFrame', '/clip', 2);
  expect([await frame('/clip'), await frame('/')]).toEqual([2, 0]);
  await call(page, 'TCallLabel', '/clip', 'mid');
  expect([await call(page, 'GetVariable', 'midRan'), await frame('/clip')]).toEqual(['yes', 2]);
  await call(page, 'TPlay', '/clip');
  await expect.poll(() => frame('/clip')).toBe(0);
  await call(page, 'TStopPlay', '/clip');
  expect(await frame('/nobody')).toBe(-1);

  // 0: _x, 1: _y, 13: _name
  expect(await call(page, 'TGetProperty', '/clip', 0)).toBe('100');
  expect(await call(page, 'TGetPropertyAsNumber', '/clip', 1)).toBe(10);
  expect(await call(page, 'TGetProperty', '/clip', 13)).toBe('clip');
  await call(page, 'TSetProperty', '/clip', 0, 20);
  await expect.poll(() => colorAt(page, 45, 20)).toEqual(RED);
  expect(await call(page, 'TGetPropertyAsNumber', '/clip', 0)).toBe(20);
});

test('Zoom', async ({ page }) => {
  await addPlayer(page, MOVIE);
  // the red clip at the left is out of view while zoomed in
  const left = () => colorAt(page, 25, 50);
  await expect.poll(left).toEqual(RED);
  // below 100 zooms in, above it out again, 0 shows all
  for (const [percent, color] of [
    [50, BLUE],
    [200, RED],
    [50, BLUE],
    [0, RED],
  ] as const) {
    await call(page, 'Zoom', percent);
    await expect.poll(left, `Zoom(${percent})`).toEqual(color);
  }
});

test('LoadMovie, and methods on its level', async ({ page }) => {
  await addPlayer(page, MOVIE);
  // a page that calls as soon as the movie says that it is loaded: a call before that would be lost
  await page.evaluate(async (swf) => {
    while (window.movie.PercentLoaded() < 100) {
      await new Promise((done) => setTimeout(done));
    }

    window.movie.LoadMovie(1, swf);
  }, MOVIE);
  await expectVariable(page, '_level1.score').toBe('5');
  expect(await call(page, 'TCurrentFrame', '_level1')).toBe(0);
});

test('PercentLoaded says 100 for an ActionScript 3 movie too', async ({ page }) => {
  await addPlayer(page, '/movies/hover.swf');
  await expect.poll(() => call(page, 'PercentLoaded')).toBe(100);
});

test('base', async ({ page }) => {
  await addPlayer(page, MOVIE);
  await expectVariable(page, 'from').toBe('page');
  await addPlayer(page, MOVIE, { attributes: { base: '.' } });
  await expectVariable(page, 'from').toBe('swf');
  await addPlayer(page, MOVIE, { attributes: { base: '/movies/' } });
  await expectVariable(page, 'from').toBe('swf');
});

test('scale, salign and bgcolor', async ({ page }) => {
  await addPlayer(page, MOVIE, {
    attributes: { scale: 'noscale', salign: 'tl', bgcolor: '#ff00ff' },
    width: 400,
    height: 300,
  });
  const pink = [255, 0, 255, 255];
  await expect.poll(() => colorAt(page, 25, 50)).toEqual(RED);
  expect(await colorAt(page, 25, 150)).toEqual(pink);
  expect(await colorAt(page, 390, 290)).toEqual(pink);

  await addPlayer(page, MOVIE, { attributes: { scale: 'exactfit' }, height: 300 });
  await expect.poll(() => colorAt(page, 25, 290)).toEqual(RED);
  expect(await colorAt(page, 25, 5)).toEqual(RED);

  await addPlayer(page, MOVIE, { height: 300 });
  await expect.poll(() => colorAt(page, 25, 150)).toEqual(RED);
  expect(await colorAt(page, 25, 5)).toEqual(BLUE);
});

test('wmode=transparent', async ({ page }) => {
  await addPlayer(page, MOVIE, { attributes: { wmode: 'transparent', bgcolor: '#00ffff', id: 'clear' } });
  await expect.poll(() => colorAt(page, 25, 50)).toEqual(RED);
  expect(await colorAt(page, 190, 90)).toEqual([0, 0, 0, 0]);
});

test('quality and play', async ({ page }) => {
  await addPlayer(page, MOVIE, { attributes: { play: 'false', quality: 'low' } });
  await expectVariable(page, '_quality').toBe('LOW');
});

test('a movie loaded after destroy()', async ({ page }) => {
  await addPlayer(page, MOVIE);
  await page.evaluate(async (swf) => {
    window.movie.destroy();
    await window.movie.load(swf);
  }, MOVIE);
  await expectVariable(page, 'score').toBe('5');
});

test('an ActionScript 3 movie has some of them', async ({ page }) => {
  await page.evaluate(() => {
    const functions = window as unknown as Record<string, (value?: unknown) => unknown>;
    functions.eiTest = (value) => value;
    functions.eiReport = functions.eiReady = () => {};
  });
  await addPlayer(page, '/movies/eitest.swf');
  const frames = () => page.evaluate(() => window.movie.instance!.player.frames);
  await expect.poll(frames).toBeGreaterThan(1);
  await call(page, 'SetVariable', 'a', 1);
  expect(await call(page, 'GetVariable', 'a')).toBe('1');
  expect(await call(page, 'TotalFrames')).toBe(1);
  expect(await call(page, 'TGetProperty', '/', 0)).toBe('0');
  // none of the calls stops it
  const before = await frames();
  await expect.poll(frames).toBeGreaterThan(before + 5);
  expect(await page.evaluate(() => window.movie.isPlaying)).toBe(true);
});

test.describe('a dense display', () => {
  test.use({ deviceScaleFactor: 2 });

  let reports: string[];
  test.beforeEach(({ server }) => {
    reports = [];
    server.on('/site/report', (request, response) => {
      reports.push(new URL(request.url!, server.url('/')).searchParams.get('m')!);
      response.end();
    });
  });

  // resize.swf is noScale: it reports the stage's size and where it is clicked, and marks the bottom right corner
  test('the stage is in CSS pixels, drawn with all of the pixels', async ({ page }) => {
    await addPlayer(page, '/movies/resize.swf', { width: 400, height: 300 });
    await expect.poll(() => reports).toContain('RESIZE 400x300');
    await expect.poll(() => colorAt(page, 790, 590)).toEqual([255, 0, 255, 255]);

    await page.mouse.click(100, 50);
    await expect.poll(() => reports).toContain('DOWN 100,50');

    await page.evaluate(() => Object.assign(window.movie.style, { width: '300px', height: '200px' }));
    await expect.poll(() => reports).toContain('RESIZE 300x200');
  });

  test('the visitor zooms the page: drawn anew with the pixels there are now', async ({ page }) => {
    await addPlayer(page, '/movies/resize.swf', { width: 400, height: 300 });
    await expect.poll(() => colorAt(page, 790, 590)).toEqual([255, 0, 255, 255]);

    const zoom = async (deviceScaleFactor: number) => {
      const session = await page.context().newCDPSession(page);
      await session.send('Emulation.setDeviceMetricsOverride', {
        deviceScaleFactor,
        width: 1000,
        height: 700,
        mobile: false,
      });
    };
    await zoom(1);
    await expect.poll(() => colorAt(page, 395, 295)).toEqual([255, 0, 255, 255]);
    await expect.poll(() => colorAt(page, 375, 275)).toEqual([32, 32, 32, 255]);
    await zoom(3);
    await expect.poll(() => colorAt(page, 1190, 890)).toEqual([255, 0, 255, 255]);

    // the stage is as large as before, in the page's pixels
    await page.mouse.click(100, 50);
    await expect.poll(() => reports).toContain('DOWN 100,50');
  });
});

// the player starts on an ordinary display: what it learns then must not stay
test('zoomed in or out after the start on an ordinary display, the stage keeps its size', async ({
  page,
  server,
}) => {
  const reports: string[] = [];
  server.on('/site/report', (request, response) => {
    reports.push(new URL(request.url!, server.url('/')).searchParams.get('m')!);
    response.end();
  });
  await addPlayer(page, '/movies/resize.swf', { width: 400, height: 300 });
  await expect.poll(() => reports).toContain('RESIZE 400x300');

  const session = await page.context().newCDPSession(page);
  for (const deviceScaleFactor of [2, 0.5, 1.5]) {
    await session.send('Emulation.setDeviceMetricsOverride', {
      deviceScaleFactor,
      width: 1000,
      height: 700,
      mobile: false,
    });
    // magenta: the movie's bottom right corner, in that of the canvas, which has one pixel to a CSS pixel at the least
    const corner = [395, 295].map((x) => Math.floor(x * Math.max(1, deviceScaleFactor)));
    await expect
      .poll(() => colorAt(page, corner[0], corner[1]), `at ${deviceScaleFactor}`)
      .toEqual([255, 0, 255, 255]);
    await page.mouse.click(100, 50);
    await expect.poll(() => reports.at(-1)).toBe('DOWN 100,50');
    // a new size is told in the page's pixels
    await page.evaluate(() => Object.assign(window.movie.style, { width: '300px' }));
    await expect.poll(() => reports).toContain('RESIZE 300x300');
    await page.evaluate(() => Object.assign(window.movie.style, { width: '400px' }));
    await expect.poll(() => reports.at(-1)).toBe('RESIZE 400x300');
    reports.length = 0;
  }
});
