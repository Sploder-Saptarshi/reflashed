// The player in other browsers than Playwright's: methods and variables, Stage3D, sound, both kinds of video, the About
// window.

import {
  evaluate,
  FIREFOX,
  FIREFOX100,
  FIREFOX115,
  CHROME95,
  NO_DISPLAY,
  startChrome,
  startFirefox,
} from '../lib/webdriver';
import { expect, test } from '../lib/test';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { AUTOPLAY } from '../lib/browser';
import type { WebDriver } from 'selenium-webdriver';

const PAGE = `<!DOCTYPE html>
<script>
  window.failures = [];
  addEventListener('error', (e) => failures.push(e.message));
  addEventListener('unhandledrejection', (e) => failures.push(String(e.reason)));
  window.Reflashed = { config: { autoplay: 'on' } };
</script>
<script src="/reflashed.js"></script>
<body style="background: #246">
<reflashed-player id="movie" style="display: block; width: 320px; height: 240px"></reflashed-player>`;

interface PlayerPage {
  failures: string[];
  movie: ReflashedPlayer;
}

type Methods = Record<string, (...args: unknown[]) => unknown>;

const startOld = (path: string) => startFirefox(path, { isOld: true });

/** Its name, the variable with its path, and how it starts. */
const BROWSERS: [name: string, variable: string, path: string | undefined, start: typeof startOld][] = [
  ['Firefox', 'FIREFOX', FIREFOX, startFirefox],
  ['Firefox 115', 'FIREFOX115', FIREFOX115, startOld],
  ['Firefox 100', 'FIREFOX100', FIREFOX100, startOld],
  ['Chrome 95', 'CHROME95', CHROME95, (path) => startChrome(path, '95', AUTOPLAY)],
];

for (const [name, variable, path, start] of BROWSERS) {
  test.describe(name, () => {
    test.skip(!path, `${variable} is not set`);
    test.skip(!!NO_DISPLAY, NO_DISPLAY);
    // one browser for them all
    test.describe.configure({ mode: 'default' });
    let driver: WebDriver;

    test.beforeAll(async () => {
      driver = await start(path!);
    });
    test.afterAll(() => driver?.quit());

    test.beforeEach(async ({ server }) => {
      server.page('/page', PAGE);
      await driver.get(server.url('/page?test=1'));
    });
    test.afterEach(async () => {
      expect(await evaluate(driver, () => (window as unknown as PlayerPage).failures)).toEqual([]);
    });

    const load = async (movie: string) => {
      const loaded = await evaluate(
        driver,
        (url) =>
          (window as unknown as PlayerPage).movie.load(url).then(
            () => 'loaded',
            (e: Error) => e.message,
          ),
        `/movies/${movie}.swf`,
      );
      expect(loaded).toBe('loaded');
    };

    const played = () =>
      evaluate(driver, () => {
        const { error, frames, host } = (window as unknown as PlayerPage).movie.instance!.player;
        return { error, frames, audio: host.stats().audioFrames || 0 };
      });

    const centre = () =>
      evaluate(driver, async () => {
        const colour = await (window as unknown as PlayerPage).movie.probe(160, 120);
        return [...(colour ?? [])];
      });

    test('methods and variables', async () => {
      await load('pageapi');
      const call = (method: string, ...args: unknown[]) =>
        evaluate(
          driver,
          (method, args) => {
            const { movie } = window as unknown as PlayerPage;
            return (movie as unknown as Methods)[method](...args);
          },
          method,
          args,
        );

      await expect.poll(() => call('GetVariable', 'score')).toBe('5'); // once the first frame has run
      await call('SetVariable', 'score', 'hé 42');
      expect(await call('GetVariable', 'score')).toBe('hé 42');
      expect(await call('TotalFrames')).toBe(5);
      await call('GotoFrame', 2);
      expect(await call('TCurrentFrame', '/')).toBe(2);
    });

    // wasm code for older browsers is made in another way
    test('a callback that throws', async () => {
      await load('eitest');
      const call = (name: string) =>
        evaluate(
          driver,
          (name) => {
            const movie = (window as unknown as PlayerPage).movie as unknown as Methods;
            try {
              return name in movie ? movie[name](4, 5) : null;
            } catch (e) {
              return String(e);
            }
          },
          name,
        );
      await expect.poll(() => call('add')).toBe(9);
      expect(await call('fail')).toContain('Error calling method on NPObject!');
      expect(await call('add')).toBe(9);
    });

    test('Stage3D', async () => {
      await load('st3dtri60');
      await expect.poll(centre).toEqual([64, 65, 127, 255]);
    });

    test('sound', async () => {
      await load('tone');
      await expect.poll(async () => (await played()).audio).toBeGreaterThan(20_000);
    });

    for (const video of ['video', 'video264']) {
      test(`video (${video}.swf)`, async () => {
        await load(video);
        await expect.poll(async () => (await played()).frames).toBeGreaterThan(20);
        expect((await played()).error).toBeFalsy();
        // the page is blue, the stage white
        await expect.poll(async () => String(await centre())).not.toMatch(/^(|255,255,255,255|.*,0)$/);
      });
    }

    // from a worker: the page's own timer, twice a second, would make 6 frames of these
    test('a silent movie goes on while the page is hidden', async () => {
      await load('click');
      await expect.poll(async () => (await played()).frames).toBeGreaterThan(10);
      await evaluate(driver, () => {
        window.requestAnimationFrame = () => 0;
        Object.defineProperty(document, 'visibilityState', { get: () => 'hidden' });
        document.dispatchEvent(new Event('visibilitychange'));
      });

      const before = (await played()).frames;
      await driver.sleep(3000);
      expect((await played()).frames - before).toBeGreaterThan(15);
    });

    test('the About window', async () => {
      await load('pageapi');
      await evaluate(driver, () => {
        const { movie } = window as unknown as PlayerPage;
        window.FlashSettings!.about(movie.instance!.player);
      });
      const size = () =>
        evaluate(driver, () => {
          const hosts = [document, (window as unknown as PlayerPage).movie.shadowRoot].map((root) =>
            root?.getElementById('flash-settings-host'),
          );
          const about = hosts.find(Boolean)?.shadowRoot?.querySelector('.window');
          return about ? Math.round(about.getBoundingClientRect().width) : 0;
        });
      await expect.poll(size).toBeGreaterThan(300);
    });
  });
}
