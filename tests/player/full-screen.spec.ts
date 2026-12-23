// Full screen. full.swf (tests/movies/src/full.hx) asks for it at a click and leaves at the next; it tells the page
// about events and errors with fscommand("fs", ...). #2152: the page does not allow it, or no click.

import type { Page } from '@playwright/test';
import type { TestServer } from '../lib/server';
import { expect, test } from '../lib/test';

const SCREEN = '1280x720';

const hostPage = (attributes: string, flashvars: string) => `<!DOCTYPE html>
<script>window.Reflashed = { config: { autoplay: 'on' } };</script>
<script src="/reflashed.js"></script>
<script>
  window.said = [];
  function movie_DoFSCommand(command, args) {
    if (command === 'fs') said.push(args);
  }
</script>
<embed type="application/x-shockwave-flash" id="movie" width="300" height="200"
  src="/movies/full.swf" flashvars="${flashvars}" ${attributes}>`;

declare global {
  interface Window {
    said: string[];
  }
}

async function open(page: Page, server: TestServer, attributes: string, flashvars: string) {
  server.page('/page', hostPage(attributes, flashvars));
  await page.goto(server.url('/page'));
  await page.waitForFunction(() => window.said.length > 2, null, { timeout: 45_000 });
}

/** What the movie said since the last time, and who has the screen. */
async function said(page: Page): Promise<string> {
  await page.waitForTimeout(1500);
  return page.evaluate(() =>
    [...window.said.splice(0), document.fullscreenElement ? 'SCREEN' : 'PAGE'].join('; '),
  );
}

const start = (allowed: boolean) =>
  `start normal 300x200 ${allowed} false; no click #2152; resize 300x200; PAGE`;

test('not without allowFullScreen', async ({ page, server }) => {
  await open(page, server, '', '');
  expect(await said(page)).toBe(start(false));
  await page.mouse.click(100, 100);
  expect(await said(page)).toBe('error #2152; PAGE');
});

const LEFT = 'resize 300x200; PAGE';

for (const { name, attributes, flashvars, entered, left = '' } of [
  {
    name: 'full screen',
    attributes: 'allowfullscreen=true',
    flashvars: '',
    entered: `event true false fullScreen; asked fullScreen; resize ${SCREEN}; SCREEN`,
  },
  {
    name: 'full screen with the keyboard',
    attributes: 'allowfullscreeninteractive=true',
    flashvars: 'mode=interactive',
    entered: `event true false fullScreenInteractive; asked fullScreenInteractive; accepted; resize ${SCREEN}; SCREEN`,
  },
  {
    name: 'fullScreenSourceRect',
    attributes: 'allowfullscreen=true',
    flashvars: 'rect=1',
    entered: 'resize 200x100; event true false fullScreen; asked fullScreen; SCREEN',
    left: `resize ${SCREEN}; `,
  },
]) {
  test(name, async ({ page, server }) => {
    await open(page, server, attributes, flashvars);
    expect(await said(page)).toBe(start(true));

    await page.mouse.click(100, 100);
    expect(await said(page)).toBe(entered);
    await page.keyboard.press('a');
    expect(await said(page)).toBe('key 65; SCREEN');
    await page.mouse.click(100, 100);
    expect(await said(page)).toBe(`${left}event false false normal; asked normal; ${LEFT}`);

    await page.mouse.click(100, 100);
    expect(await said(page)).toBe(entered);
    // as Escape does
    await page.evaluate(() => document.exitFullscreen());
    expect(await said(page)).toBe(`${left}event false false normal; ${LEFT}`);
  });
}
