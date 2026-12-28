// The extension in Chromium: what need not be tested in every browser (browsers.spec.ts).

import { once } from 'node:events';
import { existsSync } from 'node:fs';
import type { AddressInfo } from 'node:net';
import { expect, type Page, test } from '@playwright/test';
import { WebSocketServer } from 'ws';
import type { Settings } from '../../src/options-page/settings';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { PLAYER_WASM_MT } from '../../scripts/paths';
import { colorOnScreen } from '../lib/pixels';
import { addStandIn, offerScript } from '../userscript/managers';
import { Chromium, type MovieElement, movieState } from './browser';
import { movieFile, type Sites, startSites } from './pages';

// one browser for them all
test.describe.configure({ mode: 'default' });

let browser: Chromium;
let sites: Sites;
test.beforeAll(async () => {
  sites = await startSites();
  browser = await Chromium.start();
});
test.afterAll(async () => {
  await browser?.close();
  await sites?.close();
});

/** Opens a page and waits for its movie. */
async function openMovie(address: string): Promise<Page> {
  const tab = await browser.open(sites.server.url(address));
  expect(await movieState(tab)).toBe('running');
  return tab.page;
}

// ---- when movies start

test('where sound needs a click, a hidden movie for scripts starts and the visible one waits', async () => {
  const page = await browser.context.newPage();
  await page.addInitScript(() => {
    Object.defineProperty(navigator, 'userActivation', { value: null });
    Object.defineProperty(navigator, 'getAutoplayPolicy', { value: () => 'disallowed' });
  });
  await page.goto(sites.server.url('/helper'));
  // by when the movie for scripts has played a while, the visible one would have started too, were it not waiting
  await page.waitForFunction(
    () => ((document.getElementById('movie') as MovieElement).instance?.player.frames ?? 0) > 30,
  );
  expect(await page.evaluate(() => (document.getElementById('visible') as MovieElement).state)).toBe('ready');
  await page.close();
});

test('which elements it takes', async () => {
  const page = await openMovie('/forms');
  const names = await page.evaluate(() =>
    ['movie', 'in-video', 'youtube'].map((id) => document.getElementById(id)!.localName),
  );
  expect(names, 'Flash inside <video> and YouTube stay').toEqual(['ruffle-embed', 'embed', 'embed']);
  await page.close();
});

// ---- beside other copies of the player

test('a page that sets its own options keeps the other defaults', async () => {
  // without `autoplay`, the movie would wait for a click
  await (await openMovie('/own-config')).close();
});

test('on a page with its own copy of the player, the element has the name that the page knows', async () => {
  for (const [address, name] of [
    ['/own-player', 'reflashed-player'],
    ['/own-player-ruffle', 'ruffle-embed'],
  ]) {
    const page = await openMovie(address);
    expect(await page.evaluate(() => document.getElementById('movie')!.localName), address).toBe(name);
    await page.close();
  }
});

test("when Ruffle's extension loads, the page and window.RufflePlayer are its to take", async () => {
  const page = await browser.context.newPage();
  await page.goto(sites.server.url('/own-player'));
  await expect(page.locator('reflashed-player')).toHaveCount(1);
  await page.evaluate(`window.postMessage({ to: 'ruffle_page', data: { type: 'load' } }, '*')`);
  await expect(page.locator('reflashed-player')).toHaveCount(0);
  await expect(page.locator('embed')).toHaveCount(1);

  // what Ruffle does next
  const kept = await page.evaluate(`
    const before = window.RufflePlayer;
    window.RufflePlayer = { theirs: true };
    [before === undefined, window.RufflePlayer.theirs]`);
  expect(kept).toEqual([true, true]);
  await page.close();
});

test("where Ruffle's extension heard of its loading first, it starts after all", async () => {
  const page = await browser.context.newPage();
  await page.goto(sites.server.url('/own-player'));
  await expect(page.locator('reflashed-player')).toHaveCount(1);
  // what Ruffle does with the RufflePlayer that it finds, and then we hear the message
  const got = await page.evaluate(`(async () => {
    const found = window.RufflePlayer;
    const theirs = { sources: found.sources, config: found.config, invoked: found.invoked };
    window.RufflePlayer = theirs;
    theirs.sources.extension = {};
    window.postMessage({ to: 'ruffle_page', data: { type: 'load' } }, '*');
    await new Promise((resolve) => setTimeout(resolve, 100));
    return [window.RufflePlayer === theirs, theirs.invoked];
  })()`);
  expect(got).toEqual([true, false]);
  await page.close();
});

