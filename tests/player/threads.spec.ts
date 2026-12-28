// The player with helper threads (native/platform/threads) gives the pixels that the one without gives. threads.swf
// (tests/movies/src/threads.as) makes random pictures and traces a checksum of each.

import { existsSync } from 'node:fs';
import type { Page } from '@playwright/test';
import { PLAYER_WASM_MT } from '../../scripts/paths';
import type { TestServer } from '../lib/server';
import { openMovie } from '../lib/stage';
import { expect, test } from '../lib/test';

test.skip(!existsSync(PLAYER_WASM_MT), `no ${PLAYER_WASM_MT}`);
test.beforeEach(({ server }) => {
  server.isolated = true;
});

async function pictures(page: Page, server: TestServer, wasm: string, seed: number): Promise<string[]> {
  await openMovie(page, server, '/movies/threads.swf', { wasm, flashvars: `seed=${seed}`, astrace: true });
  await page.waitForFunction(
    () => window.player?.error || window.player?.log.some((line) => /\bdone\s*$/.test(line)),
  );
  return page.evaluate(() => window.player!.log.filter((line) => /\b(bitmap|scene) \d+ /.test(line)));
}

// two seeds take every filter and operation of the movie; one has an opaque second picture, one a transparent one
for (const seed of [1, 2]) {
  test(`the same pixels, seed ${seed}`, async ({ page, server }) => {
    const one = await pictures(page, server, 'assets/reflashed.wasm', seed);
    expect(one).toHaveLength(84);
    expect(await pictures(page, server, 'assets/reflashed_mt.wasm', seed)).toEqual(one);
    expect(await page.evaluate(() => window.player!.exports!.reflashed_helper_jobs())).toBeGreaterThan(100);
  });
}

test('the same video, in bands that begin at any row', async ({ page, server }) => {
  const shown: Buffer[] = [];
  for (const wasm of ['assets/reflashed.wasm', 'assets/reflashed_mt.wasm']) {
    await openMovie(page, server, '/movies/videobands.swf', { wasm, width: 128, height: 540, astrace: true });
    await page.waitForFunction(() => window.player?.log.some((line) => /\bshown\b/.test(line)));
    shown.push(await page.locator('canvas').screenshot());
  }
  expect(shown[0].length).toBeGreaterThan(5000); // the PNG of a picture, not of nothing
  expect(shown[1].equals(shown[0])).toBe(true);
});

test('lines of text are painted in bands, with the same pixels', async ({ page, server }) => {
  const shown: Buffer[] = [];
  for (const wasm of ['assets/reflashed.wasm', 'assets/reflashed_mt.wasm']) {
    await openMovie(page, server, '/movies/textbands.swf', { wasm, width: 700, height: 600, astrace: true });
    await page.waitForFunction(() => window.player?.log.some((line) => /\bshown\b/.test(line)));
    shown.push(await page.locator('canvas').screenshot());
  }
  expect(shown[0].length).toBeGreaterThan(20_000); // the PNG of a page of text
  expect(shown[1].equals(shown[0])).toBe(true);
  expect(await page.evaluate(() => window.player!.exports!.reflashed_helper_jobs())).toBeGreaterThan(30);
});

test('the element loads it on a page that may share memory', async ({ page, server }) => {
  const loaded: string[] = [];
  page.on('request', (request) => loaded.push(...(/reflashed\w*\.wasm/.exec(request.url()) ?? [])));
  server.page(
    '/page.html',
    `<script>window.Reflashed = { config: { autoplay: 'on' } }</script><script src="/reflashed.js"></script>
     <embed src="/movies/hover.swf" type="application/x-shockwave-flash" width="320" height="240">`,
  );

  await page.goto(server.url('/page.html'));
  await expect.poll(() => loaded).toEqual(['reflashed_mt.wasm']);

  server.isolated = false;
  loaded.length = 0;
  await page.goto(server.url('/page.html'));
  await expect.poll(() => loaded).toEqual(['reflashed.wasm']);
});
