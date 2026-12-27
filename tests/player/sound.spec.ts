// Sound that must not stop: in a hidden tab, while the browser blocks it, and when its clock stands still.

import type { Page } from '@playwright/test';
import { chromiumWith } from '../lib/browser';
import { soundPage, type SoundReport } from '../lib/sound-spy';
import { expect, test } from '../lib/test';

const SECOND = 44_100;
const NO_GAP = 0.01;

const report = (page: Page) => page.evaluate(() => window.soundSpy.report());

/**
 * What happens from now on, until this many buffers have been scheduled and this many samples made: what the sound has
 * done, however long the machine takes for it.
 */
async function listen(page: Page, atLeast: { buffers?: number; samples?: number }): Promise<SoundReport> {
  const first = await report(page);
  const sum = { ...first, buffers: 0, gap: 0, frames: 0, samples: 0 };
  await expect
    .poll(
      async () => {
        const next = await report(page);
        sum.state = next.state;
        sum.buffers += next.buffers;
        sum.gap += next.gap;
        sum.frames = next.frames - first.frames;
        sum.samples = next.samples - first.samples;
        return sum.buffers >= (atLeast.buffers ?? 0) && sum.samples >= (atLeast.samples ?? 0);
      },
      { timeout: 30_000 },
    )
    .toBe(true);
  return sum;
}

test('no gaps, also in a hidden tab', async ({ page, server }) => {
  server.page('/sound', soundPage());
  await page.goto(server.url('/sound'));
  await expect.poll(async () => (await report(page)).buffers, { timeout: 45_000 }).toBeGreaterThan(10);

  expect((await listen(page, { samples: 2 * SECOND })).gap).toBeLessThan(NO_GAP);

  await page.evaluate(() => window.soundSpy.hidePage());
  const hidden = await listen(page, { samples: 3 * SECOND });
  expect(hidden.gap).toBeLessThan(NO_GAP);
  // about 10 a second there, however long the sound took
  const framesASecond = hidden.frames / (hidden.samples / SECOND);
  expect(framesASecond, 'the movie goes on').toBeGreaterThan(5);
  expect(framesASecond).toBeLessThan(15);

  await page.evaluate(() => window.soundSpy.showPage());
  expect((await listen(page, { samples: 2 * SECOND })).gap).toBeLessThan(NO_GAP);

  // with a clock that stands still the player goes by the page's: more than it can have had ahead still comes
  await page.evaluate(() => window.soundSpy.stopClock());
  await listen(page, { samples: 3 * SECOND });
});

test('no gaps while one picture takes longer to paint than there is sound ahead', async ({
  page,
  server,
}) => {
  server.page('/sound', soundPage('soundpaint.swf'));
  await page.goto(server.url('/sound'));
  await expect.poll(async () => (await report(page)).buffers, { timeout: 45_000 }).toBeGreaterThan(10);

  expect((await listen(page, { samples: 3 * SECOND })).gap).toBeLessThan(NO_GAP);
});

test.describe('blocked by the browser: goes on unheard, then is heard', () => {
  test.use({ ownBrowser: chromiumWith('--autoplay-policy=document-user-activation-required') });

  for (const [name, address, act] of [
    ['a click on the page', '/sound#tell', (page: Page) => page.mouse.click(600, 500)],
    ['a key', '/sound#tell', (page: Page) => page.keyboard.press('a')],
    ["a click outside the movie's frame", '/frame', (page: Page) => page.click('p')],
  ] as const) {
    test(name, async ({ page, server }) => {
      server.page('/sound', soundPage());
      server.page('/frame', '<p>page</p><iframe src="/sound#tell" width="400" height="300"></iframe>');

      // the page tells by itself: a script that Playwright runs counts as a user's click
      const reports: SoundReport[] = [];
      page.on('console', (message) => {
        const [, json] = /^sound (.*)/.exec(message.text()) ?? [];
        if (json) {
          reports.push(JSON.parse(json) as SoundReport);
        }
      });
      await page.goto(server.url(address));
      await expect.poll(() => reports.at(-1)?.samples ?? 0, { timeout: 45_000 }).toBeGreaterThan(0);

      // it goes on unheard: a second of sound more, none of it scheduled
      const first = reports.length - 1;
      const { samples } = reports[first];
      await expect.poll(() => reports.at(-1)!.samples - samples, { timeout: 30_000 }).toBeGreaterThan(SECOND);
      const unheard = reports.slice(first).map(({ state, buffers }) => `${state} ${buffers}`);
      expect(unheard).toEqual(unheard.map(() => 'suspended 0'));

      await act(page);
      const before = reports.length;
      const sinceAct = () => reports.slice(before + 1);
      await expect
        .poll(() => sinceAct().reduce((sum, { buffers }) => sum + buffers, 0), { timeout: 30_000 })
        .toBeGreaterThan(40);
      for (const heard of sinceAct()) {
        expect(heard.state).toBe('running');
        expect(heard.gap).toBeLessThan(NO_GAP);
      }
    });
  }
});
