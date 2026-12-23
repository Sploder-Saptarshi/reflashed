// ExternalInterface and LocalConnection on the test page. The movies call eiReport() with their result and paint green
// (tests/movies/src/eitest.hx, lctest.hx).

import type { Page } from '@playwright/test';
import { fromRoot } from '../../scripts/paths';
import { openMovie, stageState } from '../lib/stage';
import { expect, test } from '../lib/test';

const GREEN = [34, 170, 34, 255];

declare global {
  interface Window {
    /** tests/pages/eitest_init.js: what the movies reported. */
    eiLog: string[];
  }
}

test.beforeEach(({ context }) => context.addInitScript({ path: fromRoot('tests/pages/eitest_init.js') }));

const reports = async (page: Page) => (await page.evaluate(() => window.eiLog)).join('\n');

test('every kind of value goes to the page and back', async ({ page, server }) => {
  await openMovie(page, server, '/movies/eitest.swf');
  await expect.poll(() => reports(page), { timeout: 45_000 }).toContain('EITEST DONE 14/14');
  await expect.poll(async () => (await stageState(page)).pixel).toEqual(GREEN);
});

test('LocalConnection within a movie', async ({ page, server }) => {
  await openMovie(page, server, '/movies/lctest.swf');
  await expect.poll(() => reports(page), { timeout: 45_000 }).toContain('LCTEST both got=1 status=status;');
  await expect.poll(async () => (await stageState(page)).pixel).toEqual(GREEN);
});

test('LocalConnection between two tabs', async ({ page, context, server }) => {
  const sender = await context.newPage();
  // the receiver listens before the sender starts
  await openMovie(page, server, '/movies/lctest.swf', { flashvars: 'role=recv' });
  await page.waitForFunction(() => (window.player?.frames ?? 0) > 2, null, { timeout: 45_000 });
  await openMovie(sender, server, '/movies/lctest.swf', { flashvars: 'role=send' });

  await expect.poll(() => reports(page), { timeout: 45_000 }).toContain('LCTEST recv recv hi 7 2');
  await expect.poll(() => reports(sender), { timeout: 45_000 }).toContain('status=status;');
});
