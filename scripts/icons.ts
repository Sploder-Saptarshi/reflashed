// Draws the extension's PNG icons from extension/icons/reflashed.svg: npm run icons

import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { chromium } from '@playwright/test';
import { fromRoot } from './paths';

const SIZES = [16, 32, 48, 128];
const folder = fromRoot('extension/icons');

const svg = await readFile(path.join(folder, 'reflashed.svg'), 'base64');
const browser = await chromium.launch({ executablePath: process.env.CHROME });
const page = await browser.newPage();
for (const size of SIZES) {
  await page.setViewportSize({ width: size, height: size });
  await page.setContent(
    `<body style="margin: 0">
       <img width="${size}" height="${size}" style="display: block" src="data:image/svg+xml;base64,${svg}">`,
  );
  await page.waitForFunction(() => document.images[0].complete);
  await page.screenshot({ path: path.join(folder, `${size}.png`) });
}

await browser.close();