test('with the userscript too, one of them takes the page, without errors', async () => {
  const both = await Chromium.start();
  const script = await offerScript(sites.server);
  try {
    await addStandIn(both, script.file);
    const page = await both.context.newPage();
    const errors: string[] = [];
    page.on('pageerror', (error) => errors.push(error.message));
    await page.goto(sites.server.url('/plain'));
    await page.waitForFunction(() => (document.getElementById('movie') as MovieElement).state === 'running');
    expect(await page.locator('ruffle-embed').count()).toBe(1);
    expect(errors).toEqual([]);
  } finally {
    await both.close();
    await script.remove();
  }
});

// ---- Ruffle's API

type RufflePlayer = MovieElement & {
  ruffle(): {
    callExternalInterface(name: string): string[];
    load(options: { url: string }): Promise<void>;
    loadedConfig: Record<string, unknown>;
    metadata: Record<string, unknown>;
    readyState: number;
    suspended: boolean;
  };
};

/** What ruffleopt.swf says of itself (tests/movies/src/ruffleopt.hx). */
async function lookAt(page: Page, id: string) {
  const answer = await page.evaluate(
    (id) => (document.getElementById(id) as RufflePlayer).ruffle().callExternalInterface('look'),
    id,
  );
  const [scaleMode, , version, keys, frames, milliseconds, , , a, textWidth] = answer;
  return {
    scaleMode,
    version,
    keys,
    a,
    textWidth: Number(textWidth),
    frames: Number(frames),
    milliseconds: Number(milliseconds),
  };
}

const barsOf = (page: Page, id: string) =>
  page.evaluate(
    (id) =>
      [...document.getElementById(id)!.shadowRoot!.querySelectorAll<HTMLElement>('.bar')].map(
        (bar) => `${bar.offsetWidth}x${bar.offsetHeight}`,
      ),
    id,
  );

