// How the tests start Chromium: WebGL 2 without a graphics card, and sound without a click first.

import type { LaunchOptions } from '@playwright/test';

export const SOFTWARE_WEBGL = [
  '--use-gl=angle',
  '--use-angle=swiftshader',
  '--enable-unsafe-swiftshader',
  '--ignore-gpu-blocklist',
];

export const AUTOPLAY = '--autoplay-policy=no-user-gesture-required';

export const chromiumWith = (...args: string[]): LaunchOptions => ({
  executablePath: process.env.CHROME,
  args: [...SOFTWARE_WEBGL, ...args],
});

export const CHROMIUM = chromiumWith(AUTOPLAY, '--js-flags=--stack-size=60000');
