// The site as people get it: build/site (`npm run build:site`), served by its own serve.py.

import { spawn, type ChildProcess } from 'node:child_process';
import { existsSync } from 'node:fs';
import { createServer, type AddressInfo } from 'node:net';
import path from 'node:path';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { fromRoot, SITE } from '../../scripts/paths';
import { expect, test } from '../lib/test';

test.skip(!existsSync(path.join(SITE, 'viewer.js')), 'no build/site: npm run build:site');

let server: ChildProcess;
let address: string;

async function freePort(): Promise<number> {
  const probe = createServer().listen(0);
  await new Promise((done) => probe.once('listening', done));
  const { port } = probe.address() as AddressInfo;
  await new Promise((done) => probe.close(done));
  return port;
}

test.beforeAll(async () => {
  const port = await freePort();
  address = `http://localhost:${port}`;
  server = spawn('python3', [path.join(SITE, 'serve.py'), String(port)], { stdio: 'ignore' });
  await expect.poll(async () => (await fetch(address).catch(() => null))?.status).toBe(200);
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

test('the viewer plays a file, then another, and a movie by its address', async ({ page }) => {
  await page.goto(address);
  const status = page.locator('#status');
  for (const name of ['st3dtri60.swf', 'hover.swf']) {
    await page.setInputFiles('#pick', fromRoot('tests/movies', name));
    await expect(status).toHaveText(`Running ${name}`, { timeout: 30_000 });
    await expect(page.locator('reflashed-player')).toHaveCount(1);
  }

  await page.goto(`${address}/?swf=assets/hover.swf`);
  await expect(status).toHaveText('Running hover.swf', { timeout: 30_000 });

  await page.goto(`${address}/?swf=assets/none.swf`);
  await expect(status).toHaveText('Cannot fetch assets/none.swf: HTTP 404');
});

test('the demo page has a player for each kind of markup', async ({ page }) => {
  await page.goto(`${address}/demo.html`);
  const players = page.locator('reflashed-player');
  await expect(players).toHaveCount(4);
  await expect
    .poll(() => players.evaluateAll((all) => all.map((one) => (one as ReflashedPlayer).state)), {
      timeout: 45_000,
    })
    .toEqual(Array(4).fill('running'));
});
