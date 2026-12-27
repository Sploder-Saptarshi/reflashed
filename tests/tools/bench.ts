// How fast our drawing code is, next to AIR's own: `npx tsx tests/tools/bench.ts`, with the native build in W.

import { isMissing, type NativeModule } from '../native/link';
import {
  AIR,
  AIR_CHANNEL,
  loadBlit,
  loadBlur,
  loadRaster,
  NORMAL,
  OURS,
  OURS_CHANNEL,
  runBlur,
} from '../native/parts';
import { createRandom } from '../lib/random';

const WHOSE = ['AIR', 'ours'];

/** Prints the time of a call, the best of some. */
function bench(name: string, run: () => void, times = 8): void {
  let best = Infinity;
  for (let i = 0; i < times; i++) {
    const start = performance.now();
    run();
    best = Math.min(best, performance.now() - start);
  }

  console.log(`${name}: ${best.toFixed(3)} ms`);
}

function benchBlendModes(): void {
  const { source, targets, fillRow, blend } = loadRaster();
  const length = 256;
  const modes = { normal: NORMAL, multiply: 3, screen: 4, difference: 7, overlay: 13 };
  for (const [name, mode] of Object.entries(modes)) {
    const random = createRandom(1);
    fillRow(source, length, random, true);
    fillRow(targets[0], length, random, true);
    for (const isOurs of [0, 1] as const) {
      bench(`${name}, ${WHOSE[isOurs]}, 10000 rows of ${length}`, () => {
        for (let i = 0; i < 10_000; i++) {
          blend(isOurs, targets[0], length, mode, false);
        }
      });
    }
  }
}

function benchBlit(): void {
  const { native, blit } = loadBlit();
  const width = 7000;
  const source = native.allocate(4 * width);
  const target = native.allocate(4 * width);
  native.words().set(
    Array.from({ length: width }, (_, x) => (x % 1800 < 500 ? 0x80402010 : 0)),
    source / 4,
  );
  blit.forEach((draw, isOurs) => {
    bench(`bitmap over bitmap, ${WHOSE[isOurs]}, 3000 rows of ${width}`, () => {
      for (let row = 0; row < 3000; row++) {
        draw(target, source, width);
      }
    });
  });
}

function benchBlur(native: NativeModule): void {
  const random = createRandom(1);
  const sizes = [
    { title: 'an image', names: [AIR, OURS], bytes: 4, width: 720, height: 1280, blur: 40.5, quality: 2 },
    {
      title: 'a channel',
      names: [AIR_CHANNEL, OURS_CHANNEL],
      bytes: 1,
      width: 300,
      height: 200,
      blur: 8,
      quality: 2,
    },
    {
      title: 'a sparse image',
      names: [AIR, OURS],
      bytes: 4,
      width: 3600,
      height: 2600,
      blur: 60,
      quality: 3,
    },
  ];

  for (const { title, names, bytes, ...size } of sizes) {
    const pass = { ...size, sourceStride: bytes * size.width, targetStride: bytes * size.height };
    const length = pass.sourceStride * size.height;
    native.reset();
    const source = native.allocate(length);
    const target = native.allocate(length);
    native.allocate(1 << 20);

    const memory = native.bytes();
    for (let at = 0; at < length; at++) {
      const x = Math.floor(at / bytes) % size.width;
      const y = Math.floor(at / pass.sourceStride);
      const isEmpty = title === 'a sparse image' && (y % 650 >= 300 || x % 1800 >= 700);
      memory[source + at] = isEmpty ? 0 : at % 4 === 3 ? 255 : random(256);
    }

    names.forEach((name, isOurs) => {
      bench(`box blur, ${WHOSE[isOurs]}, ${title} of ${size.width} x ${size.height}`, () =>
        runBlur(native, name, source, target, pass),
      );
    });
  }
}

if (isMissing) {
  console.error(isMissing);
  process.exit(1);
}

benchBlendModes();
benchBlit();
benchBlur(loadBlur());
