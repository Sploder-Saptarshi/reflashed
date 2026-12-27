// After destroy() nothing may keep a player: its memory is 128 MB or more. Starting and stopping leave nothing running.

import type { ReflashedPlayer } from '../../src/element/player-element';
import { AUTOPLAY, chromiumWith } from '../lib/browser';
import { openMovie, waitForFrames } from '../lib/stage';
import { expect, test } from '../lib/test';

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
        while (element.state !== 'running') {
          await sleep(50);
        }

        await sleep(1200);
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

    await nextFrame();
    const before = player.frames!;
    for (let i = 0; i < 20; i++) {
      await nextFrame();
    }

    return player.frames! - before;
  });
  expect(frames).toBeGreaterThan(10);
  expect(frames).toBeLessThanOrEqual(22);
});

test('stop() ends the timer that merges the modules of the JIT', async ({ page, server }) => {
  await openMovie(page, server, '/movies/as3.swf');
  await waitForFrames(page, 2);

  const compiled = await page.evaluate(async () => {
    let count = 0;
    const compile = WebAssembly.compile;
    window.player!.stop!();
    WebAssembly.compile = (bytes) => {
      count++;
      return compile(bytes);
    };

    // longer than the JIT waits to be idle, twice
    await new Promise((resolve) => setTimeout(resolve, 2500));
    return count;
  });
  expect(compiled).toBe(0);
});
