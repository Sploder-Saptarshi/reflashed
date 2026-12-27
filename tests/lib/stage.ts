// Movies on the test page (src/testpage), which has one player and nothing around it.

import type { Page } from '@playwright/test';
import type { FlashPlayer } from '../../src/player/options';
import type { TestServer } from './server';

declare global {
  interface Window {
    player?: Partial<FlashPlayer> & { log: string[] };
  }
}

export type Pixel = [red: number, green: number, blue: number, alpha: number];

export interface StageState {
  frames: number;
  error: string | null;
  /** Null until something is drawn. */
  pixel: Pixel | null;
}

/** The query of the test page: see src/testpage/index.ts. */
export type TestPageOptions = Record<string, string | number | true>;

export function testPageUrl(server: TestServer, swf: string, options: TestPageOptions = {}): string {
  const query = new URLSearchParams({ swf, test: '1', log: '0' });
  for (const [name, value] of Object.entries(options)) {
    query.set(name, value === true ? '1' : String(value));
  }

  return server.url(`/air.html?${query}`);
}

export async function openMovie(
  page: Page,
  server: TestServer,
  swf: string,
  options?: TestPageOptions,
): Promise<void> {
  await page.goto(testPageUrl(server, swf, options));
}

/** Waits until the movie has shown some frames. */
export async function waitForFrames(page: Page, frames = 10, timeout = 60_000): Promise<void> {
  await page.waitForFunction((n) => (window.player?.frames ?? 0) > n || window.player?.error, frames, {
    timeout,
  });
}

/**
 * Until the page's players have had `turns` more turns, one an animation frame: input given before has then reached the
 * movie, and a movie of 12 frames a second or more has played a frame.
 */
export function waitForTurns(page: Page, turns = 10): Promise<void> {
  return page.evaluate(async (turns) => {
    for (let i = 0; i < turns; i++) {
      await new Promise(requestAnimationFrame);
    }
  }, turns);
}

/** The player, and the colour of its canvas at a point from the top left. */
export function stageState(page: Page, x = 160, y = 120): Promise<StageState> {
  return page.evaluate(
    ([x, y]) => {
      const { gl, canvas, frames = 0, error = null } = window.player ?? {};
      if (!gl || !canvas || frames <= 1) {
        return { frames, error, pixel: null };
      }

      const pixel = new Uint8Array(4);
      const bound = gl.getParameter(gl.READ_FRAMEBUFFER_BINDING);
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER, null);
      gl.readPixels(x, canvas.height - 1 - y, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixel);
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER, bound);
      return { frames, error, pixel: [...pixel] as Pixel };
    },
    [x, y],
  );
}
