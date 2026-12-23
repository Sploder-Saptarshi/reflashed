// Colours of screenshots.

import type { Locator } from '@playwright/test';
import { PNG } from 'pngjs';

export type Color = [red: number, green: number, blue: number];

/** The colour at a point of an element, as the visitor sees it; its middle without a point. */
export async function colorOnScreen(element: Locator, x?: number, y?: number): Promise<Color> {
  const { data, width, height } = PNG.sync.read(await element.screenshot());
  const at = 4 * ((y ?? height >> 1) * width + (x ?? width >> 1));
  return [data[at], data[at + 1], data[at + 2]];
}
