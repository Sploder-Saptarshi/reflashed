// Camera and microphone with Chromium's fake devices. capture.swf shows the camera, records the
// microphone, and answers over ExternalInterface.

import type { Page } from '@playwright/test';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { AUTOPLAY, chromiumWith } from '../lib/browser';
import type { TestServer } from '../lib/server';
import { Button, GUARD, type MovieWithPanel, openWithPanel } from '../lib/settings-panel';
import { waitForTurns } from '../lib/stage';
import { expect, test } from '../lib/test';

test.use({ viewport: { width: 700, height: 500 } });

declare global {
  interface Window {
    /** What the page asked the browser for: 'audio+video' and so on. */
    asked: string[];
    tracks: MediaStreamTrack[];
  }
}

async function open(
  page: Page,
  server: TestServer,
  { isGranted = false, ...options }: Parameters<typeof openWithPanel>[4] & { isGranted?: boolean } = {},
) {
  await page.addInitScript((isGranted) => {
    window.asked = [];
    window.tracks = [];
    const { mediaDevices, permissions } = navigator;

    // with its fake answers Chromium says "granted" or "denied" before anyone asked, but its headless shell does not
    const state = isGranted ? 'granted' : 'prompt';
    permissions.query = () =>
      Promise.resolve(Object.assign(new EventTarget(), { state }) as PermissionStatus);

    const getUserMedia = mediaDevices.getUserMedia.bind(mediaDevices);
    mediaDevices.getUserMedia = async (constraints) => {
      window.asked.push(Object.keys(constraints!).sort().join('+'));
      const stream = await getUserMedia(constraints);
      window.tracks.push(...stream.getTracks());
      return stream;
    };
  }, isGranted);
  return openWithPanel(page, server, '/movies/capture.swf', 'heard', options);
}

const ALLOWED = { config: { camera: 'allow' } };

const asked = ({ page }: MovieWithPanel) => page.evaluate(() => window.asked);

