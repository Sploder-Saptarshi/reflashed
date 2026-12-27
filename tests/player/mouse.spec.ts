// The mouse, with real browser events.

import { EmbeddedMovie } from '../lib/embed';
import { expect, test } from '../lib/test';

const SIZE = { width: 320, height: 240 };

/** Presses at this many places between two frames: without the player's care, a few of them click. */
const PHASES = 16;

/**
 * Flash's timer runs a frame on time, and ours waits for the browser's next animation frame: a press in between must
 * not click what its onMouseDown shows. A frame that is long overdue does, as in Flash (docs/notes/input-and-text.md).
 */
test('a press that finds a frame overdue does not click what its own onMouseDown shows', async ({
  page,
  server,
}) => {
  // The page's clock is ours from the start: it moves only as the test says, so a press falls where the test puts it.
  await page.clock.install({ time: 0 });
  await page.clock.pauseAt(1000);
  let isOpen = false;
  const opening = EmbeddedMovie.open(page, server, '/movies/shownbutton.swf', SIZE).finally(() => {
    isOpen = true;
  });
  while (!isOpen) {
    await page.clock.runFor(16);
  }

  const movie = await opening;
  await movie.moveTo(150, 100);
  await page.clock.runFor(400);

  const press = async () => {
    await movie.forget();
    await page.mouse.down();
    await page.clock.runFor(100);
    await page.mouse.up();
    await page.clock.runFor(200);
    return movie.traced();
  };

  for (let phase = 0; phase < PHASES; phase++) {
    expect(await press(), `phase ${phase}`).toEqual(['mousedown']);
    // the button is there now, so the next press does click it, which hides it again
    expect(await press(), `second press, phase ${phase}`).toEqual(['mousedown', 'press']);
    await page.clock.runFor(5);
  }
});

test('only what is drawn can be hit', async ({ page, server }) => {
  const movie = await EmbeddedMovie.open(page, server, '/movies/hit.swf', { width: 200, height: 100 });
  for (const [x, y, hit] of [
    [50, 50, 'circle'],
    [25, 25, 'stage'], // off its corner
    [140, 40, 'square'],
    [165, 40, 'stage'], // 5 pixels off it
    [140, 65, 'stage'],
  ] as const) {
    await movie.expectTrace(`click at ${x}, ${y}`, () => movie.click(x, y), [`hit ${hit}`]);
  }
});
