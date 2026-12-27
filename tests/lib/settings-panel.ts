// Flash Player's own Settings panel, a movie of 215 x 138 over the player's middle: tabs, buttons, questions.

import type { Page } from '@playwright/test';
import { expect } from './test';
import { waitForTurns } from './stage';
import type { ReflashedPlayer } from '../../src/element/player-element';
import type { TestServer } from './server';

type Point = readonly [x: number, y: number];

const TAB_Y = 118;

/** Where things are in the panel. */
export const Button = {
  Close: [175, 120],
  // the answers to a movie that wants the camera, and to one that wants to store more
  AllowDevices: [66, 120],
  DenyDevices: [150, 120],
  AllowStorage: [83, 120],
  DenyStorage: [168, 120],
  // the Privacy tab
  Allow: [14, 80],
  Deny: [120, 80],
  Remember: [15, 95],
  // the Local Storage tab
  NeverStore: [120, 91],
  // the Microphone and Camera tabs
  Devices: [190, 44],
  FirstDevice: [60, 59],
  SecondDevice: [60, 74],
  TestMicrophone: [170, 65],
  ShowPreview: [34, 79],
  Help: [195, 25],
} as const satisfies Record<string, Point>;

/** The tabs: where, and the panel's number for each. */
export const TABS = {
  display: { x: 19, panel: 4 },
  privacy: { x: 46, panel: 0 },
  storage: { x: 73, panel: 1 },
  microphone: { x: 100, panel: 2 },
  camera: { x: 127, panel: 3 },
} as const;

/** Its buttons only work once the panel has seen itself for a second, a guard against click-jacking: waited out. */
export const GUARD = 1300;

export interface MovieWithPanel {
  page: Page;
  panel: SettingsPanel;
  /** Calls one of the movie's ExternalInterface functions. */
  call(name: string, ...args: unknown[]): Promise<unknown>;
}

/** Opens a movie in a <reflashed-player> of its own size; it is ready when it has the callback `ready`. */
export async function openWithPanel(
  page: Page,
  server: TestServer,
  swf: string,
  ready: string,
  { width = 550, height = 400, config = {}, headers = {} } = {},
): Promise<MovieWithPanel> {
  server.page(
    '/panel',
    `<!DOCTYPE html>
<body style="margin: 0">
<script>window.Reflashed = { config: ${JSON.stringify({ autoplay: 'on', ...config })} };</script>
<script src="/reflashed.js"></script>
<reflashed-player id="movie" allowscriptaccess="always"
  style="display: block; width: ${width}px; height: ${height}px"></reflashed-player>
<script>movie.load('${swf}');</script>`,
    headers,
  );
  await page.goto(server.url('/panel'));
  await page.waitForFunction(
    (name) =>
      typeof (document.getElementById('movie') as unknown as Record<string, unknown>)[name] === 'function',
    ready,
    { timeout: 45_000 },
  );

  return {
    page,
    panel: new SettingsPanel(page),
    call: (name, ...args) =>
      page.evaluate(
        ([name, args]) => {
          const movie = document.getElementById('movie') as unknown as Record<
            string,
            (...args: unknown[]) => unknown
          >;
          return movie[name](...args);
        },
        [name, args] as const,
      ),
  };
}

export class SettingsPanel {
  constructor(private readonly page: Page) {}

  /** Where it is on the page; null while it is not up. */
  position(): Promise<Point | null> {
    return this.page.evaluate(() => {
      const root = document.getElementById('movie')?.shadowRoot;
      const host =
        root?.getElementById('flash-settings-host') ?? document.getElementById('flash-settings-host');
      const box = host?.shadowRoot?.firstElementChild as HTMLElement | null | undefined;
      const canvas = box?.querySelector('canvas');
      if (!canvas || box!.style.opacity === '0') {
        return null;
      }

      const { left, top } = canvas.getBoundingClientRect();
      return [left, top] as const;
    });
  }

  async waitUntilOpen(): Promise<void> {
    await expect.poll(() => this.position(), { timeout: 15_000, message: 'the panel opens' }).not.toBeNull();
  }

  async waitUntilClosed(): Promise<void> {
    await expect.poll(() => this.position(), { timeout: 8000, message: 'the panel closes' }).toBeNull();
  }

  async click([x, y]: Point): Promise<void> {
    const [left, top] = (await this.position())!;
    await this.page.mouse.click(left + x, top + y, { delay: 60 });
    // the panel's movie acts on a click in its own frames
    await waitForTurns(this.page, 20);
  }

  async clickTab(tab: keyof typeof TABS): Promise<void> {
    await this.click([TABS[tab].x, TAB_Y]);
  }

  /** Opens it at a tab, as the context menu does. */
  async show(tab: keyof typeof TABS): Promise<void> {
    await this.page.evaluate((panel) => {
      const { instance } = document.getElementById('movie') as ReflashedPlayer;
      void window.FlashSettings!.show(instance!.player, panel);
    }, TABS[tab].panel);
    await this.waitUntilOpen();
  }

  /** Answers a question, once it takes answers. */
  async answer(button: Point): Promise<void> {
    await this.waitUntilOpen();
    await this.page.waitForTimeout(GUARD);
    await this.click(button);
    await this.waitUntilClosed();
  }

  /** The line below the panel that says what the browser needs. */
  note(): Promise<string | null> {
    return this.page.evaluate(() => {
      const root = document.getElementById('movie')?.shadowRoot;
      const host =
        root?.getElementById('flash-settings-host') ?? document.getElementById('flash-settings-host');
      return host?.shadowRoot?.firstElementChild?.lastElementChild?.textContent ?? null;
    });
  }
}
