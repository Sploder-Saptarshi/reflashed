// The play button, the loading ring and errors, in players of every size, from a slow server.

import { readFile } from 'node:fs/promises';
import { setTimeout as sleep } from 'node:timers/promises';
import type { Page } from '@playwright/test';
import { decode } from 'fast-png';
import { fromRoot, PLAYER_WASM } from '../../scripts/paths';
import type { ReflashedConfig } from '../../src/element/options/config';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { openPage } from '../lib/element';
import type { TestServer } from '../lib/server';
import { expect, test } from '../lib/test';

test.use({ viewport: { width: 1000, height: 1100 }, deviceScaleFactor: 2, expectedErrors: /HTTP 404/ });

const SIZES = [
  [16, 16],
  [40, 20],
  [90, 24],
  [32, 200],
  [60, 60],
  [120, 90],
  // from here on with text
  [234, 60],
  [728, 90],
  [160, 600],
  [150, 140],
  [300, 250],
  [550, 400],
];

const MOVIE = '/A%20long%20movie%20name%20%26%20more.swf';

declare global {
  interface Window {
    players: ReflashedPlayer[];
    progress: { message: string; fraction: number; loaded?: number; total?: number }[];
    levels: number[];
  }
}

test.beforeEach(async ({ page, server }) => {
  const movie = await readFile(fromRoot('tests/movies/pageapi.swf'));
  slowly(server, decodeURIComponent(MOVIE), Buffer.concat([movie, Buffer.alloc(300_000)]));
  slowly(server, '/assets/reflashed.wasm', await readFile(PLAYER_WASM));
  await openPage(page, server, { background: '#456' });
});

/** Sends a file in parts, for 1.8 seconds. */
function slowly(server: TestServer, address: string, content: Buffer): void {
  const parts = 15;
  server.on(address, async (_request, response) => {
    response.writeHead(200, {
      'content-type': address.endsWith('.wasm') ? 'application/wasm' : 'application/x-shockwave-flash',
      'content-length': content.length,
    });
    for (let i = 0; i < parts; i++) {
      const [start, end] = [i, i + 1].map((part) => Math.floor((content.length * part) / parts));
      response.write(content.subarray(start, end));
      await sleep(120);
    }

    response.end();
  });
}

const addPlayers = (page: Page, url: string, autoplay: ReflashedConfig['autoplay']) =>
  page.evaluate(
    ({ sizes, url, autoplay }) => {
      window.players = sizes.map(([width, height]) => {
        const player = window.Reflashed!.createPlayer({ autoplay });
        player.style.cssText = `width: ${width}px; height: ${height}px; margin: 5px`;
        player.setAttribute('scale', 'showall');
        document.body.append(player);
        player.load(url).catch(() => {});
        return player;
      });
    },
    { sizes: SIZES, url, autoplay },
  );

const waitForState = (page: Page, state: ReflashedPlayer['state']) =>
  page.waitForFunction((state) => window.players.every((player) => player.state === state), state, {
    timeout: 60_000,
  });

/** Waits until what comes in has arrived on the screens; what goes round for ever goes on. */
const settled = (page: Page) =>
  page.evaluate(async () => {
    const animations = window.players
      .flatMap((player) => player.shadowRoot!.getAnimations())
      .filter((animation) => animation.effect!.getComputedTiming().iterations !== Infinity);
    await Promise.all(animations.map((animation) => animation.finished.catch(() => {})));
  });

