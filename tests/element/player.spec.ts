// <reflashed-player>: states, events, pause and volume.

import { IS_ISOLATED } from '../../scripts/paths';
import type { Page } from '@playwright/test';
import { colorAt, openPage } from '../lib/element';
import { expect, test } from '../lib/test';

const EVENTS = ['loadedmetadata', 'ready', 'playing', 'pause', 'volumechange', 'reflashed-callback'];

declare global {
  interface Window {
    events: string[];
  }
}

const setColor = (page: Page, color: number) =>
  page.evaluate((color) => window.movie.callExternal('setColor', color), color);

/** Browsers without wasm tail calls, such as Firefox 115, get the other player. */
for (const tailCalls of [true, false]) {
  test(
    tailCalls ? 'states, events, pause and volume' : 'the same without tail calls',
    async ({ page, server }) => {
      if (!tailCalls) {
        await page.addInitScript(() => {
          // the test for them is a module of 26 bytes with return_call (18)
          const { validate } = WebAssembly;
          WebAssembly.validate = (bytes) => {
            const module = new Uint8Array(bytes as ArrayBuffer);
            return !(module.length === 26 && module[23] === 18) && validate(bytes);
          };
        });
      }

      const players: string[] = [];
      page.on('request', (request) => {
        const [name] = /reflashed\w*\.wasm/.exec(request.url()) ?? [];
        if (name) {
          players.push(name);
        }
      });

      await openPage(page, server);
      await page.evaluate((names) => {
        const functions = window as unknown as Record<string, (value?: unknown) => unknown>;
        functions.eiTest = (value) => value;
        functions.eiReport = () => {};
        functions.eiReady = () => window.events.push('movie ready');

        window.events = [];
        window.movie = document.createElement('reflashed-player') as typeof window.movie;
        for (const name of names) {
          window.movie.addEventListener(name, () => window.events.push(name));
        }

        document.body.append(window.movie);
      }, EVENTS);
      const events = () => page.evaluate(() => window.events);

      expect(await page.evaluate(() => [window.movie.readyState, window.movie.volume])).toEqual([0, 1]);
      await page.evaluate(() => window.movie.load('/movies/eitest.swf'));
      const usual = IS_ISOLATED ? 'reflashed_mt.wasm' : 'reflashed.wasm';
      expect(players[0]).toBe(tailCalls ? usual : 'reflashed_nt.wasm');
      expect(await page.evaluate(() => [window.movie.readyState, window.movie.isPlaying])).toEqual([4, true]);
      expect(await page.evaluate(() => window.movie.metadata)).toMatchObject({ w: 320, h: 240 });
      await expect.poll(events).toContain('movie ready');
      expect(await events()).toEqual(
        expect.arrayContaining(['loadedmetadata', 'ready', 'reflashed-callback']),
      );

      // inherited by everything in the player: a phone's tap on a button of the movie flashes nothing
      const highlight = () =>
        getComputedStyle(window.movie.shadowRoot!.querySelector('canvas')!).getPropertyValue(
          '-webkit-tap-highlight-color',
        );
      expect(await page.evaluate(highlight)).toBe('rgba(0, 0, 0, 0)');

      await test.step("the movie's functions", async () => {
        await expect
          .poll(() => page.evaluate(() => window.movie.callbacks))
          .toEqual(expect.arrayContaining(['echo', 'add', 'hello', 'setColor']));
        const value = { a: [1, 'x', true, null], n: 2.5 };
        expect(await page.evaluate((value) => window.movie.callExternal('echo', value), value)).toEqual(
          value,
        );
        const asMethods = await page.evaluate(() => {
          const movie = window.movie as unknown as Record<string, (...args: unknown[]) => unknown>;
          return [movie.hello(), movie.add(10, 20)];
        });
        expect(asMethods).toEqual(['hello from AS3', 30]);
      });

      await test.step('pause and resume', async () => {
        const [blue, red] = [
          [0x22, 0x22, 0xcc, 255],
          [0xcc, 0x22, 0x22, 255],
        ];
        await setColor(page, 0x2222cc);
        await expect.poll(() => colorAt(page)).toEqual(blue);

        await page.evaluate(() => window.movie.pause());
        expect(await page.evaluate(() => window.movie.isPlaying)).toBe(false);
        expect(await events()).toContain('pause');
        await setColor(page, 0xcc2222);
        await page.waitForTimeout(1000);
        expect(await colorAt(page), 'not drawn').toEqual(blue);

        await page.evaluate(() => window.movie.resume());
        await expect.poll(() => colorAt(page)).toEqual(red);
        expect(await events()).toContain('playing');
      });

      await test.step('volume', async () => {
        const volumes = await page.evaluate(() =>
          [0.25, 5].map((volume) => {
            window.movie.volume = volume;
            return window.movie.volume;
          }),
        );
        expect(volumes).toEqual([0.25, 1]);
        expect(await events()).toContain('volumechange');
      });

      await page.evaluate(() => window.movie.destroy());
      expect(await page.evaluate(() => window.movie.readyState)).toBe(0);
    },
  );
}

// as a page does whose style sheet comes after the player is in it
test('a size that changes while the player starts reaches the stage', async ({ page, server }) => {
  await openPage(page, server);
  await page.evaluate(() => {
    const player = document.createElement('reflashed-player') as typeof window.movie;
    player.style.cssText = 'width: 320px; height: 240px';

    // the new size comes when the stage has been made and nothing listens yet
    let engine: Window['ReflashedEngine'];
    Object.defineProperty(window, 'ReflashedEngine', {
      configurable: true,
      get: () => engine,
      set: (loaded: NonNullable<typeof engine>) => {
        engine = {
          ...loaded,
          start: (canvas, options) => {
            const started = loaded.start(canvas, options);
            player.style.width = '400px';
            player.style.height = '300px';
            return started;
          },
        };
      },
    });

    window.movie = player;
    document.body.append(player);
  });

  await page.evaluate(() => window.movie.load('/movies/hover.swf'));
  // the drawing buffer follows the stage
  await expect
    .poll(() =>
      page.evaluate(() => {
        const canvas = window.movie.shadowRoot!.querySelector('canvas')!;
        return [canvas.width, canvas.height, canvas.clientWidth, canvas.clientHeight];
      }),
    )
    .toEqual([400, 300, 400, 300]);
});

// homestarrunner.com: an <embed> of 750 x 545 that a class of the page stretches over its box
test("the page's style sheets beat the width and height attributes", async ({ page, server }) => {
  await openPage(page, server);
  await page.evaluate(() => {
    document.body.insertAdjacentHTML(
      'beforeend',
      `<style>.fill { position: absolute; width: 100%; height: 100% }</style>
      <div style="position: relative; width: 600px; height: 450px">
        <embed class="fill" src="/movies/hover.swf" width="320" height="240">
      </div>
      <embed id="plain" src="/movies/hover.swf" width="320" height="240">`,
    );
  });

  const size = (selector: string) =>
    page.locator(selector).evaluate((one) => [one.clientWidth, one.clientHeight]);
  await expect.poll(() => size('reflashed-player.fill')).toEqual([600, 450]);
  await expect.poll(() => size('reflashed-player#plain')).toEqual([320, 240]);
});
