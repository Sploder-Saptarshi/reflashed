// Mouse.registerCursor: cursor.swf (tests/movies/src/cursor.hx) registers a cursor of two pictures, uses it, and with
// each click hides it, shows it again and unregisters it.

import { EmbeddedMovie } from '../lib/embed';
import { expect, test } from '../lib/test';

test("the movie's own cursor", async ({ page, server }) => {
  const movie = await EmbeddedMovie.open(
    page,
    server,
    '/movies/cursor.swf',
    { width: 320, height: 240 },
    'error',
  );
  expect(await movie.traced()).toEqual(['native true', 'cursor mine', 'error 2008 cursor mine']);

  const cursor = () =>
    page
      .locator('reflashed-player canvas')
      .first()
      .evaluate((canvas) => canvas.style.cursor);
  const ownCursor = /^url\("data:image\/png.*"\) 8 6, default$/;

  await movie.moveTo(100, 100);
  await expect.poll(cursor).toMatch(ownCursor);
  const picture = await cursor();
  await expect.poll(cursor, { message: 'its other picture' }).not.toBe(picture);
  expect(await cursor()).toMatch(ownCursor);

  await movie.click(100, 100);
  await expect.poll(cursor, { message: 'Mouse.hide' }).toBe('none');
  await movie.click(100, 100);
  await expect.poll(cursor, { message: 'Mouse.show' }).toMatch(ownCursor);
  await movie.click(100, 100);
  await expect.poll(cursor, { message: 'Mouse.unregisterCursor' }).toBe('default');
  expect((await movie.traced()).at(-1)).toContain('after auto');
});
