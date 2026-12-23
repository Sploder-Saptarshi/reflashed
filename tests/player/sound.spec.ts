// Sound that must not stop: in a hidden tab, while the browser blocks it, and when its clock stands still.

import type { Page } from '@playwright/test';
import { chromiumWith } from '../lib/browser';
import { SOUND_PAGE, type SoundReport } from '../lib/sound-spy';
import { expect, test } from '../lib/test';

const SECOND = 44_100;
const NO_GAP = 0.01;

const report = (page: Page) => page.evaluate(() => window.soundSpy.report());

/** What happens from now on, for so long. */
async function listen(page: Page, milliseconds: number): Promise<SoundReport> {
  const before = await report(page);
  await page.waitForTimeout(milliseconds);
  const after = await report(page);
  return { ...after, frames: after.frames - before.frames, samples: after.samples - before.samples };
}

test('no gaps, also in a hidden tab', async ({ page, server }) => {
  server.page('/sound', SOUND_PAGE);
  await page.goto(server.url('/sound'));
  await expect.poll(async () => (await report(page)).buffers, { timeout: 45_000 }).toBeGreaterThan(10);

  const shown = await listen(page, 2000);
  expect(shown.buffers).toBeGreaterThan(60);
  expect(shown.gap).toBeLessThan(NO_GAP);

  await page.evaluate(() => window.soundSpy.hidePage());
  const hidden = await listen(page, 3000);
  expect(hidden.buffers).toBeGreaterThan(100);
  expect(hidden.gap).toBeLessThan(NO_GAP);
  // about 10 a second there
  expect(hidden.frames, 'the movie goes on').toBeGreaterThanOrEqual(15);
  expect(hidden.frames).toBeLessThanOrEqual(40);

  await page.evaluate(() => window.soundSpy.showPage());
  const again = await listen(page, 1500);
  expect(again.buffers).toBeGreaterThan(40);
  expect(again.gap).toBeLessThan(NO_GAP);

  await page.evaluate(() => window.soundSpy.stopClock());
  await page.waitForTimeout(1500);
  expect((await listen(page, 1500)).samples, 'with a clock that stands still').toBeGreaterThan(SECOND);
});

test.describe('blocked by the browser: goes on unheard, then is heard', () => {
  test.use({ ownBrowser: chromiumWith('--autoplay-policy=document-user-activation-required') });

  for (const [name, address, act] of [
    ['a click on the page', '/sound#tell', (page: Page) => page.mouse.click(600, 500)],
    ['a key', '/sound#tell', (page: Page) => page.keyboard.press('a')],
    ["a click outside the movie's frame", '/frame', (page: Page) => page.click('p')],
  ] as const) {
    test(name, async ({ page, server }) => {
      server.page('/sound', SOUND_PAGE);
      server.page('/frame', '<p>page</p><iframe src="/sound#tell" width="400" height="300"></iframe>');

      // the page tells by itself: a script that Playwright runs counts as a user's click
      const reports: SoundReport[] = [];
      page.on('console', (message) => {
        const [, json] = /^sound (.*)/.exec(message.text()) ?? [];
        if (json) {
          reports.push(JSON.parse(json) as SoundReport);
        }
      });
      const nextReport = async (skip = 0) => {
        const count = reports.length + skip;
        await expect.poll(() => reports.length, { timeout: 15_000 }).toBeGreaterThan(count);
        return reports[count];
      };

      await page.goto(server.url(address));
      await expect.poll(() => reports.at(-1)?.samples ?? 0, { timeout: 45_000 }).toBeGreaterThan(0);

      const { samples } = reports.at(-1)!;
      const blocked = await nextReport();
      expect(blocked).toMatchObject({ state: 'suspended', buffers: 0 });
      expect(blocked.samples - samples).toBeGreaterThan(SECOND);

      await act(page);
      const heard = await nextReport(1);
      expect(heard.state).toBe('running');
      expect(heard.buffers).toBeGreaterThan(40);
      expect(heard.gap).toBeLessThan(NO_GAP);
    });
  }
});
