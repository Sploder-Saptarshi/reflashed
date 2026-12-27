// The player's windows (About, Settings, Global Settings) and its context menu, on a page of the test's own.

import type { Locator, Page } from '@playwright/test';
import type { TestServer } from './server';

export type Box = [left: number, top: number, width: number, height: number];

/**
 * Waits until the windows and menus on the page have stopped moving: their animations in and out are over. The glow of a
 * focused button goes on for ever.
 */
export const settled = (page: Page) =>
  page.evaluate(async () => {
    const animations = [...document.querySelectorAll('reflashed-window')]
      .flatMap((host) => host.shadowRoot!.getAnimations())
      .filter((animation) => animation.effect!.getComputedTiming().iterations !== Infinity);
    await Promise.all(animations.map((animation) => animation.finished.catch(() => {})));
  });

export class Dialogs {
  readonly window: Locator;
  readonly body: Locator;
  readonly title: Locator;
  readonly ok: Locator;

  constructor(readonly page: Page) {
    const host = page.locator('#flash-settings-host');
    this.window = host.locator('.window');
    this.body = host.locator('.window-body');
    this.title = host.locator('.title-bar-text');
    this.ok = host.locator('.fs-ok');
  }

  /** Opens a page that has the windows, but no movie. */
  static async open(page: Page, server: TestServer, body = '', headers = {}): Promise<Dialogs> {
    server.page('/dialogs', `<!DOCTYPE html><script src="/js/player.js"></script>${body}`, headers);
    await page.goto(server.url('/dialogs'));
    return new Dialogs(page);
  }

  async openAbout(): Promise<void> {
    await this.page.evaluate(() => window.FlashSettings!.about(null));
    await this.window.waitFor();
    await settled(this.page);
  }

  async isOpen(): Promise<boolean> {
    return (await this.window.count()) > 0;
  }

  /** The window's place, whatever its animation does. */
  box(): Promise<Box> {
    return this.window.evaluate((element) => {
      const { offsetLeft, offsetTop, offsetWidth, offsetHeight } = element as HTMLElement;
      return [offsetLeft, offsetTop, offsetWidth, offsetHeight];
    });
  }

  isActive(): Promise<boolean> {
    return this.window.evaluate((element) => element.classList.contains('active'));
  }

  /** The text of what has the focus, in a shadow root too. */
  focused(): Promise<string | null> {
    return this.page.evaluate(() => {
      let { activeElement } = document;
      while (activeElement?.shadowRoot) {
        ({ activeElement } = activeElement.shadowRoot);
      }

      return activeElement?.textContent ?? null;
    });
  }

  selectedText(): Promise<string> {
    return this.page.evaluate(() => String(getSelection()));
  }
}

/** Presses the button at a place and moves by dx, dy. */
export async function drag(
  page: Page,
  [x, y]: [x: number, y: number],
  [dx, dy]: [dx: number, dy: number],
  { release = true, button = 'left' }: { release?: boolean; button?: 'left' | 'right' } = {},
): Promise<void> {
  await page.mouse.move(x, y);
  await page.mouse.down({ button });
  await page.mouse.move(x + dx / 2, y + dy / 2);
  await page.mouse.move(x + dx, y + dy);
  if (release) {
    await page.mouse.up({ button });
  }
}
