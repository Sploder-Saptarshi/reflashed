// CRaster::Blt8toI of native/platform/graphics/row_copies.c against AIR's own: rows of an 8-bit bitmap, pixel for
// pixel, scaled, mirrored and turned, give the same pixels and leave the same position.

import { expect, test } from '@playwright/test';
import { expectSame, isMissing, link, NativeModule } from './link';
import { createRandom } from '../lib/random';

const OURS = '_ZN7CRaster7Blt8toIERK7BltInfoR6SPOINTiP4RGBI';
const AIR = 'air_orig_Blt8toI';
const SIZE = 64; // the bitmap is SIZE by SIZE
const MAX = 48; // longest row
// SBitmapCore of an 8-bit bitmap, with a secret of 0: each field and then its check, which is the same number
const PIXELS = 20;
const TABLE = 28;
const FORMAT = 32;
const INDEXED = 6;
const STRIDE = 56;

test.skip(!!isMissing, String(isMissing));

test('rows of an 8-bit bitmap', () => {
  const module = link({
    sources: ['graphics/row_copies.c'],
    objects: ['raster'],
    exports: [OURS, AIR],
  });
  const native = new NativeModule(module, {}, true);
  const bitmap = native.allocate(128);
  const base = native.allocate(SIZE * SIZE);
  const table = native.allocate(4 + 4 * 256);
  const info = native.allocate(40);
  const at = native.allocate(8);
  const output = native.allocate(8 * (MAX + 1));
  const random = createRandom(8);
  native.bytes().set(
    Uint8Array.from({ length: SIZE * SIZE }, () => random(256)),
    base,
  );
  const words = () => new Int32Array(native.memory.buffer);
  for (let i = 0; i < 256; i++) {
    words()[table / 4 + 1 + i] = random(0x1000000) | (random(256) << 24);
  }
  words().set([base, base], (bitmap + PIXELS) / 4);
  words().set([table], (bitmap + TABLE) / 4);
  words().set([INDEXED, INDEXED], (bitmap + FORMAT) / 4);
  words().set([SIZE, SIZE], (bitmap + STRIDE) / 4);

  for (let i = 0; i < 5_000; i++) {
    const count = random(MAX + 1);
    const isTurned = random(4) === 0;
    // magnified, exactly 1, reduced and mirrored
    const step = () =>
      [random(0x8000), 0x10000, random(0x1000), random(0x30000), -random(0x20000), 0][random(6)];
    const stepX = step();
    const stepY = isTurned ? step() : 0;
    // a start from which the whole row stays inside the bitmap
    const start = (by: number) => {
      const reach = by * Math.max(0, count - 1);
      const low = Math.max(0, -reach);
      const high = (SIZE << 16) - 1 - Math.max(0, reach);
      return high < low ? undefined : low + random(high - low + 1);
    };
    const x = start(stepX);
    const y = start(stepY);
    if (x === undefined || y === undefined) {
      continue;
    }

    const [wanted, got] = [AIR, OURS].map((name) => {
      words().set([0, bitmap, stepX, stepY], info / 4);
      words().set([x, y], at / 4);
      native.bytes().fill(0, output, output + 8 * (MAX + 1));
      native.call(name)(info, at, count, output);
      return {
        pixels: native.bytes().slice(output, output + 8 * (MAX + 1)),
        position: [...words().slice(at / 4, at / 4 + 2)],
      };
    });
    const given = () => JSON.stringify({ i, count, x, y, stepX, stepY });
    expectSame(wanted.pixels, got.pixels, given);
    expect(got.position, given()).toEqual(wanted.position);
  }
});
