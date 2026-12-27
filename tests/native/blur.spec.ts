// native/platform/graphics/box_blur_*.c against AIR's own BoxBlurPass: random images, sizes, radii, qualities and strides give the same
// bytes. A pass blurs the rows and turns the image: its columns are the result's rows.

import { test } from '@playwright/test';
import { expectSame, isMissing, type NativeModule } from './link';
import {
  AIR,
  AIR_CHANNEL,
  BLUR_BANDS,
  BLUR_TEMP,
  loadBlur,
  MARGIN,
  OURS,
  OURS_CHANNEL,
  runBlur,
  type Pass,
} from './parts';
import { createRandom, type Random } from '../lib/random';

const UNTOUCHED = 0x5a;

test.skip(!!isMissing, String(isMissing));

let native: NativeModule;

test.beforeAll(() => {
  native = loadBlur();
});

/** The bytes that both write to the target. */
function compare(names: [string, string], source: number, target: number, pass: Pass, what: string): void {
  const size = pass.targetStride * pass.width + MARGIN;
  const [wanted, got] = names.map((name) => {
    native.bytes().fill(UNTOUCHED, target, target + size);
    runBlur(native, name, source, target, pass);
    return native.bytes().slice(target, target + size);
  });
  expectSame(wanted, got, () => `${what} ${JSON.stringify(pass)}`);
}

const randomBlur = (random: Random) =>
  random(3) ? random(26_000) / 100 : random(3) ? 1 + random(255) : 2 ** random(8);

test('images', () => {
  const random = createRandom(12_345);
  for (let i = 0; i < 6000; i++) {
    const width = 1 + random(i % 7 ? 90 : 600);
    const height = 1 + random(i % 3 ? 9 : 40);
    const pass: Pass = {
      width,
      height,
      sourceStride: 4 * (width + random(4)),
      targetStride: 4 * (height + random(4)),
      quality: 1 + random(4),
      blur: randomBlur(random),
    };
    const source = native.heapBase;
    const target = source + pass.sourceStride * height + MARGIN;

    // premultiplied pixels: random, opaque, one colour, mostly transparent, or a block in a transparent image
    const kind = random(5);
    const flat = random(256);
    const block = { left: random(width), width: random(20), top: random(height), height: random(12) };
    const bytes = native.bytes();
    for (let at = 0; at < pass.sourceStride * height; at += 4) {
      const x = (at % pass.sourceStride) / 4 - block.left;
      const y = Math.floor(at / pass.sourceStride) - block.top;
      if (kind === 4 && (x < 0 || x >= block.width || y < 0 || y >= block.height)) {
        bytes.fill(0, source + at, source + at + 4);
        continue;
      }

      const alpha = [random(256), 255, flat, random(8) ? 0 : random(256), random(256)][kind];
      for (let channel = 0; channel < 3; channel++) {
        bytes[source + at + channel] = kind === 2 ? flat : random(alpha + 1);
      }

      bytes[source + at + 3] = alpha;
    }

    compare([AIR, OURS], source, target, pass, `${i}, kind ${kind}`);
  }
});

test('single channels', () => {
  const random = createRandom(54_321);
  for (let i = 0; i < 12_000; i++) {
    const width = 1 + random(i % 7 ? 90 : 700);
    const height = 1 + random(i % 3 ? 20 : 60);
    const pass: Pass = {
      width,
      height,
      sourceStride: width + random(9),
      targetStride: height + random(9),
      quality: 1 + random(4),
      blur: randomBlur(random),
    };
    const source = native.heapBase;
    const target = source + pass.sourceStride * height + MARGIN;

    const kind = random(5);
    const flat = random(256);
    const top = random(height);
    const bottom = top + 1 + random(20);
    const bytes = native.bytes();
    for (let at = 0; at < pass.sourceStride * height; at++) {
      const y = Math.floor(at / pass.sourceStride);
      const inBand = y >= top && y < bottom;
      bytes[source + at] = [random(256), 255, flat, random(8) ? 0 : random(256), inBand ? random(256) : 0][
        kind
      ];
    }

    compare([AIR_CHANNEL, OURS_CHANNEL], source, target, pass, `${i}, kind ${kind}`);
  }
});

test("both passes by bands of columns, and AIR's by way of the whole turned image", () => {
  const random = createRandom(777);
  for (let i = 0; i < 300; i++) {
    const width = 1025 + random(3000);
    const height = 1 + random(60);
    const quality = 1 + random(4);
    const blurX = random(4) ? random(26_000) / 100 : 2 ** random(8);
    const blurY = random(4) ? random(9000) / 100 : 1;
    const thin = random(3);
    const inPlace = random(2) === 1;

    const sourceStride = 4 * (width + random(4));
    const targetStride = inPlace ? sourceStride : 4 * (width + random(4));
    const source = native.heapBase;
    const target = inPlace ? source : source + sourceStride * height + MARGIN;
    const size = targetStride * height;

    native.reset(target + size);
    native.allocate(8 * width * height + 256);
    const picture = new Uint8Array(sourceStride * height);
    for (let at = 0; at < picture.length; at += 4) {
      const alpha = thin && random(200) >= thin ? 0 : random(256);
      picture.set([random(alpha + 1), random(alpha + 1), random(alpha + 1), alpha], at);
    }

    const start = () => {
      native.bytes().fill(UNTOUCHED, target, target + size);
      native.bytes().set(picture, source);
      native.reset(target + size + MARGIN);
    };
    const result = () => native.bytes().slice(target, target + size);
    const turned = 4 * height;

    start();
    const whole = native.allocate(turned * width);
    native.call(AIR)(source, sourceStride, whole, turned, width, height, blurX, quality);
    native.call(AIR)(whole, turned, target, targetStride, height, width, blurY, quality);
    const wanted = result();

    start();
    const temporary = native.call(BLUR_TEMP)(0, 9 << 20, 0);
    native.call(BLUR_BANDS)(source, sourceStride, temporary, turned, width, height, blurX, quality);
    native.call(BLUR_BANDS)(temporary, turned, target, targetStride, height, width, blurY, quality);

    expectSame(wanted, result(), () =>
      JSON.stringify({ i, width, height, quality, blurX, blurY, thin, inPlace }),
    );
  }
});
