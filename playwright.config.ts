// The tests: `npm test`, or `npm test -- <part of a file's name>` (docs/HOWTO.md).
//
// All but tests/unit and tests/native need the native player (W or REFLASHED_WASM, see scripts/paths.ts) and Chromium:
// `npx playwright install chromium`, or CHROME=<a Chromium that is there>.
//
// Each run builds what its tests take into a folder of its own, build/runs/<process id>: nothing that an earlier run
// left is read, and runs at the same time leave each other alone.

import { defineConfig, type PlaywrightTestConfig } from '@playwright/test';
import { newRunFolder } from './tests/lib/run-folder';
import { CHROMIUM } from './tests/lib/browser';

// the workers load this file too, and are told the folder by the variable
const runFolder = (process.env.REFLASHED_OUT ??= newRunFolder());

/** A project that builds what others take; it runs when one of their tests does. */
const build = (name: string) => ({
  name: `build ${name}`,
  testDir: 'tests/lib',
  testMatch: 'setup.ts',
  grep: new RegExp(`build ${name}$`),
  // minutes on a slow machine
  timeout: 600_000,
});

const SITE_SPEC = '**/element/site.spec.ts';

const config: PlaywrightTestConfig = {
  outputDir: `${runFolder}/test-results`,
  fullyParallel: true,
  // each test runs a whole player, drawn by the processor
  workers: process.env.WORKERS ? Number(process.env.WORKERS) : '75%',
  // a test that fails at times has a reason: docs/notes/building-and-testing.md
  retries: 0,
  timeout: 90_000,
  expect: { timeout: 15_000 },
  reporter: [['list']],
  use: {
    launchOptions: CHROMIUM,
    trace: 'off',
  },
  projects: [
    build('player'),
    build('site'),
    build('extension'),
    // neither need a build of the browser's code
    { name: 'unit', testDir: 'tests/unit' },
    { name: 'native', testDir: 'tests/native' },
    {
      name: 'player',
      testDir: 'tests',
      testIgnore: ['unit/**', 'native/**', 'extension/**', SITE_SPEC],
      dependencies: ['build player'],
    },
    { name: 'site', testDir: 'tests', testMatch: SITE_SPEC, dependencies: ['build player', 'build site'] },
    { name: 'extension', testDir: 'tests/extension', dependencies: ['build player', 'build extension'] },
  ],
};

export default defineConfig(config);
