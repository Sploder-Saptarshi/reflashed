// The About window of a player: where it opens, that it holds the movie's input back but not the page's, when its frame
// looks active, who has the focus afterwards, and Windows' beep.

import type { Page } from '@playwright/test';
import { Dialogs, settled } from '../lib/dialogs';
import { expect, test } from '../lib/test';
import type { FlashPlayer } from '../../src/player/options';

test.use({ viewport: { width: 700, height: 500 } });

// a canvas in place of a player, in a page with a field and a button
const PAGE = `
<style>
  body > * { position: absolute; top: 5px }
  #movie { left: 40px; top: 60px; width: 640px; height: 400px; background: #48c }
</style>
<input id="field" style="left: 5px">
<button id="button" style="left: 300px" onclick="happened.push('button')">B</button>
<canvas id="movie" tabindex="0"></canvas>
<div style="height: 2000px"></div>
<script>
  window.happened = [];
  for (const type of ['pointerdown', 'pointermove', 'mousedown', 'click'])
    movie.addEventListener(type, () => happened.push(type));
</script>`;

const ON_THE_MOVIE = [110, 440] as const;
const BESIDE_THE_MOVIE = [690, 490] as const;

declare global {
  interface Window {
    happened: unknown[];
    fakePlayer: FlashPlayer;
  }
}

let dialogs: Dialogs;

const activeId = (page: Page) => page.evaluate(() => document.activeElement?.id);
const happened = (page: Page) => page.evaluate(() => window.happened.splice(0));

async function clickInWindow(page: Page): Promise<void> {
  const [left, top] = await dialogs.box();
  await page.mouse.click(left + 100, top + 60);
}

test.beforeEach(async ({ page, server }) => {
  dialogs = await Dialogs.open(page, server, PAGE);
  await page.evaluate(() => {
    window.fakePlayer = { canvas: document.getElementById('movie') } as unknown as FlashPlayer;
    window.FlashSettings!.about(window.fakePlayer);
  });
  await dialogs.window.waitFor();
  await settled(page);
});

test('in the middle of the player, also when that moves', async ({ page }) => {
  const isCentred = async (left: number, width: number) => {
    const box = await dialogs.box();
    return Math.abs(box[0] - (left + (width - box[2]) / 2)) <= 1;
  };
  expect(await isCentred(40, 640)).toBe(true);

  await page.locator('#movie').evaluate((movie) => {
    Object.assign(movie.style, { left: '100px', width: '580px' });
  });
  await expect.poll(() => isCentred(100, 580)).toBe(true);
});

test('a click on the movie: the frame blinks, the movie gets nothing', async ({ page }) => {
  const states: boolean[] = [];
  await page.exposeFunction('noteState', (isActive: boolean) => states.push(isActive));
  await dialogs.window.evaluate((element) => {
    const { noteState } = window as unknown as { noteState(isActive: boolean): void };
    new MutationObserver(() => noteState(element.classList.contains('active'))).observe(element, {
      attributes: true,
      attributeFilter: ['class'],
    });
  });

  await page.mouse.click(...ON_THE_MOVIE);
  await expect.poll(() => states).toEqual([false, true, false, true, false, true]);
  expect(await happened(page)).toEqual([]);
});

test('the page goes on working, the frame is inactive meanwhile', async ({ page }) => {
  await page.mouse.click(...BESIDE_THE_MOVIE);
  expect(await dialogs.isActive()).toBe(false);

  await page.click('#button');
  expect(await happened(page)).toEqual(['button']);
  await page.click('#field');
  await page.keyboard.type('abc');
  await expect(page.locator('#field')).toHaveValue('abc');
  expect(await dialogs.isActive()).toBe(false);

  await clickInWindow(page);
  expect(await dialogs.isActive()).toBe(true);
  expect(await dialogs.focused()).toBe('OK');
});

test('inactive while the browser is', async ({ page }) => {
  await page.evaluate(() => {
    document.hasFocus = () => false;
    window.dispatchEvent(new Event('blur'));
  });
  await expect.poll(() => dialogs.isActive()).toBe(false);

  await page.evaluate(() => {
    delete (document as Partial<Document>).hasFocus;
    window.dispatchEvent(new Event('focus'));
  });
  await expect.poll(() => dialogs.isActive()).toBe(true);
});

test('focus by script', async ({ page }) => {
  await page.locator('#field').focus();
  expect(await dialogs.isActive()).toBe(false);

  // the player gives the focus to its window
  await page.locator('#movie').focus();
  expect(await dialogs.isActive()).toBe(true);
  expect(await activeId(page)).not.toBe('movie');
});

test('closed while active, the focus goes to the player', async ({ page }) => {
  await page.evaluate(() => window.FlashSettings!.close());
  expect(await activeId(page)).toBe('movie');
});

test('closed while inactive, the focus stays on the page', async ({ page }) => {
  await page.locator('#field').focus();
  await page.evaluate(() => window.FlashSettings!.close());
  expect(await activeId(page)).toBe('field');
});

/** Half a second of sound as a WAV file. */
function wav(): number[] {
  const samples = 22_050;
  const file = Buffer.alloc(44 + 2 * samples);
  file.write('RIFF', 0);
  file.writeUInt32LE(36 + 2 * samples, 4);
  file.write('WAVEfmt ', 8);
  file.writeUInt32LE(16, 16);
  file.writeUInt16LE(1, 20);
  file.writeUInt16LE(1, 22);
  file.writeUInt32LE(44_100, 24);
  file.writeUInt32LE(88_200, 28);
  file.writeUInt16LE(2, 32);
  file.writeUInt16LE(16, 34);
  file.write('data', 36);
  file.writeUInt32LE(2 * samples, 40);
  for (let i = 0; i < samples; i++) {
    file.writeInt16LE(3000 * Math.sin(i / 10), 44 + 2 * i);
  }

  return [...file];
}

test("Windows' beep: once for each click on the movie, and for nothing else", async ({ page }) => {
  await page.evaluate((sound) => {
    const { start, stop } = AudioBufferSourceNode.prototype;
    AudioBufferSourceNode.prototype.start = function (...when) {
      window.happened.push(`start ${this.buffer!.duration}`);
      start.apply(this, when);
    };
    AudioBufferSourceNode.prototype.stop = function (...when) {
      window.happened.push('stop');
      stop.apply(this, when);
    };

    Object.assign(window.fakePlayer, {
      startOpts: {
        asset: async (name: string) => {
          window.happened.push(name);
          return new Uint8Array(sound).buffer;
        },
      },
    });
    window.FlashSettings!.close();
    window.FlashSettings!.about(window.fakePlayer);
  }, wav());
  await dialogs.window.waitFor();
  await settled(page);

  await clickInWindow(page);
  await page.mouse.click(...BESIDE_THE_MOVIE);
  await clickInWindow(page);
  expect(await happened(page)).toEqual(['ding.wav']);

  const sounds = () => page.evaluate(() => window.happened);
  await page.mouse.click(...ON_THE_MOVIE);
  await expect.poll(sounds).toEqual(['start 0.5']);
  // the second one starts it again
  await page.mouse.click(...ON_THE_MOVIE);
  await expect.poll(sounds).toEqual(['start 0.5', 'stop', 'start 0.5']);
  await happened(page);

  await page.keyboard.press('Enter');
  expect(await dialogs.isOpen()).toBe(false);
  expect(await happened(page)).toEqual([]);
});
