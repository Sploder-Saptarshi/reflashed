// A browser with the extension in it, the same for the tests whichever browser it is.

import { execFileSync } from 'node:child_process';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { setTimeout as sleep } from 'node:timers/promises';
import { type BrowserContext, chromium, expect, type Page } from '@playwright/test';
import { Origin, type WebDriver } from 'selenium-webdriver';
import firefox from 'selenium-webdriver/firefox.js';
import type { ReflashedPlayer } from '../../src/element/player-element';
import { EXTENSIONS } from '../../scripts/paths';
import { AUTOPLAY, chromiumWith } from '../lib/browser';
import {
  CHROME95,
  type Display,
  evaluate,
  FIREFOX,
  FIREFOX115,
  NO_DISPLAY,
  startChrome,
  startDisplay,
  startFirefox,
} from '../lib/webdriver';

/** The movie of a page is this, once the extension has put its player there. */
export type MovieElement = ReflashedPlayer & { TotalFrames(): number };

type MouseButton = 'left' | 'right';

export interface Tab {
  url(): Promise<string>;
  evaluate<A extends unknown[], R>(run: (...args: A) => R, ...args: A): Promise<Awaited<R>>;
  /** Runs it in the frame that the movie's player is in, where the page's policy forbids WebAssembly. */
  evaluateInFrame<R>(run: () => R): Promise<Awaited<R>>;
  click(x: number, y: number, button?: MouseButton): Promise<void>;
  close(): Promise<void>;
}

export interface ExtensionBrowser {
  open(url: string): Promise<Tab>;
  /** The addresses of all tabs. */
  tabs(): Promise<string[]>;
  close(): Promise<void>;
}

// ---- by Playwright

class ChromiumTab implements Tab {
  constructor(readonly page: Page) {}

  url = async () => this.page.url();
  close = () => this.page.close();
  click = (x: number, y: number, button: MouseButton = 'left') => this.page.mouse.click(x, y, { button });

  evaluate<A extends unknown[], R>(run: (...args: A) => R, ...args: A): Promise<Awaited<R>> {
    return this.page.evaluate(`(${run})(...${JSON.stringify(args)})`);
  }

  evaluateInFrame<R>(run: () => R): Promise<Awaited<R>> {
    return this.page.frames()[1].evaluate(`(${run})()`);
  }
}

/** This Playwright's Chromium. */
export class PlaywrightBrowser implements ExtensionBrowser {
  protected constructor(
    readonly context: BrowserContext,
    private readonly profile: string,
  ) {}

  static async start(): Promise<PlaywrightBrowser> {
    return new PlaywrightBrowser(...(await PlaywrightBrowser.launch()));
  }

  protected static async launch(...args: string[]): Promise<[context: BrowserContext, profile: string]> {
    const profile = await mkdtemp(path.join(tmpdir(), 'reflashed-chromium-'));
    const context = await chromium.launchPersistentContext(profile, {
      ...chromiumWith(AUTOPLAY, ...args),
      // the headless shell has no extensions
      ...(process.env.CHROME ? {} : { channel: 'chromium' }),
      viewport: { width: 900, height: 640 },
    });
    return [context, profile];
  }

  async open(url: string): Promise<ChromiumTab> {
    const page = await this.context.newPage();
    // the extension takes .swf addresses over: that page never comes
    await page.goto(url).catch((e: Error) => {
      if (!url.endsWith('.swf')) {
        throw e;
      }
    });
    return new ChromiumTab(page);
  }

  tabs = async () => this.context.pages().map((page) => page.url());

  async close(): Promise<void> {
    await this.context.close();
    await rm(this.profile, { recursive: true, force: true });
  }
}

/** The same with the extension. */
export class Chromium extends PlaywrightBrowser {
  private constructor(
    context: BrowserContext,
    profile: string,
    /** An address of the extension. */
    readonly page: (name: string) => string,
  ) {
    super(context, profile);
  }

