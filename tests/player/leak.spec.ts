// After destroy() nothing may keep a player: its memory is 128 MB or more.

import type { ReflashedPlayer } from '../../src/element/player-element';
import { AUTOPLAY, chromiumWith } from '../lib/browser';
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
