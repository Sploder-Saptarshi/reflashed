// Random mouse, wheel, keyboard, text, size, focus, pause and volume input on <reflashed-player>; prints the movies that
// stop, trap or hang, with the last inputs. A seed gives the same inputs, though not at the same moments.
//
//   npm run fuzz:input -- [options] <movie.swf>...
//
//   --first <seed>   the first seed (0); each plays the next movie
//   --count <n>      how many (100)
//   --inputs <n>     for each (120)
//   --show           every result

import path from 'node:path';
import { setTimeout as sleep } from 'node:timers/promises';
import { parseArgs } from 'node:util';
import type { Browser, Page } from '@playwright/test';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { createRandom, type Random } from '../lib/random';
import { TestServer } from '../lib/server';
import { runSeeds, TRAP, withTimeout } from './runs';

const { values: options, positionals: movies } = parseArgs({
  allowPositionals: true,
  options: {
    first: { type: 'string', default: '0' },
    count: { type: 'string', default: '100' },
    inputs: { type: 'string', default: '120' },
    show: { type: 'boolean', default: false },
  },
});
if (!movies.length) {
  console.error('Which movies?');
  process.exit(2);
}

const WIDTH = 550;
const HEIGHT = 400;
const RUNS_PER_BROWSER = 20;
const HANG_MS = 60_000;
const LOAD_MS = 5_000;
const LAST_INPUTS = 6;

