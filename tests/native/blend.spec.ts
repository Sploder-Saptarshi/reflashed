// The rasteriser's rows, eight or four pixels at a time (native/platform/graphics/blend_modes.c, row_copies.c), against AIR's own code.

import { expect, test } from '@playwright/test';
import { bench, isMissing, link, NativeModule } from './link';
import { createRandom, type Random } from '../lib/random';

test.skip(!!isMissing, String(isMissing));

/** BlitContext and CRaster::GetBackground32, CRaster::DrawRGBSlab32. */
const BLIT = ['air_orig_PixelBlit32Ato32', '_ZL18PixelBlit32Ato32_CRK11BlitContext'];
const BACKGROUND = ['air_orig_GetBackground32', '_ZN7CRaster15GetBackground32EPS_iiP4RGBI'];
const DRAW = '_ZN7CRaster13DrawRGBSlab32EPS_iiPK4RGBIb';
const COMPOSITE = ['air_orig_CompositeRGB', 'reflashed_composite_rgb'];
const COMPOSITE_SOLID = ['air_orig_CompositeSolid', 'reflashed_composite_solid'];
const BLEND = ['air_orig_BlendRGB', 'reflashed_blend_rgb'];

const NORMAL = 0;
const LAST_MODE = 14;
const MODES = { normal: 0, multiply: 3, screen: 4, difference: 7, overlay: 13 };

let native: NativeModule;
let source: number;
/** Two copies of what is drawn on: for AIR's code and for ours. */
let targets: [number, number];
let context: number;

test.beforeAll(() => {
  const module = link({
    sources: ['graphics/blend_modes.c', 'graphics/row_copies.c', 'graphics/bitmap_blit.c'],
    objects: ['raster', 'mcbmpcache'],
    exports: ['gUseNEON', DRAW, ...BLIT, ...BACKGROUND, ...COMPOSITE, ...COMPOSITE_SOLID, ...BLEND],
  });
  native = new NativeModule(module, {}, true);
  native.bytes()[native.address('gUseNEON')] = 1;
  source = native.allocate(16_384);
  targets = [native.allocate(16_384), native.allocate(16_384)];
  context = native.allocate(1024);
});

/** Often fully opaque or transparent. */
const randomAlpha = (random: Random) => [255, 0, random(256), random(256)][random(4)];

test.describe('blend modes', () => {
  /** Pixels of 16 bits a channel: blue, green, red, alpha. */
  const channels = (address: number, length: number) =>
    new Uint16Array(native.memory.buffer, address, 4 * length);

  function fillRow(address: number, length: number, random: Random, isPremultiplied: boolean): void {
    const row = channels(address, length);
    for (let i = 0; i < length; i++) {
      const alpha = randomAlpha(random);
      for (let channel = 0; channel < 3; channel++) {
        const half = alpha >> 1;
        row[4 * i + channel] = isPremultiplied
          ? [alpha, 0, random(alpha + 1), random(alpha + 1), half, half + (alpha ? 1 : 0)][random(6)]
          : random(256);
      }

      row[4 * i + 3] = alpha;
    }
  }

  function blend(isOurs: 0 | 1, target: number, length: number, mode: number, isSolid: boolean): void {
    if (mode === NORMAL) {
      native.call((isSolid ? COMPOSITE_SOLID : COMPOSITE)[isOurs])(source, target, length);
    } else {
      native.call(BLEND[isOurs])(source, target, length, mode, Number(isSolid), 0);
    }
  }

  for (let mode = NORMAL; mode <= LAST_MODE; mode++) {
    test(`mode ${mode}`, () => {
      const random = createRandom(mode + 1);
      let offByOne = 0;

      for (let i = 0; i < 30_000; i++) {
        const length = 1 + random(19);
        const isSolid = random(4) === 0;
        const isPremultiplied = random(10) !== 0;
        fillRow(source, length, random, isPremultiplied);
        fillRow(targets[0], length, random, isPremultiplied);
        channels(targets[1], length).set(channels(targets[0], length));
        const before = [...channels(targets[0], length)];

        blend(0, targets[0], length, mode, isSolid);
        blend(1, targets[1], length, mode, isSolid);

        const wanted = channels(targets[0], length);
        const got = channels(targets[1], length);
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

  test('speed (BENCH=1)', () => {
    test.skip(!process.env.BENCH, 'BENCH is not set');
    const length = 256;
    for (const [name, mode] of Object.entries(MODES)) {
      const random = createRandom(1);
      fillRow(source, length, random, true);
      fillRow(targets[0], length, random, true);
      for (const isOurs of [0, 1] as const) {
        bench(`${name}, ${isOurs ? 'ours' : 'AIR'}, 10000 rows of ${length}`, () => {
          for (let i = 0; i < 10_000; i++) {
            blend(isOurs, targets[0], length, mode, false);
          }
        });
      }
    }
  });
});

test.describe('copies of rows', () => {
  const WIDTH = 64;
  const pixels = (address: number) => new Uint32Array(native.memory.buffer, address, WIDTH);

  /** Fields of a CRaster, by their offset. */
  const setFields = (fields: Record<number, number>) => {
    for (const [offset, value] of Object.entries(fields)) {
      native.words()[(context + Number(offset)) / 4] = value;
    }
  };

  /** Random pixels everywhere; then `copy` runs for both targets, which must be the same. */
  function check(copy: (isOurs: 0 | 1, target: number, length: number, random: Random) => void): void {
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

  test('bitmap over bitmap', () => {
    check((isOurs, target, length) => {
      setFields({ 0: target, 4: source, 8: length });
      native.call(BLIT[isOurs])(context);
    });
  });

  test('from the surface', () => {
    check((isOurs, target, length, random) => {
      native.bytes()[context + 225] = random(2);
      setFields({
        60: source,
        228: source,
        236: 1,
        240: random(3),
        244: 4 * random(40),
        248: random(4),
      });
      native.call(BACKGROUND[isOurs])(context, 1, 1 + length, target);
    });
  });

  test('to the surface', () => {
    check((isOurs, target, length, random) => {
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