/** The button is whole and round, and in the middle with its text if it has one. Gives the players that show text. */
async function checkLayout(page: Page): Promise<number[]> {
  const layouts = await page.evaluate(() =>
    window.players.map((player, index) => {
      const screen = player.shadowRoot!.querySelector<HTMLElement>('.ov')!;
      if (screen.hidden || screen.classList.contains('out') || !screen.firstChild) {
        return null;
      }

      const outer = player.getBoundingClientRect();
      const button = screen.querySelector('.btn')!.getBoundingClientRect();
      const text = screen.querySelector('.txt')!.getBoundingClientRect();
      const isInside = (box: DOMRect) =>
        box.left >= outer.left - 0.6 &&
        box.top >= outer.top - 0.6 &&
        box.right <= outer.right + 0.6 &&
        box.bottom <= outer.bottom + 0.6;
      const hasTextBeside = outer.width >= 200 && outer.height < 140;

      // the button and its text are centred as one
      const group = {
        left: text.width ? Math.min(button.left, text.left) : button.left,
        right: text.width ? Math.max(button.right, text.right) : button.right,
        top: text.width ? Math.min(button.top, text.top) : button.top,
        bottom: text.width ? Math.max(button.bottom, text.bottom) : button.bottom,
      };

      return {
        index,
        size: `${outer.width}x${outer.height}`,
        hasText: text.width > 0,
        isRound:
          Math.abs(button.width - button.height) < 0.6 && button.width >= Math.min(12, outer.width * 0.7),
        isInside: isInside(button),
        isCentered:
          Math.abs(group.top + group.bottom - outer.top - outer.bottom) < 1.5 &&
          Math.abs(group.left + group.right - outer.left - outer.right) < 1.5 &&
          (hasTextBeside || Math.abs(button.left + button.right - outer.left - outer.right) < 1.5),
        textFits: !text.width || (isInside(text) && (text.left >= button.right || text.top >= button.bottom)),
      };
    }),
  );

  const shown = layouts.filter((layout) => layout !== null);
  expect(shown.length).toBeGreaterThan(0);
  for (const { size, isRound, isInside, isCentered, textFits } of shown) {
    expect({ size, isRound, isInside, isCentered, textFits }).toEqual({
      size,
      isRound: true,
      isInside: true,
      isCentered: true,
      textFits: true,
    });
  }

  return shown.filter(({ hasText }) => hasText).map(({ index }) => index);
}

test('the play button', async ({ page }) => {
  await addPlayers(page, MOVIE, 'off');
  await waitForState(page, 'ready');
  await settled(page); // the orb has landed
  expect(await checkLayout(page), 'text where it fits').toEqual([6, 7, 8, 9, 10, 11]);

  const text = await page.evaluate(() => window.players.at(-1)!.ov.querySelector('.txt')!.textContent);
  expect(text, 'no file name').toMatch(/^Flash movieClick to play · 30\d KB · 200 × 100$/);
});

test('an error', async ({ page }) => {
  await addPlayers(page, '/nothing.swf', 'on');
  await waitForState(page, 'error');
  await settled(page);
  await checkLayout(page);
});

test('loading, and waiting for the others', async ({ page }) => {
  await addPlayers(page, MOVIE, 'on');
  await page.waitForFunction(() => window.players.every((player) => player.ov.textContent.includes('%')));
  await settled(page);
  await checkLayout(page);

  await page.waitForFunction(
    () => window.players.some((player) => player.ov.textContent.includes('Waiting for another movie')),
    null,
    { timeout: 60_000 },
  );
  await checkLayout(page);
});

const addPlayer = (page: Page, url: string, config: Partial<ReflashedConfig>, background = '') =>
  page.evaluate(
    ({ url, config, background }) => {
      const player = window.Reflashed!.createPlayer(config);
      window.players = [player];
      window.progress = [];
      player.style.cssText = `width: 300px; height: 250px; background: ${background}`;
      player.addEventListener('reflashed-progress', (e) => {
        window.progress.push((e as CustomEvent<(typeof window.progress)[number]>).detail);
      });
      // how far down the orb's glass the water's surface is, in percent, each time it moves
      window.levels = [];
      new MutationObserver((changes) => {
        for (const { target } of changes) {
          const element = target as HTMLElement;
          if (element.className === 'level') {
            window.levels.push(parseFloat(element.style.transform.slice('translateY('.length)));
          }
        }
      }).observe(player.shadowRoot!, { subtree: true, attributeFilter: ['style'] });
      document.body.append(player);
      player.load(url).catch(() => {});
    },
    { url, config, background },
  );