test.describe("Ruffle's options", () => {
  let page: Page;
  test.beforeAll(async () => {
    page = await browser.context.newPage();
    await page.addInitScript(() => {
      Object.assign(window, { isPadPressed: false });
      const buttons = () =>
        Array.from({ length: 16 }, (_, i) => ({
          pressed: i === 0 && (window as unknown as { isPadPressed: boolean }).isPadPressed,
        }));
      navigator.getGamepads = () => [null, { buttons: buttons() } as unknown as Gamepad];
    });
    await page.goto(sites.server.url('/ruffle-options'));
    await page.waitForFunction(
      () =>
        ['a', 'b', 'c'].every((id) => {
          const player = document.getElementById(id) as (RufflePlayer & { look?: unknown }) | null;
          const frames = player?.instance?.player.frames ?? 0;
          return player?.state === 'running' && typeof player.look === 'function' && frames > 10;
        }),
      null,
      { timeout: 60_000 },
    );
  });
  test.afterAll(() => page?.close());

  const colorIn = (id: string, x: number) => colorOnScreen(page.locator(`#${id}`), x, 50);

  test('forceScale keeps the scale that the page gives; letterbox', async () => {
    await expect.poll(() => colorIn('a', 80)).toEqual([0, 255, 0]);
    expect(await colorIn('a', 30)).toEqual([0, 0, 0]);
    expect(await barsOf(page, 'a')).toEqual(['50x100', '50x100']);
    expect((await lookAt(page, 'a')).a).toBe('1 & 2');
  });

  test("without them the movie's own noScale stays, and what is outside its stage shows", async () => {
    expect((await lookAt(page, 'b')).scaleMode).toBe('noScale');
    await expect.poll(() => colorIn('b', 80)).toEqual([255, 0, 0]);
    expect(await colorIn('b', 95)).toEqual([0, 0, 255]);
    expect(await barsOf(page, 'b')).toEqual([]);
  });

  test('fontSources, defaultFonts', async () => {
    expect((await lookAt(page, 'b')).textWidth, 'in Arial').toBeLessThan(28);
    expect((await lookAt(page, 'c')).textWidth, 'in a typewriter font').toBe(72);
  });

  test('urlRewriteRules, playerVersion, parameters as text', async () => {
    const { scaleMode, version } = await lookAt(page, 'c');
    expect(version).toMatch(/9,0,0,0$/);
    expect(scaleMode, 'it has show=1').toBe('showAll');
  });

  test('frameRate', async () => {
    // over each second of the movie's own clock; it asks for 50 in place of 20
    let before = await lookAt(page, 'c');
    const rate = async () => {
      const after = await lookAt(page, 'c');
      const milliseconds = after.milliseconds - before.milliseconds;
      if (milliseconds < 1000) {
        return 0;
      }

      const perSecond = ((after.frames - before.frames) / milliseconds) * 1000;
      before = after;
      return perSecond;
    };
    await expect.poll(rate, { timeout: 20_000 }).toBeGreaterThan(26);
    const other = await lookAt(page, 'b');
    expect((other.frames / other.milliseconds) * 1000).toBeLessThan(24);
  });

  test("letterbox from the player's own config", async () => {
    expect(await barsOf(page, 'c')).toEqual(['50x100', '50x100']);
  });

  test('gamepadButtonMapping', async () => {
    await page.bringToFront();
    for (const [isPadPressed, keys] of [
      [true, '+32'],
      [false, '+32-32'],
    ] as const) {
      await page.evaluate((isPadPressed) => Object.assign(window, { isPadPressed }), isPadPressed);
      await expect.poll(async () => (await lookAt(page, 'c')).keys).toBe(keys);
    }
  });

  test("keys from the page's own controls", async () => {
    await page.locator('#b').click();
    await page.evaluate(() => {
      const send = (target: EventTarget, type: string, key: KeyboardEventInit) =>
        target.dispatchEvent(new KeyboardEvent(type, { bubbles: true, ...key }));
      send(window, 'keydown', { key: 'ArrowLeft', code: 'ArrowLeft', keyCode: 37 });
      send(document, 'keyup', { key: 'ArrowLeft', code: 'ArrowLeft' });

      const player = document.getElementById('a')!;
      send(player, 'keydown', { code: 'KeyA', key: 'a' });
      send(player, 'keyup', { code: 'KeyA', key: 'a' });
    });
    // sent last
    await expect.poll(async () => (await lookAt(page, 'a')).keys, 'to a player').toBe('+65-65');
    expect((await lookAt(page, 'b')).keys, 'to the page: the movie with the focus').toBe('+37-37');
  });

  test('loadedConfig, metadata, readyState', async () => {
    const found = await page.evaluate(() => {
      const { loadedConfig, metadata, readyState, suspended } = (
        document.getElementById('a') as RufflePlayer
      ).ruffle();
      const { forceScale, maxExecutionDuration, wmode } = loadedConfig;
      const { width, height, isActionScript3, swfVersion } = metadata;
      return {
        config: { forceScale, maxExecutionDuration, wmode },
        movie: { width, height, isActionScript3, swfVersion },
        readyState,
        suspended,
      };
    });
    expect(found).toEqual({
      config: { forceScale: true, maxExecutionDuration: 15, wmode: 'window' },
      movie: { width: 100, height: 50, isActionScript3: true, swfVersion: 13 },
      readyState: 2,
      suspended: false,
    });
  });
});

test("a server in the page's socketProxy needs no policy file, which Ruffle never asks for", async () => {
  const server = new WebSocketServer({ port: 0, host: '127.0.0.1' });
  await once(server, 'listening');
  const asked: string[] = [];
  server.on('connection', (socket) =>
    socket.on('message', (data) => {
      const text = String(data);
      asked.push(text);
      // as Waddle Forever's: it answers a question for the policy file by hanging up
      if (text.startsWith('<policy-file-request')) {
        socket.close();
      } else {
        socket.send(Buffer.from('<welcome/>\0'));
      }
    }),
  );

  const page = await openMovie(`/ruffle-socket?${(server.address() as AddressInfo).port}`);
  const log = () =>
    page.evaluate(() => (document.getElementById('movie') as MovieElement & { log(): string }).log());
  await expect.poll(log).toBe('open, <welcome/>');
  expect(asked).toEqual(['<hello/>\0']);
  await page.close();
  server.close();
});