/** The devices that are on: their names, or only their kinds. */
const devicesOn = ({ page }: MovieWithPanel, kind?: 'audio' | 'video') =>
  page.evaluate(
    (kind) =>
      window.tracks
        .filter((track) => track.readyState === 'live' && (!kind || track.kind === kind))
        .map((track) => (kind ? track.label.replace(/ \(.*/, '') : track.kind))
        .sort(),
    kind,
  );

/** capture.swf's cam(): muted, frames a second, activity, size. */
async function waitForPicture({ call }: MovieWithPanel): Promise<string> {
  let state = '';
  await expect
    .poll(
      async () => {
        state = String(await call('cam'));
        return Number(state.split(',')[1]);
      },
      { timeout: 10_000, message: 'the camera gives pictures' },
    )
    .toBeGreaterThan(5);
  return state;
}

/** Samples a second that the movie gets, over three seconds of the page's clock, and the loudest. */
async function listen({ call, page }: MovieWithPanel): Promise<{ rate: number; peak: number }> {
  await expect
    .poll(async () => Number(String(await call('heard')).split(',')[0]), { timeout: 10_000 })
    .toBeGreaterThan(0);
  return page.evaluate(async () => {
    const movie = document.getElementById('movie') as unknown as { heard(): string };
    movie.heard();
    const start = performance.now();
    // not a wait for anything: the stretch that the rate is measured over
    await new Promise((resolve) => setTimeout(resolve, 3000));
    const [samples, peak] = movie.heard().split(',').map(Number);
    return { rate: (samples * 1000) / (performance.now() - start), peak };
  });
}

const settings = ({ page }: MovieWithPanel) => page.evaluate(() => window.FlashSettings!.get().player);

const FAKE_DEVICES = '--use-fake-device-for-media-stream';
const withDevices = (devices: string | null, answer: string | null) => ({
  ownBrowser: chromiumWith(AUTOPLAY, ...[devices, answer].filter((argument) => argument !== null)),
});

test.describe('the browser allows it', () => {
  test.use(withDevices(FAKE_DEVICES, '--use-fake-ui-for-media-stream'));

  test('one question for both devices, then pictures and sound', async ({ page, server }) => {
    const movie = await open(page, server);
    const { call, panel } = movie;
    expect(await call('info')).toMatch(/^true,true,[1-9],[1-9]$/);
    expect(await call('camera'), 'muted at first').toMatch(/^0,.+,160x120@15,true$/);
    expect(await asked(movie)).toEqual([]);

    await call('attach');
    await call('mic', 44);
    await panel.waitUntilOpen();
    await page.waitForTimeout(GUARD);
    expect(await asked(movie), 'nothing before the answer').toEqual([]);
    await panel.click(Button.AllowDevices);
    await panel.waitUntilClosed();

    let events = '';
    await expect
      .poll(async () => (events += await call('log')).split(';').sort(), { timeout: 8000 })
      .toEqual(['', 'cam Camera.Unmuted status false', 'mic Microphone.Unmuted status false']);
    expect(await asked(movie)).toEqual(['audio+video']);
    expect(await call('names'), 'names after the permission').toMatch(/fake/i);

    await test.step('the picture', async () => {
      expect(await waitForPicture(movie)).toMatch(/^false,[\d.]+,-?\d+,160x120$/);
      // the fake camera's: green, with the time, brighter, in its upper half
      const isUpright = await page.evaluate(() => {
        const element = document.getElementById('movie') as unknown as {
          picture(x: number, y: number, how?: string): string;
        };
        return [undefined, 'draw'].map((how) => {
          const green = (x: number, y: number) => parseInt(element.picture(x, y, how).slice(2, 4), 16);
          const brightest = (y: number) => {
            let most = 0;
            for (let x = 0.2; x < 0.95; x += 0.004) {
              most = Math.max(most, green(x, y));
            }

            return most;
          };
          const background = green(0.1, 0.5);
          return brightest(0.2) > background + 20 && brightest(0.8) < background + 20;
        });
      });
      expect(isUpright, 'as Video, and with draw()').toEqual([true, true]);

      expect(await call('mode', 320, 240, 30)).toBe('320x240@30');
      await expect.poll(() => call('cam'), { timeout: 10_000 }).toMatch(/320x240$/);
    });

    await test.step('the sound, at 44.1 kHz', async () => {
      const { rate, peak } = await listen(movie);
      expect(rate / 44_100).toBeGreaterThan(0.8);
      expect(rate / 44_100).toBeLessThan(1.2);
      expect(peak, 'its beeps').toBeGreaterThan(0.02);
    });

    await test.step('off when not used, and on again', async () => {
      await call('detach');
      await call('micoff');
      await expect.poll(() => devicesOn(movie)).toEqual([]);
      await call('attach');
      expect(await waitForPicture(movie)).toMatch(/^false/);
      expect(await panel.position(), 'no question').toBeNull();

      await page.evaluate(() => (document.getElementById('movie') as ReflashedPlayer).destroy());
      await expect.poll(() => devicesOn(movie), 'off with the player').toEqual([]);
    });
  });

  test('Deny', async ({ page, server }) => {
    const movie = await open(page, server);
    const { call, panel } = movie;
    await call('camera');
    await call('attach');
    await panel.answer(Button.DenyDevices);
    await expect.poll(() => call('log')).toBe('cam Camera.Muted status true;');
    expect(await asked(movie), 'the browser is not asked').toEqual([]);

    await call('mic', 22);
    // a question would be up after some frames: the panel's movie is there already
    await waitForTurns(page, 30);
    expect(await panel.position(), 'nor the visitor again').toBeNull();
  });

  test('a player too small for the question', async ({ page, server }) => {
    const movie = await open(page, server, { width: 200 });
    const { call, panel } = movie;
    await call('camera');
    await call('attach');
    await expect.poll(() => call('log')).toBe('cam Camera.Muted status true;');
    expect(await panel.position()).toBeNull();
    expect(await asked(movie)).toEqual([]);
  });

  test("the camera tab's preview starts with a click", async ({ page, server }) => {
    const movie = await open(page, server);
    const { panel } = movie;
    await panel.show('camera');
    // the panel takes no click before it has been up for a second
    await page.waitForTimeout(GUARD);
    await panel.clickTab('camera');
    await panel.click(Button.ShowPreview);
    await expect.poll(() => devicesOn(movie), { timeout: 8000 }).toEqual(['video']);
    expect(await asked(movie), 'once, and only for the preview').toEqual(['video']);
    expect(await panel.position()).not.toBeNull();

    await panel.click(Button.Close);
    await panel.waitUntilClosed();
    await expect.poll(() => devicesOn(movie), 'off with the panel').toEqual([]);
  });

  test.describe('and the page', () => {
    test.use({ permissions: ['camera', 'microphone'] });

    test('no question, with a strict content policy; Deny in the panel stops it', async ({
      page,
      server,
    }) => {
      const movie = await open(page, server, {
        ...ALLOWED,
        isGranted: true,
        headers: { 'content-security-policy': "script-src 'self' 'unsafe-inline' 'wasm-unsafe-eval'" },
      });
      const { call } = movie;
      expect(await call('camera', 640, 480, 30), 'not muted').toMatch(/640x480@30,false$/);
      expect(await call('log'), 'no event').toBe('');

      await call('mic', 8);
      const { rate } = await listen(movie);
      expect(rate / 8000, 'at 8 kHz').toBeGreaterThan(0.8);
      expect(rate / 8000).toBeLessThan(1.2);

      await page.evaluate(() => {
        const record = window.FlashSettings!.get();
        record.domains.localhost = { always: true, allow: false };
        window.FlashSettings!.set(record);
        const { instance } = document.getElementById('movie') as ReflashedPlayer;
        instance!.player.host.capture.privacyChanged();
      });
      await expect.poll(() => devicesOn(movie)).toEqual([]);
      await expect
        .poll(() => call('log'))
        .toBe('cam Camera.Muted status true;mic Microphone.Muted status true;');
      expect(await call('enhanced'), 'takes over from the other').toMatch(/Fake Audio Input 1/);
    });
  });
});

test.describe('two of each device', () => {
  test.use(withDevices(`${FAKE_DEVICES}=device-count=2`, '--use-fake-ui-for-media-stream'));

  test('the microphone tab: test, choice and volume', async ({ page, server }) => {
    const movie = await open(page, server, ALLOWED);
    const { call, panel } = movie;
    await panel.show('microphone');
    // until it takes clicks
    await page.waitForTimeout(GUARD);
    expect(await panel.note()).toBe('Click here to test the microphone.');

    await panel.click(Button.TestMicrophone);
    await expect.poll(() => devicesOn(movie), { timeout: 8000 }).toEqual(['audio']);
    expect(await asked(movie), 'nothing before the click').toEqual(['audio']);
    await expect.poll(() => panel.note()).toBe('');

    const second = 'Fake Audio Input 2';
    await panel.click(Button.Devices);
    await panel.click(Button.SecondDevice);
    await expect.poll(async () => (await settings(movie)).defaultMicrophone).toBe(second);
    await expect.poll(() => devicesOn(movie, 'audio'), 'heard by the tab').toEqual([second]);

    await test.step('volume', async () => {
      const [left, top] = (await panel.position())!;
      await page.mouse.move(left + 91, top + 78);
      await page.mouse.down();
      for (const x of [70, 60]) {
        await page.mouse.move(left + x, top + 78, { steps: 4 });
        // the panel sees the button held where the mouse is only if a frame comes before it is let go
        await waitForTurns(page);
      }

      await page.mouse.up();
      await expect.poll(async () => (await settings(movie)).gain).toBeLessThan(40);
      expect(!!(await settings(movie)).echosuppression, "the note's click changed nothing else").toBe(false);
    });

    await panel.click(Button.Close);
    await panel.waitUntilClosed();
    await expect.poll(() => devicesOn(movie), 'off with the panel').toEqual([]);

    await test.step('the movie gets the chosen one, and follows a new choice', async () => {
      await call('mic', 44);
      await expect.poll(() => devicesOn(movie, 'audio'), { timeout: 10_000 }).toEqual([second]);

      await panel.show('microphone');
      await page.waitForTimeout(GUARD);
      await panel.click(Button.Devices);
      await panel.click(Button.FirstDevice);
      await expect.poll(async () => (await settings(movie)).defaultMicrophone).toBe('Fake Audio Input 1');
      await expect
        .poll(async () => [...new Set(await devicesOn(movie, 'audio'))])
        .toEqual(['Fake Audio Input 1']);
    });
  });

  test('the camera tab, while the movie shows the camera', async ({ page, server }) => {
    const movie = await open(page, server, ALLOWED);
    const { call, panel } = movie;
    await call('camera');
    await call('attach');
    await waitForPicture(movie);
    const before = (await asked(movie)).length;

    await panel.show('camera');
    await page.waitForTimeout(GUARD);
    await panel.click(Button.ShowPreview);
    // some frames in which the preview would have asked for a camera of its own
    await waitForTurns(page, 30);
    expect((await asked(movie)).length, 'shared, not opened again').toBe(before);

    await panel.click(Button.Devices);
    await panel.click(Button.SecondDevice);
    await expect.poll(async () => (await settings(movie)).defaultCamera).toBe('fake_device_1');
    await expect
      .poll(async () => [...new Set(await devicesOn(movie, 'video'))], { timeout: 8000 })
      .toEqual(['fake_device_1']);

    await panel.click(Button.Close);
    await panel.waitUntilClosed();
    await waitForPicture(movie);
  });
});

test.describe('the browser refuses', () => {
  test.use(withDevices(FAKE_DEVICES, '--use-fake-ui-for-media-stream=deny'));

  test('muted', async ({ page, server }) => {
    const movie = await open(page, server, ALLOWED);
    const { call } = movie;
    await call('camera');
    await call('attach');
    await expect.poll(() => call('log')).toBe('cam Camera.Muted status true;');
    expect(await asked(movie)).toEqual(['video']);
    expect(await call('cam')).toMatch(/^true,0,/);
  });

  test('the panel says why its picture stays empty', async ({ page, server }) => {
    const { panel } = await open(page, server);
    await panel.show('camera');
    await page.waitForTimeout(GUARD);
    await panel.click(Button.ShowPreview);
    await expect.poll(() => panel.note()).toBe('The browser blocks the camera on this site.');

    await panel.clickTab('microphone');
    await expect.poll(() => panel.note()).toBe('Click here to test the microphone.');
    await panel.click(Button.TestMicrophone);
    await expect.poll(() => panel.note()).toBe('The browser blocks the microphone on this site.');
  });
});

test.describe('without devices', () => {
  test.use(withDevices(null, null));

  test('there are none', async ({ page, server }) => {
    const { call } = await open(page, server);
    expect(await call('info')).toBe('true,true,0,0');
    expect([await call('camera'), await call('mic')]).toEqual(['null', 'null']);
  });
});