  static override async start(): Promise<Chromium> {
    const extension = path.join(EXTENSIONS, 'chrome');
    const [context, profile] = await PlaywrightBrowser.launch(
      `--disable-extensions-except=${extension}`,
      `--load-extension=${extension}`,
    );
    const worker = context.serviceWorkers()[0] ?? (await context.waitForEvent('serviceworker'));
    // a page that opens before the extension has registered its scripts gets no player
    const scripts = () =>
      worker.evaluate(async () => (await chrome.scripting.getRegisteredContentScripts()).length);
    await expect.poll(scripts).toBeGreaterThan(0);
    const { host } = new URL(worker.url());
    return new Chromium(context, profile, (name) => `chrome-extension://${host}/${name}`);
  }
}

// ---- by WebDriver

class WebDriverTab implements Tab {
  constructor(
    private readonly driver: WebDriver,
    private readonly handle: string,
    private readonly display: string | null,
  ) {}

  private activate = () => this.driver.switchTo().window(this.handle);

  async url(): Promise<string> {
    await this.activate();
    return this.driver.getCurrentUrl();
  }

  async evaluate<A extends unknown[], R>(run: (...args: A) => R, ...args: A): Promise<Awaited<R>> {
    await this.activate();
    return evaluate(this.driver, run, ...args);
  }

  async evaluateInFrame<R>(run: () => R): Promise<Awaited<R>> {
    await this.activate();
    const frame = await this.driver.executeScript(
      'return document.getElementById("movie").shadowRoot.querySelector("iframe");',
    );
    await this.driver.switchTo().frame(frame as Parameters<ReturnType<WebDriver['switchTo']>['frame']>[0]);
    try {
      return await evaluate(this.driver, run);
    } finally {
      await this.driver.switchTo().defaultContent();
    }
  }

  async click(x: number, y: number, button: MouseButton = 'left'): Promise<void> {
    await this.activate();
    if (this.display) {
      await this.realClick(this.display, x, y, button);
      return;
    }

    const which = button === 'left' ? 0 : 2;
    await this.driver
      .actions()
      .move({ x: Math.round(x), y: Math.round(y), origin: Origin.VIEWPORT })
      .press(which)
      .pause(80)
      .release(which)
      .perform();
  }

  /** Firefox 115's automation sends no pointer events: this moves the display's own mouse. */
  private async realClick(display: string, x: number, y: number, button: MouseButton): Promise<void> {
    const [left, top, scale] = await this.evaluate(() => {
      const { mozInnerScreenX, mozInnerScreenY } = window as unknown as Record<string, number>;
      return [mozInnerScreenX, mozInnerScreenY, devicePixelRatio];
    });
    const xdotool = (...args: (string | number)[]) =>
      execFileSync('xdotool', args.map(String), { env: { ...process.env, DISPLAY: display } });
    const which = button === 'left' ? 1 : 3;

    xdotool('mousemove', Math.round((left + x) * scale), Math.round((top + y) * scale));
    // as a hand does: the browser takes the move in before the button goes down, and sees it held
    await sleep(100);
    xdotool('mousedown', which);
    await sleep(80);
    xdotool('mouseup', which);
  }

  async close(): Promise<void> {
    await this.activate();
    await this.driver.close();
  }
}

export class WebDriverBrowser implements ExtensionBrowser {
  private first = '';

  constructor(
    readonly driver: WebDriver,
    /** The display of its own, where the mouse is moved for it. */
    private readonly display: Display | null = null,
  ) {}

  async open(url: string): Promise<Tab> {
    // a tab stays open: the browser ends with its last one
    this.first ||= await this.driver.getWindowHandle();
    await this.driver.switchTo().window(this.first);
    await this.driver.switchTo().newWindow('tab');
    const tab = new WebDriverTab(
      this.driver,
      await this.driver.getWindowHandle(),
      this.display?.name ?? null,
    );
    await this.driver.get(url).catch((e: Error) => {
      if (!url.endsWith('.swf')) {
        throw e;
      }
    });
    return tab;
  }

  async tabs(): Promise<string[]> {
    const urls: string[] = [];
    for (const handle of await this.driver.getAllWindowHandles()) {
      await this.driver.switchTo().window(handle);
      urls.push(await this.driver.getCurrentUrl());
    }

    return urls;
  }

