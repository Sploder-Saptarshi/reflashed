// A silent movie on a hidden page, whose own timers the browser has slowed down: it goes on as in Flash Player.

import type { ReflashedPlayer } from '../../src/element/player-element';
import { expect, test } from '../lib/test';

declare global {
  interface Window {
    hidePage: () => void;
  }
}

/** Runs in the page: hidden as a long hidden tab is, with no animation frames and none of the page's intervals. */
function installHiding(): void {
  let isHidden = false;
  const requestFrame = window.requestAnimationFrame.bind(window);
  window.requestAnimationFrame = (callback) => (isHidden ? 0 : requestFrame(callback));

  const every = window.setInterval.bind(window);
  window.setInterval = ((callback: () => void, delay: number) =>
    every(() => {
      if (!isHidden) {
        callback();
      }
    }, delay)) as typeof window.setInterval;

  window.hidePage = () => {
    isHidden = true;
    Object.defineProperty(document, 'visibilityState', { get: () => 'hidden' });
    document.dispatchEvent(new Event('visibilitychange'));
  };
}

test('a silent movie keeps about 10 frames a second on a hidden page', async ({ page, server }) => {
  await page.addInitScript(installHiding);
  server.page(
    '/hidden',
    `<!DOCTYPE html><script src="/reflashed.js"></script><body><script>
      const player = Reflashed.createPlayer({ autoplay: 'on' });
      document.body.append(player);
      player.load('/movies/click.swf');
    </script>`,
  );
  await page.goto(server.url('/hidden'));
  const frames = () =>
    page.evaluate(
      () => document.querySelector<ReflashedPlayer>('reflashed-player')?.instance?.player.frames ?? 0,
    );
  await expect.poll(frames, { timeout: 45_000 }).toBeGreaterThan(10);

  await page.evaluate(() => window.hidePage());
  const before = await frames();
  await page.waitForTimeout(3000);
  const after = (await frames()) - before;
  expect(after).toBeGreaterThan(15);
  expect(after).toBeLessThan(45);
});
