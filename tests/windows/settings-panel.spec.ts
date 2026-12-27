// The Settings panel does what Flash Player's does, over settings.swf, which opens it, stores
// SharedObjects and reports its own mouse and key events.

import type { SettingsRecord } from '../../src/settings/record';
import { Button, GUARD, openWithPanel, type MovieWithPanel, TABS } from '../lib/settings-panel';
import { expect, test } from '../lib/test';
import type { TestServer } from '../lib/server';
import type { Page } from '@playwright/test';

test.use({ viewport: { width: 700, height: 500 } });

const open = (page: Page, server: TestServer, options = {}) =>
  openWithPanel(page, server, '/movies/settings.swf', 'mic', options);

const record = ({ page }: MovieWithPanel): Promise<SettingsRecord> =>
  page.evaluate(() => window.FlashSettings!.get());
const sitesRecord = async (movie: MovieWithPanel) => (await record(movie)).domains.localhost ?? {};
const privacy = ({ page }: MovieWithPanel) => page.evaluate(() => window.FlashSettings!.privacy());

test('opens for the movie and takes its input', async ({ page, server }) => {
  const movie = await open(page, server);
  const { call, panel } = movie;
  expect(await call('mic'), 'no microphone').toBe('null');

  let got = '';
  const input = async () => (got += await call('take'));
  // the movie has the keyboard when the panel comes
  await page.mouse.click(20, 20);
  await page.keyboard.press('b');
  await expect.poll(input).toBe('down key66 ');
  got = '';

  expect(await call('show', 'privacy')).toBe('ok');
  await panel.waitUntilOpen();
  expect(await panel.position(), 'in the middle, at whole pixels').toEqual([167, 131]);
  expect((await record(movie)).player.panel).toBe(TABS.privacy.panel);

  await page.keyboard.press('a');
  await page.mouse.click(20, 20);
  await page.keyboard.press('Escape');
  // the panel's buttons take no click before then
  await page.waitForTimeout(GUARD);
  expect(await panel.position(), 'it stays open').not.toBeNull();
  await panel.click(Button.Close);
  await panel.waitUntilClosed();

  await page.mouse.click(20, 20);
  // this click, and nothing of what came while the panel was open
  await expect.poll(input).toBe('down ');
});

test('its tabs', async ({ page, server }) => {
  const movie = await open(page, server);
  const { call, panel } = movie;
  await call('show', 'privacy');
  await panel.waitUntilOpen();
  // the panel's buttons take no click before then
  await page.waitForTimeout(GUARD);

  for (const [name, { panel: number }] of Object.entries(TABS)) {
    await panel.clickTab(name as keyof typeof TABS);
    expect((await record(movie)).player.panel, name).toBe(number);
  }

  await panel.click(Button.Close);
  await panel.waitUntilClosed();
  await call('show', 'default');
  await panel.waitUntilOpen();
  expect((await record(movie)).player.panel, 'the tab last shown').toBe(TABS.camera.panel);
});

test('Allow, Remember and Deny', async ({ page, server }) => {
  const movie = await open(page, server);
  const { call, panel } = movie;
  expect(await privacy(movie)).toBe('ask');

  await call('show', 'privacy');
  await panel.waitUntilOpen();
  // the panel's buttons take no click before then
  await page.waitForTimeout(GUARD);

  await panel.click(Button.Allow);
  expect(await privacy(movie)).toBe('allow');
  await panel.click(Button.Remember);
  expect(await sitesRecord(movie)).toMatchObject({ always: true, allow: true });
  await panel.click(Button.Deny);
  expect(await privacy(movie)).toBe('deny');
});

test('storage: above 100 KB it asks', async ({ page, server }) => {
  const movie = await open(page, server);
  const { call, panel } = movie;
  expect(await call('write', 'a', 5000)).toBe('flushed');

  expect(await call('write', 'b', 200_000)).toBe('pending');
  await panel.answer(Button.DenyStorage);
  expect(await call('take')).toMatch(/SharedObject.Flush.Failed/);
  expect((await sitesRecord(movie)).klimit).toBe(100);

  expect(await call('write', 'c', 200_000)).toBe('pending');
  await panel.answer(Button.AllowStorage);
  expect(await call('take')).toMatch(/SharedObject.Flush.Success/);
  expect((await sitesRecord(movie)).klimit, 'no limit').toBe(-2);
  expect(await call('write', 'd', 300_000)).toBe('flushed');
});

test('storage: Deny in the panel deletes what there is', async ({ page, server }) => {
  const movie = await open(page, server);
  const { call, panel } = movie;
  expect(await call('write', 'a', 5000)).toBe('flushed');
  await call('show', 'localStorage');
  await panel.waitUntilOpen();

  await panel.click(Button.NeverStore);
  expect((await sitesRecord(movie)).klimit, 'not in the first second').not.toBe(-1);
  // the panel's buttons take no click before then
  await page.waitForTimeout(GUARD);
  await panel.click(Button.NeverStore);
  expect((await sitesRecord(movie)).klimit).toBe(-1);

  await panel.click(Button.Close);
  await panel.waitUntilClosed();
  expect(await page.evaluate(() => window.FlashSettings!.used('localhost')[1])).toBe(0);
  expect(await call('write', 'e', 100)).toMatch(/Error #2130/);
});

test('a player too small for the panel', async ({ page, server }) => {
  const movie = await open(page, server, { width: 200, height: 130 });
  const { call, panel } = movie;
  await call('show', 'privacy');
  // nothing opens, and nothing says so: longer than the panel takes to come
  await page.waitForTimeout(1500);
  expect(await panel.position()).toBeNull();

  // what it cannot ask is refused
  expect(await call('write', 'b', 200_000)).toBe('pending');
  let got = '';
  await expect.poll(async () => (got += await call('take'))).toBe('SharedObject.Flush.Failed ');
  expect((await sitesRecord(movie)).klimit).toBeUndefined();
});
