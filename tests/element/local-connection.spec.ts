// LocalConnection between movies: lctest.swf?role=recv connects, ?role=send sends to it, and both report after 4
// seconds.

import type { Page } from '@playwright/test';
import { colorAt, openPage } from '../lib/element';
import { expect, test } from '../lib/test';

const addMovie = (page: Page, role: string) =>
  page.evaluate(async (role) => {
    const element = document.createElement('reflashed-player') as typeof window.movie;
    window.movie ??= element;
    element.style.cssText = 'display: block; width: 320px; height: 240px';
    document.body.append(element);
    await element.load(`/movies/lctest.swf?role=${role}`);
  }, role);

/** What the page's movies report. */
async function openReporting(page: Page, ...rest: [Parameters<typeof openPage>[1], string]) {
  const reports: string[] = [];
  await page.exposeFunction('eiReport', (text: string) => {
    reports.push(text);
  });
  await openPage(page, rest[0], { address: rest[1] });
  await page.evaluate(() => {
    const functions = window as unknown as Record<string, (value?: unknown) => unknown>;
    functions.eiTest = (value) => value;
    functions.eiReady = () => {};
  });
  return () => reports.join(' | ');
}

const PATIENCE = { timeout: 25_000 };

test('in one page', async ({ page, server }) => {
  const reports = await openReporting(page, server, '/page');
  await addMovie(page, 'recv');
  // it connects in its first frame; the sender sends a while after its own start
  await page.waitForFunction(() => window.movie.instance!.player.frames > 1);
  await addMovie(page, 'send');

  await expect.poll(reports, PATIENCE).toMatch(/LCTEST recv recv hi 7 2/);
  await expect.poll(reports, PATIENCE).toMatch(/LCTEST recv got=1/);
  await expect.poll(reports, PATIENCE).toMatch(/LCTEST send got=0 status=status;/);
  const [red, green] = await colorAt(page);
  expect(green, 'the receiver is green').toBeGreaterThan(150);
  expect(red).toBeLessThan(80);
});

test('in two tabs', async ({ page, context, server }) => {
  const received = await openReporting(page, server, '/receiver');
  const other = await context.newPage();
  const sent = await openReporting(other, server, '/sender');
  await addMovie(page, 'recv');
  await addMovie(other, 'send');

  await expect.poll(received, PATIENCE).toMatch(/LCTEST recv recv hi 7 2/);
  await expect.poll(sent, PATIENCE).toMatch(/LCTEST send got=0 status=status;/);
});

test('a movie with itself', async ({ page, server }) => {
  const reports = await openReporting(page, server, '/page');
  await addMovie(page, 'both');
  await expect.poll(reports, PATIENCE).toMatch(/got=1 status=status/);
});

test('nobody listens', async ({ page, server }) => {
  const reports = await openReporting(page, server, '/page');
  await addMovie(page, 'send');
  await expect.poll(reports, PATIENCE).toMatch(/got=0 status=error/);
});