test('a page without Ruffle: its scripts find no more than Flash has', async () => {
  const page = await openMovie('/flash-only');
  const keys = () =>
    page.evaluate(() => (document.getElementById('movie') as unknown as { look(): string[] }).look()[3]);
  await page.waitForFunction(() => 'look' in document.getElementById('movie')!);

  const found = await page.evaluate(() => {
    const movie = document.getElementById('movie') as unknown as Record<string, unknown> & Element;
    for (const target of [movie, document, window]) {
      for (const type of ['keydown', 'keyup']) {
        target.dispatchEvent(new KeyboardEvent(type, { key: 'a', code: 'KeyA', keyCode: 65, bubbles: true }));
      }
    }

    return {
      members: ['reload', 'enterFullscreen', 'isFullscreen', 'loadedConfig'].map(
        (name) => typeof movie[name],
      ),
      fetched: (window as unknown as { fetched: string[] }).fetched,
    };
  });
  expect(found).toEqual({ members: Array(4).fill('undefined'), fetched: [] });

  await page.locator('#movie').click();
  await page.keyboard.press('b');
  await expect.poll(keys, "the visitor's keys only").toBe('+66-66');
  await page.close();
});

test("a page's own fetch(), other movies, and an element taken out and put back", async () => {
  const page = await openMovie('/own-fetch');
  const found = await page.evaluate(() => {
    const { loaded, movieData, RufflePlayer } = window as unknown as {
      loaded: boolean;
      movieData: { width: number; height: number; numFrames: number };
      RufflePlayer: { sources: { extension?: unknown } };
    };
    return {
      loaded,
      hasData: movieData.width > 0 && movieData.height > 0 && movieData.numFrames > 0,
      hasSource: !!RufflePlayer.sources.extension,
    };
  });
  expect(found).toEqual({ loaded: true, hasData: true, hasSource: true });

  const waitFor = (test: (page: { player: RufflePlayer; first: ReflashedPlayer['instance'] }) => boolean) =>
    page.waitForFunction(`(${test})(window)`, null, { timeout: 20_000 });

  await page.evaluate(() => {
    const player = document.getElementById('movie') as RufflePlayer;
    Object.assign(window, { player, first: player.instance });
    void player.ruffle().load({ url: '/movies/st3dtri60.swf' });
  });
  await waitFor(({ player, first }) => {
    return !!player.instance && player.instance !== first && player.state === 'running';
  });

  await page.evaluate(() => (window as unknown as { player: Element }).player.remove());
  await waitFor(({ player }) => !player.instance);

  await page.evaluate(() => document.body.append((window as unknown as { player: Element }).player));
  await waitFor(({ player }) => !!player.instance && player.state === 'running');
  await page.close();
});

// ---- the loading screen

test('the loading screen: by the page, or as the visitor wants it', async () => {
  const seenAt = async (address: string) => {
    const page = await openMovie(address);
    const seen = await page.evaluate(() => (window as unknown as { seen: string[] }).seen.join());
    await page.close();
    return seen;
  };

  const choose = async (value: 'true' | 'false' | '') => {
    const { page } = await browser.open(browser.page('options.html'));
    await page.selectOption('[data-opt=showLoading]', value);
    const stored = () =>
      page.evaluate(async () => (await chrome.storage.sync.get<Partial<Settings>>('opts')).opts?.showLoading);
    await expect.poll(stored).toBe(value ? value === 'true' : undefined);
    await page.close();
  };

  const SCREEN = /^(page,)?screen$/;
  expect(await seenAt('/splash')).toMatch(SCREEN);
  await choose('false');
  expect(await seenAt('/splash'), 'hidden by the visitor').toBe('page');
  await choose('true');
  expect(await seenAt('/no-splash'), 'shown by the visitor').toMatch(SCREEN);
  await choose('');
  expect(await seenAt('/no-splash')).toBe('page');
});

// ---- its own pages

