// Global Settings on a site that brings the player itself, with no extension.

import { readFileSync } from 'node:fs';
import { fromRoot } from '../../scripts/paths';
import type { Page } from '@playwright/test';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { Dialogs, settled } from '../lib/dialogs';
import type { TestServer } from '../lib/server';
import { Button, GUARD, SettingsPanel } from '../lib/settings-panel';
import { expect, test } from '../lib/test';

test.use({ viewport: { width: 640, height: 460 } });

const PAGE = `<!DOCTYPE html>
<script>window.Reflashed = { config: { autoplay: 'on', volume: 0.9, quality: 'low' } };</script>
<script src="/reflashed.js"></script>
<embed id="movie" src="/movies/pageapi.swf" width="560" height="380">`;

const TITLE = 'Reflashed Global Settings';

async function open(page: Page, server: TestServer): Promise<Dialogs> {
  server.page('/page', PAGE);
  await page.goto(server.url('/page'));
  // the context menu is the movie's: it has to have run
  await page.waitForFunction(
    () => {
      const { state, instance } = document.getElementById('movie') as ReflashedPlayer;
      return state === 'running' && instance!.player.frames > 1;
    },
    null,
    { timeout: 45_000 },
  );
  return new Dialogs(page);
}

async function chooseInMenu(page: Page, item: string): Promise<void> {
  await page.mouse.click(200, 150, { button: 'right' });
  await page.getByRole('menuitem').getByText(item, { exact: true }).click();
}

async function openGlobalSettings(page: Page, dialogs: Dialogs): Promise<void> {
  await chooseInMenu(page, 'Global Settings...');
  await expect(dialogs.title).toHaveText(TITLE);
  await settled(page);
}

/** What the movie's element goes by. */
const options = (page: Page) =>
  page.evaluate(() => {
    const movie = document.getElementById('movie') as ReflashedPlayer;
    return {
      volume: movie.option('volume'),
      quality: movie.option('quality'),
      hwVideo: movie.option('hwVideo'),
      storage: movie.option('storage'),
      camera: movie.option('camera'),
      showLoading: movie.option('showLoading'),
      socketProxy: movie.option('socketProxy'),
    };
  });

const choose = (page: Page, option: string, label: string) =>
  page.locator(`[data-opt=${option}]`).selectOption({ label });

test("what is chosen goes before the page's options, and stays", async ({ page, context, server }) => {
  let dialogs = await open(page, server);
  expect(await options(page), 'the page decides').toMatchObject({ volume: 0.9, quality: 'low' });

  await openGlobalSettings(page, dialogs);
  expect(context.pages(), 'no new tab').toHaveLength(1);
  await choose(page, 'volume', '25%');
  await choose(page, 'quality', 'high');
  await choose(page, 'hwVideo', 'off');
  await choose(page, 'showLoading', 'hide');
  await page.getByRole('tab', { name: 'Privacy' }).click();
  const proxy = page.locator('[data-opt=socketProxy]');
  await proxy.fill('ws://127.0.0.1:8181/{host}/{port}');
  await proxy.blur();
  await choose(page, 'storage', 'never');
  await choose(page, 'camera', 'never');
  await dialogs.ok.click();
  expect(await dialogs.isOpen()).toBe(false);

  dialogs = await open(page, server);
  expect(await options(page)).toEqual({
    showLoading: false,
    socketProxy: 'ws://127.0.0.1:8181/{host}/{port}',
    volume: 0.25,
    quality: 'high',
    hwVideo: false,
    storage: 'deny',
    camera: 'deny',
  });

  await openGlobalSettings(page, dialogs);
  await expect(page.locator('[data-opt=volume] option:checked')).toHaveText('25%');
  await choose(page, 'volume', 'as the site asks');
  await page.keyboard.press('Escape');
  await open(page, server);
  expect(await options(page)).toMatchObject({ volume: 0.9 });
});

test("has the settings of the extension's page", async ({ page, server }) => {
  const settings = () =>
    [
      ...document.querySelectorAll('[data-opt]'),
      ...(document.getElementById('flash-settings-host')?.shadowRoot?.querySelectorAll('[data-opt]') ?? []),
    ]
      .map((field) => ({
        name: (field as HTMLElement).dataset.opt!,
        // the first leaves it to the site, or is the default: each has its own words for that
        choices: [...field.querySelectorAll('option')].slice(1).map((option) => option.textContent),
      }))
      .sort((a, b) => a.name.localeCompare(b.name));

  await page.setContent(readFileSync(fromRoot('extension/src/options.html'), 'utf8'));
  const extension = await page.evaluate(settings);
  expect(extension.length).toBeGreaterThan(8);

  await openGlobalSettings(page, await open(page, server));
  const own = await page.evaluate(settings);
  expect(own.map(({ name }) => name)).toEqual(extension.map(({ name }) => name));
  for (const [i, { name, choices }] of extension.entries()) {
    if (name === 'siteWindowColor') {
      expect(own[i].choices).toHaveLength(choices.length); // it speaks of one site, not of all
    } else {
      expect(own[i].choices, name).toEqual(expect.arrayContaining(choices));
    }
  }
});

