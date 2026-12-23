// Pages with <reflashed-player> elements that a test makes itself.

import type { Page } from '@playwright/test';
import type { ReflashedConfig } from '../../src/element/config';
import type { ReflashedPlayer } from '../../src/element/player-element';
import type { TestServer } from './server';

export interface NewPlayer {
  /** The attributes of the element, which are the HTML parameters of the plug-in. */
  attributes?: Record<string, string>;
  config?: Partial<ReflashedConfig>;
  width?: number;
  height?: number;
}

declare global {
  interface Window {
    /** The element of the last addPlayer(). */
    movie: ReflashedPlayer;
  }
}

/** Opens a blue page with Reflashed and nothing else. */
export async function openPage(
  page: Page,
  server: TestServer,
  { address = '/site/page.html', config = {} as Partial<ReflashedConfig>, background = '#0000ff' } = {},
): Promise<void> {
  server.page(
    address,
    `<!DOCTYPE html>
<style>body { background: ${background}; margin: 0 }</style>
<script>window.Reflashed = { config: ${JSON.stringify({ autoplay: 'on', ...config })} };</script>
<script src="/reflashed.js"></script>
<body>`,
  );
  // ?test: what is drawn stays readable
  await page.goto(server.url(address + '?test=1'));
}

/** Adds a player in place of the last one, as window.movie, and starts a movie in it. */
export async function addPlayer(
  page: Page,
  swf: string,
  { attributes = {}, config, width = 200, height = 100 }: NewPlayer = {},
): Promise<void> {
  await page.evaluate(
    async ({ swf, attributes, config, width, height }) => {
      window.movie?.destroy();
      window.movie?.remove();

      const element = document.createElement('reflashed-player') as ReflashedPlayer;
      window.movie = element;
      for (const [name, value] of Object.entries(attributes)) {
        element.setAttribute(name, value);
      }

      element.style.cssText = `width: ${width}px; height: ${height}px; display: block`;
      document.body.append(element);
      await element.load(swf, { config });
    },
    { swf, attributes, config, width, height },
  );
}

/** The colour of the movie at a point of its canvas: red, green, blue, opacity. */
export const colorAt = (page: Page, x?: number, y?: number) =>
  page.evaluate(async ([x, y]) => [...((await window.movie.probe(x, y)) ?? [])], [x, y]);
