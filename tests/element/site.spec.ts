// The site as people get it (`npm run build:site`), built for this run, served by its own serve.py.

import { execFileSync, spawn, type ChildProcess } from 'node:child_process';
import { once } from 'node:events';
import { existsSync } from 'node:fs';
import { readdir, readFile } from 'node:fs/promises';
import { createServer } from 'node:http';
import type { AddressInfo } from 'node:net';
import path from 'node:path';
import type { Page } from '@playwright/test';
import { strFromU8, unzipSync } from 'fflate';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { fromRoot, SITE } from '../../scripts/paths';
import { expect, test } from '../lib/test';
import { colorOnScreen } from '../lib/pixels';

let server: ChildProcess;
let address: string;

test.beforeAll(async () => {
  // port 0: it takes a free one, and says which
  server = spawn('python3', [path.join(SITE, 'serve.py'), '0'], { stdio: ['ignore', 'pipe', 'ignore'] });
  const [line] = (await once(server.stdout!, 'data')) as [Buffer];
  address = /http:\/\/localhost:\d+/.exec(line.toString())![0];
});

test.afterAll(() => {
  server.kill();
});

test('serve.py sends brotli copies, and 304 to who has them', async () => {
  const wasm = `${address}/assets/reflashed.wasm`;
  const response = await fetch(wasm, { headers: { 'accept-encoding': 'br' } });
  await response.arrayBuffer();
  expect(response.headers.get('content-encoding')).toBe('br');
  expect(response.headers.get('content-type')).toBe('application/wasm');

  const again = { 'accept-encoding': 'br', 'if-none-match': response.headers.get('etag')! };
  expect((await fetch(wasm, { headers: again })).status).toBe(304);
});

test('no source maps and no sources are handed out', async () => {
  const files = await readdir(SITE, { recursive: true });
  expect(files.filter((file) => /\.(map|ts)(\.br)?$/.test(file))).toEqual([]);
  const script = await readFile(path.join(SITE, 'reflashed.js'), 'utf8');
  expect(script).not.toContain('sourceMappingURL');
});

test('the player is there for a server that knows nothing of .br', async () => {
  // Cloudflare Pages answers with the front page for a file it does not have
  const response = await fetch(`${address}/assets/reflashed.wasm`, {
    headers: { 'accept-encoding': 'identity' },
  });
  expect(existsSync(path.join(SITE, 'assets/reflashed.wasm'))).toBe(true);
  expect(
    Buffer.from(await response.arrayBuffer())
      .subarray(0, 4)
      .toString('latin1'),
  ).toBe('\0asm');
});

for (const name of ['downloads.html', 'settings.html']) {
  test(`${name} is dark before its script has come`, async ({ page }) => {
    await page.goto(`${address}/${name}`);
    await page.evaluate(() => localStorage.setItem('theme', 'dark'));
    await page.route(/\/(site|settings)\.js$/, () => {}); // never comes
    await page.goto(`${address}/${name}`, { waitUntil: 'commit' });
    await expect(page.locator('#dark')).toBeChecked();
    await expect(page.locator('html')).toHaveAttribute('data-theme', 'dark');
  });
}

test('the page of markup has a player for each kind of markup', async ({ page }) => {
  await page.goto(`${address}/embed.html`);
  const players = page.locator('reflashed-player');
  await expect(players).toHaveCount(4);
  await expect
    .poll(() => players.evaluateAll((all) => all.map((one) => (one as ReflashedPlayer).state)), {
      timeout: 45_000,
    })
    .toEqual(Array(4).fill('running'));
});

test('the self-hosting page lists every option a site can set, with its default', async ({ page }) => {
  await page.goto(`${address}/selfhost.html`);
  const written = await page.locator('pre.long code').textContent();
  await page.addScriptTag({ url: '/reflashed.js' });
  const real = await page.evaluate(() => window.Reflashed!.config);
  // run as the page's own script, over an empty page
  await page.evaluate(() => delete window.Reflashed);
  await page.addScriptTag({ content: written! });
  const listed = await page.evaluate(() => window.Reflashed!.config);
  // the visitor's alone: a site's value is never read
  delete (real as Partial<typeof real>).siteWindowColor;
  delete (listed as Partial<typeof listed>).siteWindowColor;
  expect(listed).toEqual(real);
  expect(written).not.toContain('siteWindowColor');
  await expect(page.locator('pre.long .hljs-comment').first()).toBeVisible();

  // the download brings it as a file
  const zip = unzipSync(await readFile(path.join(SITE, 'downloads/reflashed-selfhost.zip')));
  const file = strFromU8(zip['reflashed-config.js']);
  expect(written).toBe(file.trimEnd());
});

/** The demo's movie stays off the network. */
const keepOffTheNetwork = (page: Page) =>
  page.route(/^https?:\/\/(?!localhost|127\.0\.0\.1)/, (route) => route.abort());

