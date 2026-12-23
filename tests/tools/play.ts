// Plays a movie on the test page and does things to it, one step after the other:
//
//   npm run play -- game.swf 'click 100 50' 'hold ArrowRight 2' 'fps 5' 'shot out.png'
//
// Steps (points are in pixels from the stage's top left, times in seconds):
//   wait <s>                       click <x> <y> [left|right|middle]     move <x> <y>
//   drag <x> <y> <x> <y>           wheel <x> <y> <pixels>                key <key> [<s> held]
//   hold <key>[+<key>...] <s>      as a keyboard does, with repeats      type <text>
//   menu [<item>]                  prints the context menu, or picks from it
//   resize <width> <height>        reload                                shot <file.png>
//   pixel [<x> <y>]                the colour there                      eval <JavaScript>
//   fps <s>                        frames a second, and how busy the player is
//   profile <s> <file.cpuprofile>  for the Performance panel of Chrome's developer tools
//   memory <s> <times>             of the player and of JavaScript, that often
// Without any: wait 3, pixel.
//
// --query 'jit=0&trace' : options of the test page (src/testpage/index.ts)
// --second <file.swf>   : plays in another tab (LocalConnection)
// --init <file.js>      : runs on the page first
// --dpr <n>             : device pixels for each of the page's
// --log                 : what the page logs
// REFLASHED_WASM=<air_player.wasm> plays on another build of the player. What movies report (report?m=...) is printed.

import { writeFile } from 'node:fs/promises';
import path from 'node:path';
import { setTimeout as sleep } from 'node:timers/promises';
import { parseArgs } from 'node:util';
import { chromium, type Page } from '@playwright/test';
import type { FlashPlayer } from '../../src/player/options';
import { CHROMIUM } from '../lib/browser';
import { TestServer } from '../lib/server';
import { stageState, waitForFrames } from '../lib/stage';

const { values: options, positionals } = parseArgs({
  allowPositionals: true,
  options: {
    query: { type: 'string', default: '' },
    second: { type: 'string' },
    init: { type: 'string' },
    dpr: { type: 'string' },
    log: { type: 'boolean', default: false },
  },
});
const [movie, ...steps] = positionals;

/** The test page's player takes the size as well. */
type TestPlayer = { resize(width: number, height: number): void };

const MB = 1024 * 1024;
const REPEAT_AFTER = 500;
const REPEAT_EVERY = 33;

/** What the player has done so far. */
const progress = (page: Page) =>
  page.evaluate(() => {
    const { frames, busyMs, host, error } = window.player as FlashPlayer;
    return {
      frames,
      busy: busyMs,
      time: performance.now(),
      presents: host!.stats().presents,
      memory: host!.memoryBytes(),
      error,
    };
  });

/** Where a point of the stage is on the page. */
async function onPage(page: Page, x: string, y: string): Promise<[number, number]> {
  const { x: left, y: top } = (await page.locator('#stage').boundingBox())!;
  return [left + Number(x), top + Number(y)];
}

async function measure(page: Page, seconds: string): Promise<void> {
  const before = await progress(page);
  await sleep(Number(seconds) * 1000);
  const after = await progress(page);

  const time = after.time - before.time;
  const frames = after.frames - before.frames;
  const busy = after.busy - before.busy;
  const perSecond = (count: number) => ((count * 1000) / time).toFixed(1);
  console.log(
    `${perSecond(frames)} frames a second, ${perSecond(after.presents - before.presents)} of them drawn; ` +
      `${(busy / frames).toFixed(2)} ms each, busy ${((100 * busy) / time).toFixed(0)} %; ` +
      `${(after.memory / MB).toFixed(0)} MB`,
  );
}

async function profile(page: Page, seconds: string, file: string): Promise<void> {
  const devTools = await page.context().newCDPSession(page);
  await devTools.send('Profiler.enable');
  await devTools.send('Profiler.setSamplingInterval', { interval: 500 });
  await devTools.send('Profiler.start');
  await measure(page, seconds);
  const { profile } = await devTools.send('Profiler.stop');
  await writeFile(file, JSON.stringify(profile));
}

async function watchMemory(page: Page, seconds: string, times: string): Promise<void> {
  const devTools = await page.context().newCDPSession(page);
  for (let i = 1; i <= Number(times); i++) {
    await sleep(Number(seconds) * 1000);
    const { frames, memory } = await progress(page);
    const { usedSize } = await devTools.send('Runtime.getHeapUsage');
    console.log(
      `${i * Number(seconds)} s: ${frames} frames, player ${(memory / MB).toFixed(0)} MB, ` +
        `JavaScript ${(usedSize / MB).toFixed(1)} MB`,
    );
  }
}

