// The mouse, with real browser events.

import { EmbeddedMovie } from '../lib/embed';
import { test } from '../lib/test';

test('a press does not click what its own onMouseDown shows', async ({ page, server }) => {
  const movie = await EmbeddedMovie.open(page, server, '/movies/shownbutton.swf', {
    width: 320,
    height: 240,
  });
  const { mouse } = page;
  const at = await page.locator('#movie, reflashed-player').first().boundingBox();
  await mouse.move(at!.x + 150, at!.y + 100);
  await page.waitForTimeout(500);

  await movie.expectTrace(
    'a press that arrives when a frame is overdue',
    async () => {
      // the page is busy when the press is made, so the player gets it with a frame due
      const busy = page.evaluate(() => {
        const until = performance.now() + 300;
        while (performance.now() < until) {
          // keeps the page from the player
        }
      });
      await mouse.down();
      await busy;
      await mouse.up();
    },
    ['mousedown'],
  );
});
