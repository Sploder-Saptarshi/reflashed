// ExternalInterface on the test page. The movie calls eiReport() with its result and paints green
// (tests/movies/src/eitest.hx).

import type { Page } from '@playwright/test';
import { openMovie, stageState } from '../lib/stage';
import { expect, test } from '../lib/test';

const GREEN = [34, 170, 34, 255];

/** What the movies call on the page. */
interface MoviePage {
  /** What they reported. */
  reported: string[];
  eiReport(text: string): void;
  eiReady(): void;
  eiTest(value: unknown): unknown;
  eiSum(a: number, b: number, c: number): number;
  eiNoReturn(): void;
  eiThrow(): void;
  eiNs: { deep(value: number): number };
}

test.beforeEach(({ context }) =>
  context.addInitScript(() => {
    const reported: string[] = [];
    Object.assign(window, {
      reported,
      eiReport: (text) => void reported.push(text),
      eiReady: () => {},
      eiTest: (value) => value,
      eiSum: (a, b, c) => a + b + c,
      eiNoReturn: () => {},
      eiThrow: () => {
        throw new Error('thrown from page');
      },
      eiNs: { deep: (value) => value * 10 },
    } satisfies MoviePage);
  }),
);

const reports = async (page: Page) =>
  (await page.evaluate(() => (window as unknown as MoviePage).reported)).join('\n');

test('every kind of value goes to the page and back', async ({ page, server }) => {
  await openMovie(page, server, '/movies/eitest.swf');
  await expect.poll(() => reports(page), { timeout: 45_000 }).toContain('EITEST DONE 14/14');
  await expect.poll(async () => (await stageState(page)).pixel).toEqual(GREEN);
});