test('every tab has room for what is in it', async ({ page, server }) => {
  await openGlobalSettings(page, await open(page, server));
  const heights = new Set<number>();
  for (const name of ['Playing', 'Looks', 'Privacy', 'Stored Data']) {
    await page.getByRole('tab', { name }).click();
    const panel = page.getByRole('tabpanel');
    await expect(panel).toHaveCount(1);
    const { room, height } = await panel.evaluate((element) => {
      const { bottom, height } = element.getBoundingClientRect();
      return { room: bottom - element.lastElementChild!.getBoundingClientRect().bottom, height };
    });
    // a height in pixels had cut the margin below the last row off
    expect(room, name).toBeGreaterThan(8);
    heights.add(height);
  }

  // the fullest tab gives the window its height, so that it does not jump from one to another
  expect(heights.size).toBe(1);
});

test("the window color, also in place of the site's", async ({ page, server }) => {
  const color = () =>
    page.evaluate(() => (document.getElementById('movie') as ReflashedPlayer).option('windowColor'));
  const setSiteColor = () =>
    page.evaluate(() => {
      window.Reflashed!.config.windowColor = '#2fb45c';
    });

  await openGlobalSettings(page, await open(page, server));
  await page.getByRole('tab', { name: 'Looks' }).click();
  await choose(page, 'windowColor', 'Ruby');
  await open(page, server);
  expect(await color()).toBe('#ce0f0f');
  await setSiteColor();
  expect(await color()).toBe('#2fb45c');

  await openGlobalSettings(page, new Dialogs(page));
  await page.getByRole('tab', { name: 'Looks' }).click();
  await choose(page, 'siteWindowColor', 'use mine');
  await open(page, server);
  await setSiteColor();
  expect(await color()).toBe('#ce0f0f');
});

test('stored data', async ({ page, server }) => {
  const dialogs = await open(page, server);
  await page.evaluate(() => {
    const folder = 'reflashed:so:/Documents/#SharedObjects/ABCDEFGH/';
    localStorage.setItem(`${folder}#localhost/game.swf/save.sol`, 'A'.repeat(40_000));
    localStorage.setItem(`${folder}cdn.example.com/a.sol`, 'A'.repeat(4000));
    localStorage.setItem('mine', 'x');
  });
  const keptKeys = () =>
    page.evaluate(() =>
      Object.keys(localStorage)
        .filter((key) => key === 'mine' || key.endsWith('.sol'))
        .map((key) => key.replace(/.*\//, ''))
        .sort(),
    );

  await openGlobalSettings(page, dialogs);
  await page.getByRole('tab', { name: 'Stored Data' }).click();
  const sites = page.locator('.fs-site');
  const rows = () =>
    sites.evaluateAll((elements) =>
      elements.map(({ children }) => `${children[0].textContent} ${children[1].textContent}`),
    );
  expect(await rows()).toEqual(['cdn.example.com 2.9 KB', 'localhost 29 KB']);

  await test.step('the camera for one site', async () => {
    await sites.first().getByRole('combobox').selectOption('deny');
    const answers = await page.evaluate(() => [
      window.FlashSettings!.privacy('https://cdn.example.com/x.swf'),
      window.FlashSettings!.privacy(),
    ]);
    expect(answers).toEqual(['deny', 'ask']);
  });

  await test.step('two clicks delete a site', async () => {
    const deleteSite = sites.last().getByRole('button');
    await deleteSite.click();
    await expect(sites).toHaveCount(2);
    await deleteSite.click();
    await expect(sites).toHaveCount(1);
    expect(await keptKeys()).toEqual(['a.sol', 'mine']);
  });

  await test.step('and everything', async () => {
    await page.locator('.fs-delall').click();
    await page.locator('.fs-delall').click();
    await expect(sites).toHaveCount(0);
    expect(await keptKeys()).toEqual(['mine']);
  });
});

// as measured from a recording of Flash Player's (docs/notes/menus-and-windows.md)
test('the window comes only once the chosen item has faded', async ({ page, server }) => {
  await open(page, server);
  // told of each as it is added: nothing late, however busy the computer is
  await page.evaluate(() => {
    let picked = 0;
    new MutationObserver(() => {
      if (document.getElementById('flash-ctxmenu-picked-host')) {
        picked ||= performance.now();
      }

      if (picked && document.getElementById('flash-settings-host')) {
        Object.assign(window, { gap: (window as { gap?: number }).gap ?? performance.now() - picked });
      }
    }).observe(document.documentElement, { childList: true, subtree: true });
  });

  await chooseInMenu(page, 'About Reflashed...');
  const gap = await page.waitForFunction(() => (window as { gap?: number }).gap);
  // the fade takes 260 ms; how much later than that the window comes is the computer's business
  expect(await gap.jsonValue()).toBeGreaterThan(290);
});

test("the Settings panel's help button leads here, not to Adobe", async ({ page, context, server }) => {
  const dialogs = await open(page, server);
  await chooseInMenu(page, 'Settings...');
  const panel = new SettingsPanel(page);
  await panel.waitUntilOpen();
  // the panel's buttons take no click before then
  await page.waitForTimeout(GUARD);
  await panel.click(Button.Help);
  await expect(dialogs.title).toHaveText(TITLE);
  expect(context.pages()).toHaveLength(1);
});

test('a page can put its own in its place', async ({ page, server }) => {
  const dialogs = await open(page, server);
  await page.evaluate(() => {
    const { instance } = document.getElementById('movie') as ReflashedPlayer;
    instance!.player.startOpts.globalSettings = () => Object.assign(window, { opened: true });
  });
  await chooseInMenu(page, 'Global Settings...');
  await page.waitForFunction(() => 'opened' in window);
  expect(await dialogs.isOpen()).toBe(false);
});