test('each page is marked in the bar, and has the theme switch', async ({ page }) => {
  await keepOffTheNetwork(page);
  for (const [name, link] of [
    ['', 'Home'],
    ['downloads.html', 'Downloads'],
    ['branding.html', 'Branding'],
    ['demo.html', 'Demo'],
    ['selfhost.html', 'Downloads'],
  ]) {
    await page.goto(`${address}/${name}`);
    await expect(page.locator('nav a[aria-current]')).toHaveText(link);
    await expect(page.locator('header .theme')).toBeVisible();
  }

  // the branding page's download is a file of the repository, which its ignored zips are not
  expect(execFileSync('git', ['ls-files', 'site/downloads'], { encoding: 'utf8' })).toContain('branding.zip');
});

test("the demo's window keeps to the page, and plays the visitor's file", async ({ page }) => {
  await keepOffTheNetwork(page);
  await page.goto(`${address}/demo.html`);

  // a movie of any size keeps to the window
  const player = page.locator('reflashed-player');
  const box = await player.boundingBox();
  await player.evaluate((one) => {
    one.setAttribute('width', '1920');
    one.setAttribute('height', '1080');
  });
  expect(await player.boundingBox()).toEqual(box);
  await player.click();
  await expect
    .poll(() => player.evaluate((one) => (one as ReflashedPlayer).state), { timeout: 30_000 })
    .toBe('running');

  // the extension's and the userscript's player may have another tag, and fills the window all the same
  const filled = await page.evaluate(() => {
    const screen = document.querySelector('.demo .screen')!;
    const other = document.createElement('ruffle-embed');
    screen.append(other);
    const sizes = [other.getBoundingClientRect().width, screen.getBoundingClientRect().width];
    other.remove();
    return sizes;
  });
  expect(filled[0]).toBeCloseTo(filled[1], 0);

  // the visitor's own file plays in the same window
  await page.locator('input[type=file]').setInputFiles(fromRoot('tests/movies/hover.swf'));
  await expect
    .poll(() => player.evaluate((one) => (one as ReflashedPlayer).swfUrl), { timeout: 30_000 })
    .toBe('file:///hover.swf');
  await expect
    .poll(() => player.evaluate((one) => (one as ReflashedPlayer).state), { timeout: 30_000 })
    .toBe('running');
  // on its own background, white, not one of the page's
  await expect.poll(() => colorOnScreen(player, 4, 4)).toEqual([255, 255, 255]);

  // the window takes a movie's shape, within the column
  await player.evaluate((one) =>
    one.dispatchEvent(new CustomEvent('loadedmetadata', { detail: { w: 300, h: 400 } })),
  );
  const tall = (await player.boundingBox())!;
  expect(tall.width / tall.height).toBeCloseTo(0.75, 1);
  expect(tall.height).toBeLessThanOrEqual(page.viewportSize()!.height);
});

test("zooming the page in zooms the demo's window with it", async ({ page }) => {
  await keepOffTheNetwork(page);
  await page.setViewportSize({ width: 1366, height: 683 });
  await page.goto(`${address}/demo.html`);
  const demo = page.locator('.demo');
  const { width } = (await demo.boundingBox())!;
  // to the page, 150 % is a viewport of two thirds
  await page.setViewportSize({ width: 911, height: 455 });
  expect((await demo.boundingBox())!.width).toBe(width);
});

test('a file dropped on the demo plays, and its traces are in the console', async ({ page }) => {
  await keepOffTheNetwork(page);
  const lines: string[] = [];
  page.on('console', (message) => lines.push(message.text()));
  await page.goto(`${address}/demo.html`);
  const player = page.locator('reflashed-player');
  await expect(player).toHaveCount(1);

  // dropped on the page, beside the window
  const bytes = [...(await readFile(fromRoot('tests/movies/drag.swf')))];
  const data = await page.evaluateHandle((movie) => {
    const transfer = new DataTransfer();
    transfer.items.add(new File([new Uint8Array(movie)], 'drag.swf'));
    return transfer;
  }, bytes);
  await page.dispatchEvent('main', 'dragover', { dataTransfer: data });
  await page.dispatchEvent('main', 'drop', { dataTransfer: data });

  await expect.poll(() => lines.join('\n'), { timeout: 30_000 }).toContain('ready');
  expect(await player.evaluate((one) => (one as ReflashedPlayer).swfUrl)).toBe('file:///drag.swf');
});

test('a page of another site plays with one script tag', async ({ page }) => {
  // a second server, so another origin: the script, the player and its files all come across. (A real one: Chrome holds
  // back what a page made up by page.route asks of this machine.)
  const swf = await readFile(fromRoot('tests/movies/hover.swf'));
  const theirs = createServer((request, response) => {
    if (request.url === '/hover.swf') {
      response.end(swf);
    } else {
      response.setHeader('content-type', 'text/html');
      response.end(`<script src="${address}/reflashed.js"></script>
        <embed type="application/x-shockwave-flash" src="hover.swf" width="320" height="240">`);
    }
  }).listen(0, 'localhost');
  await once(theirs, 'listening');

  try {
    const wasm = page.waitForResponse(`${address}/assets/reflashed.wasm*`);
    await page.goto(`http://localhost:${(theirs.address() as AddressInfo).port}/`);
    await wasm;
    await expect
      .poll(() => page.locator('reflashed-player').evaluate((one) => (one as ReflashedPlayer).state), {
        timeout: 30_000,
      })
      .toBe('running');
  } finally {
    theirs.closeAllConnections();
    theirs.close();
  }
});
