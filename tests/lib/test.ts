// Playwright's `test` with a web server, and an eye on the page: an error that nobody catches fails the test.

import { test as base, expect } from '@playwright/test';
import { TestServer } from './server';

interface Fixtures {
  server: TestServer;
  /** Uncaught errors that belong to the test. */
  expectedErrors: RegExp | null;
}

export const test = base.extend<Fixtures>({
  // eslint-disable-next-line no-empty-pattern -- Playwright reads the names of the fixtures from here
  server: async ({}, use) => {
    const server = await new TestServer().start();
    await use(server);
    await server.stop();
  },

  expectedErrors: [null, { option: true }],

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
