// Movies in a page with an <embed>, as sites have them: Reflashed takes its place. What the movie traces is kept.

import type { Page } from '@playwright/test';
import { waitForTurns } from './stage';
import { expect } from './test';
import type { TestServer } from './server';

interface EmbedOptions {
  width: number;
  height: number;
  /** Something else on the page that can have the focus: #other. */
  withInput?: boolean;
  /** Runs before Reflashed. */
  script?: string;
}

const html = (swf: string, { width, height, withInput, script = '' }: EmbedOptions) => `<!DOCTYPE html>
<script>
  ${script}
  window.Reflashed = { config: { autoplay: 'on', trace: true } };
  window.traced = [];
  document.addEventListener('reflashed-trace', (e) => {
    traced.push(...e.detail.split(/[\\r\\n]+/).map((line) => line.trim()).filter(Boolean));
  }, true);
</script>
<script src="/reflashed.js"></script>
${withInput ? '<input id="other"><br>' : ''}
<embed type="application/x-shockwave-flash" id="movie" width="${width}" height="${height}" src="${swf}">`;

declare global {
  interface Window {
    traced: string[];
  }
}

export class EmbeddedMovie {
  private left = 0;
  private top = 0;

  private constructor(readonly page: Page) {}

  /** Opens the movie and waits for it to trace `ready`. */
  static async open(
    page: Page,
    server: TestServer,
    swf: string,
    options: EmbedOptions,
    ready = 'end',
  ): Promise<EmbeddedMovie> {
    const address = `/embedded/${swf.replace(/\W/g, '-')}`;
    server.page(address, html(swf, options));
    await page.goto(server.url(address));

    const movie = new EmbeddedMovie(page);
    await movie.waitForTrace(ready, 45_000);

    const { x, y } = (await page.locator('#movie, reflashed-player').first().boundingBox())!;
    [movie.left, movie.top] = [x, y];
    return movie;
  }

  traced(): Promise<string[]> {
    return this.page.evaluate(() => window.traced);
  }

  /** Until a line starts with `text`. */
  async waitForTrace(text: string, timeout = 10_000): Promise<void> {
    await expect
      .poll(async () => (await this.traced()).some((line) => line.startsWith(text)), {
        timeout,
        message: `the movie traces "${text}"`,
      })
      .toBe(true);
  }

  async forget(): Promise<void> {
    await this.page.evaluate(() => {
      window.traced.length = 0;
    });
  }

  /** What the movie traces when something is done: exactly these lines. */
  async expectTrace(does: string, action: () => Promise<unknown>, lines: string[]): Promise<void> {
    await this.forget();
    await action();
    if (lines.length) {
      await expect.poll(() => this.traced(), { message: does }).toEqual(lines);
    }

    // nothing more
    await waitForTurns(this.page);
    expect(await this.traced(), does).toEqual(lines);
  }

  click(x: number, y: number): Promise<void> {
    return this.page.mouse.click(this.left + x, this.top + y);
  }

  moveTo(x: number, y: number): Promise<void> {
    return this.page.mouse.move(this.left + x, this.top + y);
  }
}
