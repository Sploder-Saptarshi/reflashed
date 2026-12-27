// After destroy() nothing may keep a player: its memory is 128 MB or more. Starting and stopping leave nothing running,
// and what a movie lets go of is given back.

import type { ReflashedPlayer } from '../../src/element/player-element';
import { AUTOPLAY, chromiumWith } from '../lib/browser';
import { openMovie, stageState, waitForFrames } from '../lib/stage';
import { expect, test } from '../lib/test';

declare global {
  interface Window {
    compiledSince: number;
  }
}

test.use({ launchOptions: chromiumWith(AUTOPLAY, '--js-flags=--expose-gc') });

for (const movie of ['as3', 'click', 'cursor', 'capture']) {
  test(`${movie}.swf, three times`, async ({ page, server }) => {
    server.page(
      '/page',
      `<!DOCTYPE html>
<script>window.Reflashed = { config: { autoplay: 'on' } };</script>
<script src="/reflashed.js"></script>
<reflashed-player id="movie" style="display: block; width: 400px; height: 300px"></reflashed-player>`,
    );
    await page.goto(server.url('/page'));

    const kept = await page.evaluate(async (url) => {
      const sleep = (ms: number) => new Promise((resolve) => setTimeout(resolve, ms));
      const { gc } = window as unknown as { gc(): void };
      const element = document.getElementById('movie') as ReflashedPlayer;
      const hosts: WeakRef<object>[] = [];
      const alive = () => hosts.filter((host) => host.deref()).length;

      for (let i = 0; i < 3; i++) {
        await element.load(url);
        // long enough for what the movie starts with its first frames
        while (element.state !== 'running' || element.instance!.player.frames < 30) {
          await sleep(50);
        }

        hosts.push(new WeakRef(element.instance!.player.host));
        element.destroy();
      }

      for (let i = 0; i < 20 && alive(); i++) {
        await sleep(100);
        gc();
      }

      return alive();
    }, `/movies/${movie}.swf`);
    expect(kept, 'players still held').toBe(0);
  });
}

test('a player that fails to start lets go of what it holds', async ({ page, server }) => {
  // a module without any of the player's functions: it compiles, and fails when it is booted
  server.on('/empty.wasm', (_request, response) => response.end(Buffer.from('\0asm\x01\0\0\0', 'latin1')));
  await openMovie(page, server, '/movies/hover.swf', { wasm: '/empty.wasm' });
  await page.waitForFunction(() => window.player?.error);

  const left = await page.evaluate(() => {
    const { gl, stopped, error } = window.player!;
    return { stopped, isContextLost: gl!.isContextLost(), error };
  });
  expect(left).toEqual({
    stopped: true,
    isContextLost: true,
    error: expect.stringContaining('is not a function'),
  });
});

test('pause() and resume() within a frame leave one frame loop', async ({ page, server }) => {
  await openMovie(page, server, '/movies/hover.swf');
  await waitForFrames(page);

  const frames = await page.evaluate(async () => {
    const player = window.player!;
    const nextFrame = () => new Promise(requestAnimationFrame);
    for (let i = 0; i < 5; i++) {
      player.pause!();
      player.resume!();
    }

    // one turn of the loop for each of the browser's frames; two loops would make twice as many
    await nextFrame();
    const before = player.frames!;
    for (let i = 0; i < 40; i++) {
      await nextFrame();
    }

    return player.frames! - before;
  });
  expect(frames).toBeGreaterThan(20);
  expect(frames).toBeLessThan(60);
});

test('stop() ends the timer that merges the modules of the JIT', async ({ page, server }) => {
  // the page's clock is ours, so that the timer, a second long, cannot go off before stop()
  await page.clock.install({ time: 0 });
  await page.clock.pauseAt(1000);
  await openMovie(page, server, '/movies/as3.swf');
  await expect
    .poll(async () => {
      await page.clock.runFor(16);
      return page.evaluate(() => window.player?.frames ?? 0);
    })
    .toBeGreaterThan(2);

  await page.evaluate(() => {
    const { compile } = WebAssembly;
    window.player!.stop!();
    window.compiledSince = 0;
    WebAssembly.compile = (bytes) => {
      window.compiledSince++;
      return compile(bytes);
    };
  });
  await page.clock.runFor(10_000);
  expect(await page.evaluate(() => window.compiledSince)).toBe(0);
});

test('a movie that lets go of megabytes in every frame goes on in the memory it has', async ({
  page,
  server,
}) => {
  // memchurn.swf makes and drops some 10 MB a frame, and turns green after 120 frames
  await openMovie(page, server, '/movies/memchurn.swf');
  await expect
    .poll(async () => (await stageState(page)).pixel, { timeout: 60_000 })
    .toEqual([34, 170, 34, 255]);
  const bytes = await page.evaluate(() => window.player!.exports!.memory.buffer.byteLength);
  expect(bytes / 2 ** 20, 'MB').toBeLessThanOrEqual(256);
});
