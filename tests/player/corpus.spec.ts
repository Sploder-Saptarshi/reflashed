// The movies of tests/movies/corpus test one part of the player each (their source: tests/movies/corpus/src) and paint
// the result: green (0, 204, 0), or (204, <number of the check that failed>, <error>). AS2 movies are called as2_*.

import { readdirSync } from 'node:fs';
import { fromRoot } from '../../scripts/paths';
import { colorOnScreen } from '../lib/pixels';
import { openMovie, type Pixel, stageState } from '../lib/stage';
import { expect, test } from '../lib/test';

const movies = readdirSync(fromRoot('tests/movies/corpus'))
  .filter((file) => file.endsWith('.swf'))
  .map((file) => file.slice(0, -'.swf'.length));

function verdict([red, green, blue]: Pixel): string | null {
  if (red === 0 && green === 204 && blue === 0) {
    return 'passed';
  }

  return red === 204 && blue < 255 ? `check ${green} failed, error ${blue}` : null;
}

// How long each may take to say. filt_shadow_exact adds up some 8 million pixels in its own script, which in the
// interpreter is 13 s on a desktop core and over 45 s on GitHub's runners.
const PATIENCE: Record<string, number> = { filt_shadow_exact: 150_000 };

for (const [compiler, options] of [
  ['JIT', {}],
  ['interpreter', { jit: 0 }],
] as const) {
  test.describe(compiler, () => {
    for (const movie of movies) {
      test(movie, async ({ page, server }) => {
        const patience = PATIENCE[movie] ?? 45_000;
        test.setTimeout(patience + 45_000);
        await openMovie(page, server, `/movies/corpus/${movie}.swf`, options);
        await expect
          .poll(
            async () => {
              const { error, pixel } = await stageState(page);
              return error ?? (pixel && verdict(pixel)) ?? 'no verdict yet';
            },
            { timeout: patience, intervals: [400] },
          )
          .toMatch(/^(?!no verdict yet)/);

        const { error, pixel } = await stageState(page);
        // the player's log has what the movie said about the check
        const log = await page.evaluate(() => window.player!.log.slice(-20).join('\n'));
        expect(error ?? verdict(pixel!), log).toBe('passed');
      });
    }
  });
}

// longer than any room set aside for them (platform/system/sandbox.c, platform/page/flash_vars.c)
test('a web address and FlashVars of any length', async ({ page, server }) => {
  server.page(
    '/long',
    `<!DOCTYPE html>
<script>window.Reflashed = { config: { autoplay: 'on' } };</script>
<script src="/reflashed.js"></script>
<embed type="application/x-shockwave-flash" width="320" height="240"
  src="/movies/corpus/sec_sandbox.swf?q=${'q'.repeat(5000)}" flashvars="long=${'x'.repeat(70_000)}&end=%C3%A9">`,
  );
  await page.goto(server.url('/long'));
  const movie = page.locator('reflashed-player');
  await expect
    .poll(async () => verdict([...(await colorOnScreen(movie)), 255]) ?? 'no verdict yet', {
      timeout: 45_000,
    })
    .toMatch(/^(?!no verdict yet)/);
  expect(verdict([...(await colorOnScreen(movie)), 255])).toBe('passed');
});