  async close(): Promise<void> {
    await this.driver.quit();
    this.display?.close();
  }
}

/** Firefox lets the visitor say whether the extension may work on web pages. This is a yes. */
const ALLOW_ALL_SITES = `
  const done = arguments[arguments.length - 1];
  (async () => {
    const { ExtensionPermissions } = ChromeUtils.importESModule
      ? ChromeUtils.importESModule('resource://gre/modules/ExtensionPermissions.sys.mjs')
      : ChromeUtils.import('resource://gre/modules/ExtensionPermissions.jsm');
    const id = 'reflashed@reflashed';
    const { extension } = WebExtensionPolicy.getByID(id);
    await ExtensionPermissions.add(id, { permissions: [], origins: ['<all_urls>'] }, extension);
  })().then(() => done(null), (e) => done(String(e)));`;

/** How many of the extension's scripts Firefox puts on pages. */
const COUNT_SCRIPTS = `return WebExtensionPolicy.getByID('reflashed@reflashed').contentScripts.length;`;

async function startFirefoxWithExtension(binary: string, name: string): Promise<ExtensionBrowser> {
  const isVersion115 = name === 'firefox115';
  const display = isVersion115 ? await startDisplay() : null;
  const driver = (await startFirefox(binary, {
    isOld: isVersion115,
    display: display?.name,
  })) as firefox.Driver;
  await driver.installAddon(path.join(EXTENSIONS, name), true);
  await driver.setContext(firefox.Context.CHROME);
  expect(await driver.executeAsyncScript(ALLOW_ALL_SITES)).toBeNull();
  await expect.poll(() => driver.executeScript(COUNT_SCRIPTS)).toBeGreaterThan(0);
  await driver.setContext(firefox.Context.CONTENT);
  return new WebDriverBrowser(driver, display);
}

async function startChrome95WithExtension(binary: string): Promise<ExtensionBrowser> {
  const extension = path.join(EXTENSIONS, 'chrome95');
  return new WebDriverBrowser(
    await startChrome(
      binary,
      '95',
      AUTOPLAY,
      `--disable-extensions-except=${extension}`,
      `--load-extension=${extension}`,
    ),
  );
}

export interface BrowserUnderTest {
  name: string;
  /** Why its tests are skipped where `start` is null. */
  missing?: string;
  start: (() => Promise<ExtensionBrowser>) | null;
}

const fromVariable = (
  name: string,
  variable: string,
  binary: string | undefined,
  start: (binary: string) => Promise<ExtensionBrowser>,
  noDisplay = NO_DISPLAY,
): BrowserUnderTest => ({
  name,
  missing: binary ? noDisplay : `set ${variable} to test in it`,
  start: binary && !noDisplay ? () => start(binary) : null,
});

export const BROWSERS: BrowserUnderTest[] = [
  { name: 'Chromium', start: () => Chromium.start() },
  fromVariable('Firefox', 'FIREFOX', FIREFOX, (binary) => startFirefoxWithExtension(binary, 'firefox')),
  fromVariable(
    'Firefox 115',
    'FIREFOX115',
    FIREFOX115,
    (binary) => startFirefoxWithExtension(binary, 'firefox115'),
    '', // it starts a display of its own
  ),
  fromVariable('Chrome 95', 'CHROME95', CHROME95, startChrome95WithExtension),
];

/** Waits until the page's movie runs or shows an error, and gives its state with what its screen says. */
export async function movieState(tab: Tab, id = 'movie'): Promise<string> {
  let state = '';
  const look = async () => {
    state = await tab.evaluate((id) => {
      const movie = document.getElementById(id) as MovieElement | null;
      const screen = movie?.ov;
      const says = screen && !screen.matches('[hidden], .out') ? ` ${screen.textContent}` : '';
      return movie ? `${movie.state}${says}` : 'no element';
    }, id);
    return state;
  };

  await expect.poll(look, { timeout: 45_000 }).toMatch(/^(running|error)/);
  return state;
}
