// Full screen. full.swf (tests/movies/src/full.hx) asks for it at a click and leaves at the next; it tells the page
// about events and errors with fscommand("fs", ...). #2152: the page does not allow it, or no click.

import type { Page } from '@playwright/test';
import { PNG } from 'pngjs';
import type { TestServer } from '../lib/server';
import { waitForTurns } from '../lib/stage';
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

/** What the movie said since the last time, and who has the screen: this, and nothing after it. */
async function expectSaid(page: Page, expected: string): Promise<void> {
  const said = () =>
    page.evaluate(() => [...window.said, document.fullscreenElement ? 'SCREEN' : 'PAGE'].join('; '));
  await expect.poll(said).toBe(expected);
  await waitForTurns(page);
  expect(await said()).toBe(expected);
  await page.evaluate(() => (window.said.length = 0));
}

const start = (allowed: boolean) =>
  `start normal 300x200 ${allowed} false; no click #2152; resize 300x200; PAGE`;

test('not without allowFullScreen', async ({ page, server }) => {
  await open(page, server, '', '');
  await expectSaid(page, start(false));
  await page.mouse.click(100, 100);
  await expectSaid(page, 'error #2152; PAGE');
});

const LEFT = 'resize 300x200; PAGE';

for (const { name, attributes, flashvars, entered, left = '', clicked = '' } of [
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
    // the rect (100, 50, 200x100) fills the screen 6.4 times its size, so the screen's centre is its own
    clicked: 'at 200,100; ',
  },
]) {
  test(name, async ({ page, server }) => {
    await open(page, server, attributes, flashvars);
    await expectSaid(page, start(true));

    await page.mouse.click(100, 100);
    await expectSaid(page, entered);
    await page.keyboard.press('a');
    await expectSaid(page, 'key 65; SCREEN');
    await page.mouse.click(640, 360);
    await expectSaid(page, `${clicked}${left}event false false normal; asked normal; ${LEFT}`);

    await page.mouse.click(100, 100);
    await expectSaid(page, entered);
    // as Escape does
    await page.evaluate(() => document.exitFullscreen());
    await expectSaid(page, `${left}event false false normal; ${LEFT}`);
  });
}

// Flash Player draws a source rect at its own size, and the display scales that smoothly (its projectors give
// exact bilinear steps), so an edge is soft. At 6.4 times, screen pixel 638 is 0.27 of the way from the blue
// texel to the white one
test('fullScreenSourceRect is scaled up smoothly', async ({ page, server }) => {
  await open(page, server, 'allowfullscreen=true', 'rect=1');
  await page.mouse.click(100, 100);
  await expect.poll(() => page.evaluate(() => window.said.includes('asked fullScreen'))).toBe(true);
  await waitForTurns(page);

  const red = async (x: number, y: number) =>
    PNG.sync.read(await page.screenshot({ clip: { x, y, width: 1, height: 1 } })).data[0];
  expect(Math.abs((await red(638, 360)) - 106)).toBeLessThan(5);
  // and nothing from past the rect shows at the screen's edges
  expect(await red(1279, 360)).toBe(255);
  expect(await red(1000, 679)).toBe(255);
});
