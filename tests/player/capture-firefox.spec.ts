// The Settings panel's Microphone and Camera tabs in Firefox, with its fake devices. A preference answers Firefox's own
// question.

import { Origin } from 'selenium-webdriver';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { Button, GUARD, TABS } from '../lib/settings-panel';
import { expect, test } from '../lib/test';
import { evaluate, FIREFOX, startFirefox } from '../lib/webdriver';

const PAGE = `<!DOCTYPE html>
<body style="margin: 0">
<script>
  window.asked = 0;
  window.tracks = [];
  const getUserMedia = navigator.mediaDevices.getUserMedia.bind(navigator.mediaDevices);
  navigator.mediaDevices.getUserMedia = async (constraints) => {
    asked++;
    const stream = await getUserMedia(constraints);
    tracks.push(...stream.getTracks());
    return stream;
  };
  window.Reflashed = { config: { autoplay: 'on', camera: 'allow' } };
</script>
<script src="/reflashed.js"></script>
<reflashed-player id="movie" allowscriptaccess="always"
  style="display: block; width: 550px; height: 400px"></reflashed-player>
<script>movie.load('/movies/capture.swf');</script>`;

interface CapturePage {
  asked: number;
  tracks: MediaStreamTrack[];
  movie: ReflashedPlayer & { camera(): void; attach(): void; cam(): string };
}

test.skip(!FIREFOX, 'FIREFOX is not set');

test('microphone and camera of the Settings panel', async ({ server }) => {
  test.setTimeout(120_000);
  server.page('/capture', PAGE);
  const driver = await startFirefox(FIREFOX!, {
    preferences: { 'media.navigator.streams.fake': true, 'media.navigator.permission.disabled': true },
  });

  const asked = () => evaluate(driver, () => (window as unknown as CapturePage).asked);
  const devicesOn = () =>
    evaluate(driver, () =>
      (window as unknown as CapturePage).tracks
        .filter((track) => track.readyState === 'live')
        .map((track) => track.kind),
    );

  /** Where the panel is, and the note below it; null while it is not up. */
  const panel = () =>
    evaluate(driver, () => {
      const root = document.getElementById('movie')!.shadowRoot;
      const host =
        root?.getElementById('flash-settings-host') ?? document.getElementById('flash-settings-host');
      const box = host?.shadowRoot?.firstElementChild as HTMLElement | null | undefined;
      const canvas = box?.querySelector('canvas');
      if (!canvas || box!.style.opacity !== '1') {
        return null;
      }

      const { left, top } = canvas.getBoundingClientRect();
      return { left, top, note: box!.lastElementChild!.textContent };
    });
  const expectNote = () => expect.poll(async () => (await panel())?.note);

  const show = async (tab: keyof typeof TABS) => {
    await evaluate(
      driver,
      (panel) => {
        const { movie } = window as unknown as CapturePage;
        void window.FlashSettings!.show(movie.instance!.player, panel);
      },
      TABS[tab].panel,
    );
    await expect.poll(panel, { timeout: 40_000, message: 'the panel opens' }).not.toBeNull();
    await driver.sleep(GUARD);
  };

  const click = async ([x, y]: readonly [number, number]) => {
    const { left, top } = (await panel())!;
    await driver
      .actions()
      .move({ x: Math.round(left + x), y: Math.round(top + y), origin: Origin.VIEWPORT })
      .pause(60)
      .press()
      .pause(60)
      .release()
      .perform();
  };

  try {
    await driver.get(server.url('/capture'));
    await expect
      .poll(() => evaluate(driver, () => typeof (window as unknown as CapturePage).movie.camera), {
        timeout: 45_000,
        message: 'the movie runs',
      })
      .toBe('function');

    await test.step('the microphone starts only by a click', async () => {
      await show('microphone');
      await expectNote().toMatch(/Click here/);
      expect(await asked()).toBe(0);

      await click(Button.TestMicrophone);
      await expect.poll(devicesOn).toEqual(['audio']);
      await expectNote().toBe('');
    });

    await test.step('and stops on another tab, which has a preview of the camera', async () => {
      await click([TABS.camera.x, 118]);
      await expect.poll(devicesOn).toEqual([]);

      await click(Button.ShowPreview);
      await expect.poll(devicesOn).toContain('video');
      await expectNote().toBe('');
    });

    await test.step('all is off without the panel', async () => {
      await click(Button.Close);
      await expect.poll(devicesOn).toEqual([]);
    });

    await test.step("the preview has the movie's own camera", async () => {
      const framesPerSecond = () =>
        evaluate(driver, () => Number((window as unknown as CapturePage).movie.cam().split(',')[1]));
      await evaluate(driver, () => {
        const { movie } = window as unknown as CapturePage;
        movie.camera();
        movie.attach();
      });
      await expect.poll(framesPerSecond, { timeout: 40_000 }).toBeGreaterThan(5);

      const before = await asked();
      await show('camera');
      await click(Button.ShowPreview);
      // nothing to wait for: the time in which a preview that opened the camera again would have
      await driver.sleep(2000);
      expect(await asked()).toBe(before);
      await expectNote().toBe('');

      const cameras = await evaluate(
        driver,
        () => (window as unknown as CapturePage).movie.instance!.player.host.capture.active.cameras,
      );
      expect(cameras).toBe(1);
    });
  } finally {
    await driver.quit();
  }
});
