// The rasteriser's rows, eight or four pixels at a time (native/platform/graphics/blend_modes.c, row_copies.c), against
// AIR's own code.

import { expect, test } from '@playwright/test';
import { isMissing } from './link';
import { BACKGROUND, DRAW, LAST_MODE, loadRaster, NORMAL, randomAlpha } from './parts';
import { createRandom, type Random } from '../lib/random';

test.skip(!!isMissing, String(isMissing));

let raster: ReturnType<typeof loadRaster>;

test.beforeAll(() => {
  raster = loadRaster();
});

test.describe('blend modes', () => {
  for (let mode = NORMAL; mode <= LAST_MODE; mode++) {
    test(`mode ${mode}`, () => {
      const { source, targets, channels, fillRow, blend } = raster;
      const random = createRandom(mode + 1);
      let offByOne = 0;

      for (let i = 0; i < 30_000; i++) {
        const length = 1 + random(19);
        const isSolid = random(4) === 0;
        const isPremultiplied = random(10) !== 0;
        fillRow(source, length, random, isPremultiplied);
        // the pixel after the row too: it must stay as it was
        fillRow(targets[0], length + 1, random, isPremultiplied);
        channels(targets[1], length + 1).set(channels(targets[0], length + 1));
        const before = [...channels(targets[0], length)];

        blend(0, targets[0], length, mode, isSolid);
        blend(1, targets[1], length, mode, isSolid);

        const wanted = channels(targets[0], length + 1);
        const got = channels(targets[1], length + 1);
        const at = wanted.findIndex((value, i) => value !== got[i]);
        if (at < 0) {
          continue;
        }

        // no pixel of a movie: AIR's carry runs into the next channel
        if (mode === NORMAL && !isPremultiplied && Math.abs(wanted[at] - got[at]) === 1) {
          offByOne++;
          continue;
        }

        expect(
          { at, value: got[at] },
          JSON.stringify({
            i,
            length,
            isSolid,
            isPremultiplied,
            source: [...channels(source, length)],
            before,
          }),
        ).toEqual({ at, value: wanted[at] });
      }

      expect(offByOne).toBeLessThan(30);
    });
  }
});

test.describe('copies of rows', () => {
  const WIDTH = 64;
  const pixels = (address: number) => new Uint32Array(raster.native.memory.buffer, address, WIDTH);

  /** Fields of a CRaster, by their offset. */
  const setFields = (fields: Record<number, number>) => {
    const { native, context } = raster;
    for (const [offset, value] of Object.entries(fields)) {
      native.words()[(context + Number(offset)) / 4] = value;
    }
  };

  /** Random pixels everywhere; then `copy` runs for both targets, which must be the same. */
  function check(copy: (isOurs: 0 | 1, target: number, length: number, random: Random) => void): void {
    const { source, targets } = raster;
    const random = createRandom(9);
    for (let i = 0; i < 20_000; i++) {
      const length = 1 + random(23);
      const isPremultiplied = random(4) !== 0;
      const randomPixel = () => {
        const alpha = randomAlpha(random);
        const color = isPremultiplied
          ? (random(alpha + 1) << 16) | (random(alpha + 1) << 8) | random(alpha + 1)
          : random(1 << 24);
        return ((alpha << 24) | color) >>> 0;
      };

      const background = Array.from({ length: WIDTH }, randomPixel);
      pixels(source).set(Array.from({ length: WIDTH }, randomPixel));
      targets.forEach((target) => pixels(target).set(background));

      const options = random(1 << 30);
      copy(0, targets[0], length, createRandom(options));
      copy(1, targets[1], length, createRandom(options));

      const wanted = pixels(targets[0]);
      const got = pixels(targets[1]);
      if (wanted.some((value, i) => value !== got[i])) {
        expect([...got], `${i}, length ${length}`).toEqual([...wanted]);
      }
    }
  }

  test('from the surface', () => {
    check((isOurs, target, length, random) => {
      const { native, source, context } = raster;
      native.bytes()[context + 225] = random(2);
      setFields({
        60: source,
        228: source,
        236: 4 * WIDTH,
        240: random(3),
        244: random(2), // without a row or with one
        248: random(4),
      });
      native.call(BACKGROUND[isOurs])(context, 1, 1 + length, target);
    });
  });

  test('to the surface', () => {
    check((isOurs, target, length, random) => {
      const { native, source, context } = raster;
      const isOpaque = random(2);
      const row = new Uint16Array(native.memory.buffer, source, 4 * length);
      row.forEach((value, i) => (row[i] = value & 255));

      if (isOurs) {
        setFields({ 60: target, 104: 0, 248: 1 });
        native.call(DRAW)(context, 1, 1 + length, source, isOpaque);
        return;
      }

      // AIR's own is not in the build: this is what it does
      for (let i = 0; i < length; i++) {
        const [blue, green, red, alpha] = row.subarray(4 * i);
        pixels(target)[2 + i] = (blue | (green << 8) | (red << 16) | ((isOpaque ? 255 : alpha) << 24)) >>> 0;
      }
    });
  });
});