test('the progress', async ({ page }) => {
  await addPlayer(page, MOVIE, { autoplay: 'on' });
  await waitForState(page, 'running');
  // the screen goes with the first frame
  await page.waitForFunction(() => window.players[0].ov.hidden);

  const progress = await page.evaluate(() => window.progress);
  const fractions = progress.map(({ fraction }) => fraction);
  expect(fractions, 'never goes back').toEqual([...fractions].sort((a, b) => a - b));

  const levels = await page.evaluate(() => window.levels);
  expect(new Set(levels).size, 'the water rises in steps').toBeGreaterThan(5);
  expect(levels, 'and never falls').toEqual([...levels].sort((a, b) => b - a));
  expect(levels.at(-1), 'full when the movie starts').toBe(0);
  const ofMovie = progress.filter(({ message }) => message === 'Downloading Flash movie');
  expect(ofMovie.length).toBeGreaterThan(5);
  for (const { loaded, total } of ofMovie) {
    expect(!loaded || total! > 300_000).toBe(true);
  }

  for (const { total } of progress.filter(({ message }) => message === 'Downloading the player')) {
    expect(total).toBeGreaterThan(1e7);
  }

  expect(progress.at(-1)!.message).toBe('Starting Flash movie');
});

test.describe('showLoading: false', () => {
  for (const [name, background, color] of [
    ['the page', '', [0x44, 0x55, 0x66]],
    ["the element's own colour", '#c04020', [0xc0, 0x40, 0x20]],
  ] as const) {
    test(`${name} shows until the first frame`, async ({ page }) => {
      await addPlayer(page, MOVIE, { autoplay: 'on', showLoading: false }, background);

      const seen = new Set<string>();
      let looks = 0;
      for (; looks < 400; looks++) {
        const pixel = await colorOfPage(page);
        const { isOver, hasScreen } = await page.evaluate(() => {
          const [{ state, instance, ov }] = window.players;
          return { isOver: !!instance?.player.frames || state === 'error', hasScreen: !ov.hidden };
        });
        if (isOver) {
          break;
        }

        seen.add(pixel + (hasScreen ? ' with a screen' : ''));
      }

      expect(looks).toBeGreaterThan(5);
      expect([...seen]).toEqual([color.join()]);

      // and then the movie does
      const stage = () =>
        page.evaluate(() => {
          const [{ state, canvas }] = window.players;
          return { state, opacity: getComputedStyle(canvas.parentElement!).opacity };
        });
      await expect.poll(stage).toEqual({ state: 'running', opacity: '1' });
    });
  }

  test('the play button and errors still show', async ({ page }) => {
    const screen = () =>
      page.evaluate(() => {
        const [{ ov }] = window.players;
        return ov.hidden ? null : ov.textContent;
      });

    await addPlayer(page, MOVIE, { autoplay: 'off', showLoading: false });
    await waitForState(page, 'ready');
    await expect.poll(screen).toMatch(/Click to play/);
    await addPlayer(page, '/nothing.swf', { autoplay: 'on', showLoading: false });
    await waitForState(page, 'error');
    await expect.poll(screen).toMatch(/failed to load/);
    expect(await screen(), 'no file name').not.toContain('nothing');
  });
});

/** The page's pixel at 100, 100, which is in the player. */
async function colorOfPage(page: Page): Promise<string> {
  const image = await page.screenshot({
    clip: { x: 100, y: 100, width: 1, height: 1 },
    scale: 'css',
  });
  const { data } = decode(image);
  return [...data.slice(0, 3)].join();
}

/** Everything a page's element hands down to what is inside it. */
const HANDED_DOWN = `reflashed-player {
  color: red; font: italic small-caps bold 30px/60px serif; letter-spacing: 3px; word-spacing: 9px; text-indent: 30px;
  text-transform: uppercase; text-align: right; text-shadow: 3px 3px red; white-space: pre; direction: rtl;
  cursor: wait; -webkit-text-fill-color: lime; -webkit-text-stroke: 1px blue; writing-mode: vertical-rl;
  caret-color: red; font-kerning: none; word-break: break-all; tab-size: 20; fill: lime; stroke: red }`;

test('what a page hands down to the player does not reach its screens', async ({ page }) => {
  await addPlayer(page, MOVIE, { autoplay: 'off' });
  await waitForState(page, 'ready');
  await settled(page);
  const player = page.locator('reflashed-player');
  const plain = await player.screenshot({ animations: 'disabled' });

  await page.addStyleTag({ content: HANDED_DOWN });
  expect((await player.screenshot({ animations: 'disabled' })).equals(plain)).toBe(true);
});
