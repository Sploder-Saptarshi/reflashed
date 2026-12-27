// How the tests start Chromium: WebGL 2 without a graphics card, and sound without a click first.

import type { LaunchOptions } from '@playwright/test';

export const SOFTWARE_WEBGL = [
  '--use-gl=angle',
  '--use-angle=swiftshader',
  '--enable-unsafe-swiftshader',
  '--ignore-gpu-blocklist',
];

/**
 * Without Chromium's profiler of its own heap, which it runs in some of its processes and which crashes on JSPI's
 * stacks (docs/notes/building-and-testing.md). The browser obeys the last of these switches: the other feature is
 * Playwright's.
 */
const NO_HEAP_PROFILER =
  '--enable-features=CDPScreenshotNewSurface,HeapProfilerReporting:stable-probability/0/nonstable-probability/0';

export const AUTOPLAY = '--autoplay-policy=no-user-gesture-required';

export const chromiumWith = (...args: string[]): LaunchOptions => ({
  executablePath: process.env.CHROME,
  args: [...SOFTWARE_WEBGL, NO_HEAP_PROFILER, ...args],
});

export const CHROMIUM = chromiumWith(AUTOPLAY);
