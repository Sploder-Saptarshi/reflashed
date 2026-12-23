// native/platform/graphics/bitmap_blit.c against AIR's own row blit: random rows, lengths, alignments and overlaps give the same bytes.

import { test } from '@playwright/test';
import { bench, expectSame, isMissing, link, NativeModule } from './link';
import { createRandom } from '../lib/random';

const AIR = 'air_orig_PixelBlit32Ato32';
const OURS = '_ZL18PixelBlit32Ato32_CRK11BlitContext';
/** Pixels of the memory that both rows are in. */
const AREA = 300;

test.skip(!!isMissing, String(isMissing));

test('a row of pixels over another', () => {
  const native = new NativeModule(
    link({ sources: ['graphics/bitmap_blit.c'], objects: ['mcbmpcache'], exports: [AIR, OURS] }),
  );
  const random = createRandom(1);
  const words = native.words();
  const context = native.allocate(16);
  const area = native.allocate(4 * AREA);

  const blit = (name: string, target: number, source: number, length: number) => {
    words.set([target, source, length], context / 4);
    native.call(name)(context);
  };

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
      return ((alpha << 24) | random(1 << 24)) >>> 0;
    });

    const [wanted, got] = [AIR, OURS].map((name) => {
      words.set(pixels, area / 4);
      blit(name, target, source, length);
      return native.bytes().slice(area, area + 4 * AREA);
    });
    expectSame(wanted, got, () => JSON.stringify({ i, length, target, source, kind }));
  }

  const width = 7000;
  const source = native.allocate(4 * width);
  const target = native.allocate(4 * width);
  words.set(
    Array.from({ length: width }, (_, x) => (x % 1800 < 500 ? 0x80402010 : 0)),
    source / 4,
  );
  for (const name of [AIR, OURS]) {
    bench(`${name}, 3000 rows of ${width}`, () => {
      for (let row = 0; row < 3000; row++) {
        blit(name, target, source, width);
      }
    });
  }
});
