// Keys, focus, the clipboard, input methods and hit areas, with real browser events. Key events of keys.swf are traced as
// "down <key code> <character code> <KeyLocation> [S: Shift]"; locations: 1 left, 2 right, 3 keypad.

import { readFileSync } from 'node:fs';
import { PNG } from 'pngjs';
import { fromRoot } from '../../scripts/paths';
import { EmbeddedMovie } from '../lib/embed';
import { expect, test } from '../lib/test';

const SIZE = { width: 200, height: 100, withInput: true };

test('keys and focus', async ({ page, server }) => {
  const movie = await EmbeddedMovie.open(page, server, '/movies/keys.swf', SIZE);
  const { keyboard } = page;
  const click = () => movie.click(50, 50);

  // the keys of a movie need a click first, as in a browser with Flash Player
  await movie.expectTrace('it starts with the focus', click, []);

  for (const [key, codes] of [
    ['KeyA', '65 97 0'],
    ['Enter', '13 13 0'],
    ['NumpadEnter', '13 13 3'],
    ['NumpadMultiply', '106 42 3'],
    ['NumpadDivide', '111 47 3'],
    ['ScrollLock', '145 0 0'],
  ]) {
    await movie.expectTrace(key, () => keyboard.press(key), [`down ${codes}`, `up ${codes}`]);
  }

  await movie.expectTrace('left Shift', () => keyboard.press('ShiftLeft'), ['down 16 0 1 S', 'up 16 0 1']);
  await movie.expectTrace('right Shift', () => keyboard.press('ShiftRight'), ['down 16 0 2 S', 'up 16 0 2']);

  await movie.expectTrace(
    'Shift let go before A',
    async () => {
      await keyboard.down('ShiftLeft');
      await keyboard.down('KeyA');
      await keyboard.up('ShiftLeft');
      await keyboard.up('KeyA');
    },
    // a key-up has the location of the last key-down
    ['down 16 0 1 S', 'down 65 65 0 S', 'up 16 0 0', 'up 65 97 0'],
  );

  await movie.expectTrace(
    'losing the focus releases keys',
    async () => {
      await keyboard.down('KeyB');
      await page.focus('#other');
    },
    ['down 66 98 0', 'up 66 98 0', 'stage deactivate', 'root deactivate'],
  );
  await keyboard.up('KeyB');

  await movie.expectTrace('no keys without the focus', () => keyboard.press('KeyA'), []);
  await movie.expectTrace('and back', click, ['stage activate', 'root activate']);
});

test('clipboard', async ({ page, server }) => {
  const movie = await EmbeddedMovie.open(page, server, '/movies/clip.swf', SIZE, 'click');
  const press = (keys: string) => () => page.keyboard.press(keys);

  await movie.click(50, 50);
  await movie.waitForTrace('end');
  // clip.txt: the same movie in Adobe's projector
  const formats = readFileSync(fromRoot('tests/movies/clip.txt'), 'utf8').trim().split('\n');
  expect((await movie.traced()).filter((line) => line !== 'click')).toEqual(formats);

  await movie.expectTrace('Ctrl+C', press('Control+KeyC'), ['copy']);
  await movie.expectTrace('Ctrl+X', press('Control+KeyX'), ['cut']);
  await movie.expectTrace('Ctrl+A', press('Control+KeyA'), ['selectAll']);
  for (const keys of ['Delete', 'Control+Insert', 'Shift+Delete']) {
    await movie.expectTrace(keys, press(keys), []);
  }

  // what the movie put on the clipboard comes back in its paste event
  await movie.expectTrace('Ctrl+V', press('Control+KeyV'), [
    'paste air:text=t',
    'paste air:html=<b>h</b>',
    'paste air:rtf=r',
    'paste mine=1',
    'paste late=l1',
    'paste late=l1',
    'paste none=null',
    'paste air:url=null',
    'clone=true|false|1',
    'pasted',
  ]);
});

test('input methods', async ({ page, context, server }) => {
  const movie = await EmbeddedMovie.open(page, server, '/movies/ime.swf', SIZE);
  const { keyboard } = page;
  const field = () => movie.click(50, 50);

  // the browser's own composition events come with the DevTools protocol only
  const cdp = await context.newCDPSession(page);
  const compose = async () => {
    for (const text of ['に', 'にほ']) {
      const end = text.length;
      await cdp.send('Input.imeSetComposition', { text, selectionStart: end, selectionEnd: end });
    }

    await cdp.send('Input.insertText', { text: '日本' });
  };

  await movie.expectTrace('no text without a field', compose, []);
  await movie.expectTrace('a field takes the focus', field, ['focusIn']);
  await movie.expectTrace('a key', () => keyboard.press('KeyA'), ['down 65 97', 'input a', 'is a']);
  await movie.expectTrace('input method', compose, ['input 日', 'is a日', 'input 本', 'is a日本']);
  await movie.expectTrace('text without a key', () => keyboard.insertText('ä'), ['input ä', 'is a日本ä']);
  await movie.expectTrace('Backspace', () => keyboard.press('Backspace'), ['down 8 8', 'is a日本']);
  await movie.expectTrace('another click in the field', field, []);
  await movie.expectTrace('a key again', () => keyboard.press('KeyB'), [
    'down 66 98',
    'input b',
    'is a日本b',
  ]);

  await movie.expectTrace('elsewhere in the movie', () => movie.click(150, 50), ['focusOut']);
  await movie.expectTrace('a key there', () => keyboard.press('KeyC'), ['down 67 99']);
  await movie.expectTrace('no text there', compose, []);

  await movie.expectTrace('back to the field', field, ['focusIn']);
  await movie.expectTrace('out of the movie', () => page.focus('#other'), ['deactivate', 'focusOut']);
});

test('the caret blinks, and goes with the focus', async ({ page, server }) => {
  const movie = await EmbeddedMovie.open(page, server, '/movies/caret.swf', { width: 320, height: 160 });
  const box = (await page.locator('#movie, reflashed-player').first().boundingBox())!;

  // whether there is a caret at the start of a field
  const caret = async (field: number) => {
    const clip = { x: box.x + 21, y: box.y + 22 + field * 60, width: 12, height: 36 };
    const { data } = PNG.sync.read(await page.screenshot({ clip }));
    return data.some((value, i) => i % 4 === 0 && value < 128);
  };
  // the states seen in the fields over a while that holds more than one blink
  const watch = async (between: () => Promise<unknown> = async () => {}) => {
    const seen = [new Set<boolean>(), new Set<boolean>()];
    for (const end = Date.now() + 1500; Date.now() < end; await page.waitForTimeout(50)) {
      await between();
      seen[0].add(await caret(0));
      seen[1].add(await caret(1));
    }

    return seen.map((states) => [...states].sort());
  };

  await movie.click(150, 40);
  expect(await watch()).toEqual([[false, true], [false]]);
  // lit while the user moves it
  expect(await watch(() => page.keyboard.press('Home'))).toEqual([[true], [false]]);
  await movie.click(150, 100);
  expect(await watch()).toEqual([[false], [false, true]]);
  await movie.click(310, 150);
  expect(await watch()).toEqual([[false], [false]]);
});

test('only what is drawn can be hit', async ({ page, server }) => {
  const movie = await EmbeddedMovie.open(page, server, '/movies/hit.swf', SIZE);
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
