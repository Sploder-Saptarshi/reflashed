// Playwright's `test` with a web server, and an eye on the page: an error that nobody catches fails the test.

import { test as base, expect, type LaunchOptions } from '@playwright/test';
import { TestServer } from './server';

interface Fixtures {
  server: TestServer;
  /** The server's port; 0: any. */
  port: number;
  /** Uncaught errors that belong to the test. */
  expectedErrors: RegExp | null;
  /** Starts a browser of the test's own; Playwright's launchOptions are only for whole files. */
  ownBrowser: LaunchOptions | null;
}

export const test = base.extend<Fixtures>({
  port: [0, { option: true }],

  server: async ({ port }, use) => {
    const server = await new TestServer().start(port);
    await use(server);
    await server.stop();
  },

  expectedErrors: [null, { option: true }],

  ownBrowser: [null, { option: true }],

  context: async ({ context, ownBrowser, playwright, viewport, permissions }, use) => {
    if (!ownBrowser) {
      await use(context);
      return;
    }

    const browser = await playwright.chromium.launch(ownBrowser);
    await use(await browser.newContext({ viewport, permissions }));
    await browser.close();
  },

  page: async ({ page, expectedErrors }, use) => {
    const errors: string[] = [];
    page.on('pageerror', (e) => {
      if (!expectedErrors?.test(e.message)) {
        errors.push(e.message);
      }
    });

    await use(page);
    expect(errors, 'errors on the page').toEqual([]);
  },
});

export { expect };
