// The mouse wheel (native/platform/page/mouse_wheel.c): three lines a notch, up is positive. The movies trace what they
// get, and a click turns a text field's mouseWheelEnabled off, then on again.

import { EmbeddedMovie } from '../lib/embed';
import { expect, test } from '../lib/test';

const SIZE = { width: 320, height: 240 };
const NOTCH = 100; // pixels, in Chrome

test('ActionScript 3', async ({ page, server }) => {
  const movie = await EmbeddedMovie.open(page, server, '/movies/wheel.swf', SIZE);
  expect(await movie.traced()).toEqual(['enabled true', 'end']);
  const down = () => page.mouse.wheel(0, NOTCH);
  const up = () => page.mouse.wheel(0, -NOTCH);

  await movie.moveTo(50, 50);
  await movie.expectTrace('over a sprite', down, ['wheel square -3']);
  await movie.moveTo(250, 50);
  await movie.expectTrace('over text', down, ['wheel field -3', 'scroll 4']);
  await movie.expectTrace('back', up, ['wheel field 3', 'scroll 1']);
  await movie.expectTrace('a click', () => movie.click(50, 200), ['enabled false']);
  await movie.moveTo(250, 50);
  await movie.expectTrace('text that is not to scroll', down, ['wheel field -3']);
});

test('ActionScript 2', async ({ page, server }) => {
  const movie = await EmbeddedMovie.open(page, server, '/movies/wheel2.swf', SIZE);
  expect(await movie.traced()).toEqual(['enabled true', 'end']);
  const down = () => page.mouse.wheel(0, NOTCH);

  await movie.moveTo(80, 80);
  await movie.expectTrace('over a clip', down, ['wheel -3 _level0.outer scroll 1']);
  await movie.moveTo(40, 40);
  await movie.expectTrace('over a clip in it', down, ['wheel -3 _level0.outer.inner scroll 1']);
  await movie.moveTo(250, 50);
  await movie.expectTrace('over text', down, ['wheel -3 _level0 scroll 4']);
  await movie.expectTrace('a click', () => movie.click(50, 200), ['enabled false']);
  await movie.moveTo(250, 50);
  await movie.expectTrace('text that is not to scroll', down, ['wheel -3 _level0 scroll 4']);
});
