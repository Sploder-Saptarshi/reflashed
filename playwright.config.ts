// The tests: `npm test`, or `npx playwright test <part of a file's name>` after `npm run build`.
//
// They need the native player (W or REFLASHED_WASM, see scripts/paths.ts) and Chromium:
// `npx playwright install chromium`, or CHROME=<a Chromium that is there>.

import { defineConfig, type PlaywrightTestConfig } from '@playwright/test';
import { CHROMIUM } from './tests/lib/browser';

const config: PlaywrightTestConfig = {
  testDir: 'tests',
  outputDir: 'build/test-results',
  globalSetup: './tests/lib/setup.ts',
  fullyParallel: true,
  // each test runs a whole player, drawn by the processor
  workers: process.env.WORKERS ? Number(process.env.WORKERS) : '75%',
  // headless Chromium itself crashes at times (docs/NOTES.md): such a test is reported as flaky
  retries: 1,
  timeout: 90_000,
  expect: { timeout: 15_000 },
  reporter: [['list']],
  use: {
    launchOptions: CHROMIUM,
    trace: 'off',
  },
};

export default defineConfig(config);
