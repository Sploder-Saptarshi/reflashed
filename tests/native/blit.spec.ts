// native/platform/graphics/bitmap_blit.c against AIR's own row blit: random rows, lengths, alignments and overlaps give
// the same bytes.

import { test } from '@playwright/test';
import { expectSame, isMissing } from './link';
import { loadBlit } from './parts';
import { createRandom } from '../lib/random';

/** Pixels of the memory that both rows are in. */
const AREA = 300;

test.skip(!!isMissing, String(isMissing));

test('a row of pixels over another', () => {
  const { native, blit } = loadBlit();
  const random = createRandom(1);
  const words = native.words();
  const area = native.allocate(4 * AREA);

  for (let i = 0; i < 20_000; i++) {
    const length = random(70);
    const target = area + 4 * random(200);
    const source = area + 4 * random(200);
    const kind = random(4);

    const pixels = Uint32Array.from({ length: AREA }, () => {
      if (kind === 3 && random(9)) {
        return 0;
      }

      const alpha = kind === 0 ? random(256) : [0, 255, random(256)][random(3)];
      // premultiplied, as bitmaps are, or any colour
      const color =
        kind === 1
          ? (random(alpha + 1) << 16) | (random(alpha + 1) << 8) | random(alpha + 1)
          : random(1 << 24);
      return ((alpha << 24) | color) >>> 0;
    });

    const [wanted, got] = blit.map((draw) => {
      words.set(pixels, area / 4);
      draw(target, source, length);
      return native.bytes().slice(area, area + 4 * AREA);
    });
    expectSame(wanted, got, () => JSON.stringify({ i, length, target, source, kind }));
  }
});
