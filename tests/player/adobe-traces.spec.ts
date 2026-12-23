// What movies trace here against Adobe's player: tests/movies/adobe has each movie with the recording beside it.

import { readdirSync, readFileSync } from 'node:fs';
import path from 'node:path';
import { fromRoot } from '../../scripts/paths';
import { expect, test } from '../lib/test';
import { serveTracePage, TRACE_PAGE } from '../ruffle/serve';

const ADOBE = fromRoot('tests/movies/adobe');
const TIME_ZONES: Record<string, string> = { dates: 'Europe/Berlin' };
const LONG: Record<string, number> = { endless: 1100 };

/** The recordings are from the debug player, which adds the text of an uncaught error and its stack. */
const asRelease = (text: string) =>
  text
    .replace(/\r\n?/g, '\n')
    .replace(/^\tat .*\n?/gm, '')
    .replace(/^((?:\w*Error: )?Error #\d+): .*/gm, '$1')
    .trim()
    .split('\n');

/** Haxe's trace() says where in the source it is, which the recordings leave out. */
const withoutLines = (text: string) => text.replace(/^Main\.hx:\d+: /gm, '');

const recordings = readdirSync(ADOBE, { recursive: true, encoding: 'utf8' })
  .filter((file) => file.endsWith('.txt'))
  .map((file) => file.slice(0, -'.txt'.length));

for (const name of recordings) {
  test.describe(() => {
    test.use({ timezoneId: TIME_ZONES[name] ?? 'UTC' });

    test(name, async ({ page, server }) => {
      serveTracePage(server);
      await page.goto(server.url(TRACE_PAGE));
      const { out } = await page.evaluate((job) => window.run(job), {
        url: `movies/adobe/${name}.swf`,
        ticks: LONG[name] ?? 72,
        long: name in LONG,
        fps: 24,
        expect: null,
      });

      const recorded = readFileSync(path.join(ADOBE, `${name}.txt`), 'utf8');
      expect(asRelease(withoutLines(out))).toEqual(asRelease(recorded));
    });
  });
}