test('a file from the computer is trusted', async () => {
  const { page } = await browser.open(browser.page('player.html'));
  const [chooser] = await Promise.all([page.waitForEvent('filechooser'), page.click('#pick')]);
  await chooser.setFiles(movieFile('ruffleopt.swf'));
  // the movie paints this only as a trusted local file
  await expect
    .poll(() => colorOnScreen(page.locator('reflashed-player')), { timeout: 45_000 })
    .toEqual([0, 255, 255]);
  await page.close();
});

test('its player page paints with helper threads', async () => {
  test.skip(!existsSync(PLAYER_WASM_MT), `no ${PLAYER_WASM_MT}`);
  const { page } = await browser.open(browser.page('player.html'));
  const [chooser] = await Promise.all([page.waitForEvent('filechooser'), page.click('#pick')]);
  // draws many large pictures, which are shared out
  await chooser.setFiles(movieFile('threads.swf'));
  const jobsDone = () =>
    page.evaluate(() => {
      const movie = document.querySelector<ReflashedPlayer>('reflashed-player');
      return movie?.instance?.player.exports?.reflashed_helper_jobs?.() ?? 0;
    });
  await expect.poll(jobsDone, { timeout: 45_000 }).toBeGreaterThan(100);
  await page.close();
});

test('a movie at its original size stays inside a smaller window', async () => {
  const { page } = await browser.open(browser.page('player.html'));
  const [chooser] = await Promise.all([page.waitForEvent('filechooser'), page.click('#pick')]);
  await chooser.setFiles(movieFile('ruffleopt.swf'));
  await page.click('#size', { timeout: 45_000 });
  const boxes = () =>
    page.evaluate(() => {
      const box = (selector: string) => document.querySelector(selector)!.getBoundingClientRect();
      const stage = box('#stage');
      const player = box('reflashed-player');
      const inside =
        player.top >= stage.top - 1 &&
        player.left >= stage.left - 1 &&
        player.right <= stage.right + 1 &&
        player.bottom <= stage.bottom + 1;
      return { inside, width: player.width, ratio: player.width / player.height };
    });
  const whole = await boxes();
  await page.setViewportSize({ width: whole.width / 2, height: 600 });
  // the width is cut at once, the height follows when the page has seen the resize
  await expect.poll(async () => (await boxes()).ratio, 'the same shape').toBeCloseTo(whole.ratio, 1);
  const small = await boxes();
  expect(small.width).toBeLessThanOrEqual(whole.width / 2);
  expect(small.inside, 'not over the header or out at the sides').toBe(true);
  await page.close();
});

test('no script opens Global Settings without a click', async () => {
  const page = await openMovie('/plain');
  const refusal = page.waitForEvent('console', (message) =>
    message.text().includes('only after a click or a key'),
  );
  await page.evaluate(() => {
    const { instance } = document.getElementById('movie') as MovieElement;
    void window.FlashSettings!.show(instance!.player, 4);
  });
  await refusal;
  expect((await browser.tabs()).filter((url) => url.endsWith('/options.html'))).toEqual([]);
  await page.close();
});

test('the popup', async () => {
  const movie = await openMovie('/plain');
  const { page: popup } = await browser.open(browser.page('popup.html'));
  await expect(popup.locator('#status')).toHaveText('This page can’t have Flash movies.');
  await expect(popup.locator('#on')).toBeChecked();
  await expect(popup.locator('#grant')).toBeHidden();

  // as over the page with the movie: the popup is a tab here, so that page has to be the active one
  await movie.bringToFront();
  await popup.reload();
  await expect(popup.locator('#status')).toHaveText('One Flash movie on this page.');
  await expect(popup.locator('#host')).toHaveText('localhost');
  // the switch itself is drawn over the checkbox
  await popup.locator('#site').evaluate((box: HTMLInputElement) => box.click());
  await expect(popup.locator('#reload')).toBeVisible();
  const settings = () => popup.evaluate(() => chrome.storage.sync.get<Partial<Settings>>('off'));
  expect(await settings()).toEqual({ off: { localhost: true } });
  await popup.locator('#site').evaluate((box: HTMLInputElement) => box.click());
  await expect.poll(settings).toEqual({ off: {} });
  await popup.close();
  await movie.close();
});

test('the options page', async () => {
  const { page } = await browser.open(browser.page('options.html'));
  await expect(page.locator('#enabled')).toBeChecked();
  await expect(page.locator('#grant')).toBeHidden();
  await page.close();
});