const KEYS = [
  ...['Enter', 'Space', 'Tab', 'Escape', 'Backspace', 'Delete', 'Home', 'End', 'PageUp', 'PageDown', 'F1'],
  ...['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'a', 'Z', '5'],
  ...['Shift+ArrowLeft', 'Shift+End', 'Shift+Tab'],
  ...['Control+a', 'Control+c', 'Control+x', 'Control+v', 'Control+z'],
];

/** Links and windows of the movies lead nowhere. */
const PAGE = `<!DOCTYPE html>
<body style="margin: 0">
  <script>
    addEventListener('click', (e) => e.target.closest?.('a') && e.preventDefault(), true);
    window.open = () => null;
    window.Reflashed = { config: { autoplay: 'on', scriptStuck: 'continue' } };
  </script>
  <script src="/reflashed.js"></script>
  <reflashed-player id="player" style="display: block; width: ${WIDTH}px; height: ${HEIGHT}px"></reflashed-player>
  <textarea id="text"></textarea>`;

declare global {
  interface Window {
    /** Why the player stopped. */
    stopped: string[];
  }
}

const withPlayer = <T>(page: Page, action: (player: ReflashedPlayer, value: T) => void, value: T) =>
  page.evaluate(
    ([source, value]) => {
      const action = (0, eval)(`(${source})`);
      action(document.getElementById('player'), value);
    },
    [action.toString(), value] as const,
  );

interface Input {
  /** How often it is chosen, of a thousand. */
  share: number;
  name: string;
  /** Does it, and gives what it did. */
  act(page: Page, random: Random): Promise<unknown>;
}

/** A point on the player, or a little beside it. */
const point = (random: Random): [x: number, y: number] => [random(WIDTH + 20) - 10, random(HEIGHT + 20) - 10];

const INPUTS: Input[] = [
  {
    share: 250,
    name: 'move',
    async act({ mouse }, random) {
      const [x, y] = point(random);
      await mouse.move(x, y, { steps: 1 + random(4) });
      return [x, y];
    },
  },
  {
    share: 200,
    name: 'click',
    async act({ mouse }, random) {
      const [x, y] = point(random);
      const button = random(8) === 0 ? 'right' : 'left';
      const clickCount = 1 + random(3);
      await mouse.click(x, y, { button, clickCount });
      return [x, y, button, clickCount];
    },
  },
  {
    share: 100,
    name: 'drag',
    async act({ mouse }, random) {
      const [from, to] = [point(random), point(random)];
      await mouse.move(...from);
      await mouse.down();
      await mouse.move(...to, { steps: 5 });
      await mouse.up();
      return [from, to];
    },
  },
  {
    share: 100,
    name: 'wheel',
    async act({ mouse }, random) {
      const pixels = random(600) - 300;
      await mouse.wheel(0, pixels);
      return pixels;
    },
  },
  {
    share: 230,
    name: 'key',
    async act({ keyboard }, random) {
      const key = KEYS[random(KEYS.length)];
      await keyboard.press(key);
      return key;
    },
  },
  { share: 30, name: 'type', act: ({ keyboard }) => keyboard.type('Hello wörld 123') },
  {
    share: 40,
    name: 'size',
    async act(page, random) {
      const size = [random(900), random(700)];
      await withPlayer(
        page,
        ({ style }, [width, height]) => {
          style.width = `${width}px`;
          style.height = `${height}px`;
        },
        size,
      );
      return size;
    },
  },
  {
    share: 20,
    name: 'focus',
    async act(page, random) {
      const target = ['#text', '#player'][random(2)];
      await page.focus(target).catch(() => {});
      return target;
    },
  },
  {
    share: 15,
    name: 'pause',
    act: (page) =>
      withPlayer(
        page,
        (player) => {
          player.pause();
          setTimeout(() => player.resume(), 30);
        },
        null,
      ),
  },
  {
    share: 15,
    name: 'volume',
    async act(page, random) {
      const volume = random(101) / 100;
      await withPlayer(page, (player, volume) => (player.volume = volume), volume);
      return volume;
    },
  },
];

const ALL_SHARES = INPUTS.reduce((sum, { share }) => sum + share, 0);

function chooseInput(random: Random): Input {
  let left = random(ALL_SHARES);
  return INPUTS.find(({ share }) => (left -= share) < 0)!;
}

async function openPlayer(page: Page, movie: string): Promise<void> {
  await page.goto(server.url('/player'));
  await page.evaluate(
    async ([movie, timeout]) => {
      await customElements.whenDefined('reflashed-player');
      const player = document.getElementById('player') as ReflashedPlayer;
      window.stopped = [];
      player.addEventListener('reflashed-state', (e) => {
        const { state, message } = (e as CustomEvent).detail;
        if (state === 'error') {
          window.stopped.push(message ?? 'error');
        }
      });
      await Promise.race([player.load(movie), new Promise((done) => setTimeout(done, timeout))]);
    },
    [movie, LOAD_MS] as const,
  );
}

async function run(browser: Browser, seed: number): Promise<string | null> {
  const random = createRandom(seed);
  const index = seed % movies.length;
  const problems: string[] = [];
  const done: string[] = [];

  const page = await browser.newPage();
  page.on('crash', () => problems.push('the page crashed'));
  page.on('pageerror', (e) => problems.push(e.stack ?? e.message));
  page.on('dialog', (dialog) => void dialog.dismiss().catch(() => {}));
  page.on('popup', (popup) => void popup.close().catch(() => {}));
  page.on('console', (message) => {
    if (TRAP.test(message.text())) {
      problems.push(message.text());
    }
  });

  const play = async () => {
    await openPlayer(page, `/movie/${index}/movie.swf`);
    await sleep(300);

    for (let i = 0; i < Number(options.inputs) && !problems.length; i++) {
      const { name, act } = chooseInput(random);
      done.push(`${name} ${(await act(page, random)) ?? ''}`);
      if (i % 10 === 0) {
        await sleep(40);
      }
    }

    problems.push(...(await page.evaluate(() => window.stopped)));
    if (random(3) === 0) {
      await withPlayer(page, (player) => player.remove(), null);
      await sleep(100);
    }
  };

  await withTimeout(play(), HANG_MS).catch((e: Error) => problems.push(e.message));
  await page.close().catch(() => {});

  if (options.show) {
    console.log(seed, movies[index], problems.length ? 'BAD' : 'ok');
  }

  return problems.length
    ? `${movies[index]}: ${problems.join(' | ')}\n  after ${done.slice(-LAST_INPUTS).join('; ')}`
    : null;
}

const server = await new TestServer().start();
server.page('/player', PAGE);
movies.forEach((movie, i) => {
  server.file(`/movie/${i}/movie.swf`, movie);
  // and what is beside it
  server.folder(`/movie/${i}/`, path.dirname(movie));
});

const bad = await runSeeds({
  first: Number(options.first),
  count: Number(options.count),
  perBrowser: RUNS_PER_BROWSER,
  run,
});
await server.stop();
process.exitCode = bad ? 1 : 0;