async function hold(page: Page, keys: string, seconds: string): Promise<void> {
  const names = keys.split('+');
  for (const key of names) {
    await page.keyboard.down(key);
  }

  const end = performance.now() + Number(seconds) * 1000;
  await sleep(Math.min(REPEAT_AFTER, Number(seconds) * 1000));
  while (performance.now() < end) {
    await page.keyboard.down(names.at(-1)!);
    await sleep(REPEAT_EVERY);
  }

  for (const key of names) {
    await page.keyboard.up(key);
  }
}

/** The context menu is open after `click <x> <y> right`. */
async function contextMenu(page: Page, wanted: string): Promise<void> {
  const items = page.locator('#flash-ctxmenu-host li');
  if (wanted) {
    await items.filter({ hasText: wanted }).last().locator('button, label').first().click();
    return;
  }

  const labels = await items.evaluateAll((items) =>
    items.map((item) => {
      if (item.getAttribute('role') === 'separator') {
        return '----';
      }

      const isChecked = !!item.querySelector(':scope > input:checked');
      const label = item.querySelector(':scope > button, :scope > label') ?? item.firstChild;
      return `${isChecked ? '* ' : ''}${label?.textContent}${item.ariaDisabled ? ' (disabled)' : ''}`;
    }),
  );
  console.log(labels.join('\n') || 'no menu');
}

const STEPS: Record<string, (page: Page, ...args: string[]) => Promise<unknown>> = {
  wait: (_page, seconds) => sleep(Number(seconds) * 1000),
  click: async (page, x, y, button = 'left') =>
    page.mouse.click(...(await onPage(page, x, y)), { button: button as 'left' }),
  move: async (page, x, y) => page.mouse.move(...(await onPage(page, x, y)), { steps: 4 }),
  drag: async (page, fromX, fromY, toX, toY) => {
    await page.mouse.move(...(await onPage(page, fromX, fromY)));
    await page.mouse.down();
    await page.mouse.move(...(await onPage(page, toX, toY)), { steps: 8 });
    await page.mouse.up();
  },
  wheel: async (page, x, y, pixels) => {
    await page.mouse.move(...(await onPage(page, x, y)));
    await page.mouse.wheel(0, Number(pixels));
  },
  key: (page, key, seconds = '0.08') => page.keyboard.press(key, { delay: Number(seconds) * 1000 }),
  hold,
  type: (page, ...words) => page.keyboard.type(words.join(' '), { delay: 120 }),
  menu: (page, ...words) => contextMenu(page, words.join(' ')),
  resize: (page, width, height) =>
    page.evaluate(([w, h]) => (window.player as TestPlayer).resize(w, h), [Number(width), Number(height)]),
  reload: async (page) => {
    await page.reload();
    await waitForFrames(page);
  },
  shot: (page, file) => page.locator('#stage').screenshot({ path: file }),
  pixel: async (page, x = '160', y = '120') =>
    console.log(`pixel ${x} ${y}:`, JSON.stringify((await stageState(page, Number(x), Number(y))).pixel)),
  eval: async (page, ...words) => console.log(await page.evaluate(words.join(' '))),
  fps: measure,
  profile,
  memory: watchMemory,
};

function parse(step: string): (page: Page) => Promise<unknown> {
  const [name, ...args] = step.trim().split(/\s+/);
  if (!(name in STEPS)) {
    throw new Error(`no such step: ${step}`);
  }

  return (page) => STEPS[name](page, ...args);
}

/** Opens a movie from anywhere, with the files beside it, on the test page. */
async function open(page: Page, server: TestServer, file: string, folder: string): Promise<void> {
  server.folder(`/${folder}/`, path.dirname(path.resolve(file)));
  page.on('pageerror', (e) => console.log(`error on the page: ${e.message}`));
  page.on('console', (message) => {
    if (options.log) {
      console.log(`[${folder}] ${message.text()}`);
    }
  });

  const swf = encodeURIComponent(`/${folder}/${path.basename(file)}`);
  await page.goto(server.url(`/air.html?swf=${swf}&test=1&log=0&${options.query}`));
  await waitForFrames(page, 2);
}

if (!movie) {
  console.log("usage: npm run play -- <movie.swf> ['<step>'...] (see tests/tools/play.ts)");
  process.exit(1);
}

const actions = (steps.length ? steps : ['wait 3', 'pixel']).map(parse);
const server = await new TestServer().start();
const browser = await chromium.launch(CHROMIUM);
try {
  const context = await browser.newContext({
    deviceScaleFactor: options.dpr ? Number(options.dpr) : undefined,
  });
  if (options.init) {
    await context.addInitScript({ path: options.init });
  }

  const page = await context.newPage();
  await open(page, server, movie, 'movie');
  if (options.second) {
    await open(await context.newPage(), server, options.second, 'second');
  }

  for (const act of actions) {
    await act(page);
  }

  const { frames, error } = await stageState(page);
  console.log(`${frames} frames${error ? `, stopped: ${error}` : ''}`);
  process.exitCode = error ? 1 : 0;
} finally {
  await browser.close();
  await server.stop();
  server.reports.forEach((report) => console.log(`report: ${report}`));
}
