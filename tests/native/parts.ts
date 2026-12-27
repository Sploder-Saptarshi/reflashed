// How the tests and tests/tools/bench.ts load and call the parts of native/platform that they look at.

import { link, NativeModule } from './link';
import type { Random } from '../lib/random';

/**
 * native/platform/graphics/bitmap_blit.c and AIR's own: `blit[isOurs](target, source, length)` draws a row over
 * another.
 */
export function loadBlit() {
  const names = ['air_orig_PixelBlit32Ato32', '_ZL18PixelBlit32Ato32_CRK11BlitContext'];
  const native = new NativeModule(
    link({ sources: ['graphics/bitmap_blit.c'], objects: ['mcbmpcache'], exports: names }),
  );
  const context = native.allocate(16);
  const blit = names.map((name) => (target: number, source: number, length: number) => {
    native.words().set([target, source, length], context / 4);
    native.call(name)(context);
  }) as [AirOrOurs, AirOrOurs];
  return { native, blit };
}

type AirOrOurs = (target: number, source: number, length: number) => void;

/** CRaster::GetBackground32 and CRaster::DrawRGBSlab32. */
export const BACKGROUND = ['air_orig_GetBackground32', '_ZN7CRaster15GetBackground32EPS_iiP4RGBI'];
export const DRAW = '_ZN7CRaster13DrawRGBSlab32EPS_iiPK4RGBIb';
const COMPOSITE = ['air_orig_CompositeRGB', 'reflashed_composite_rgb'];
const COMPOSITE_SOLID = ['air_orig_CompositeSolid', 'reflashed_composite_solid'];
const BLEND = ['air_orig_BlendRGB', 'reflashed_blend_rgb'];

export const NORMAL = 0;
export const LAST_MODE = 14;

/** Often fully opaque or transparent. */
export const randomAlpha = (random: Random) => [255, 0, random(256), random(256)][random(4)];

/** The blend modes and row copies, ours and AIR's, with memory for a source, two targets and a CRaster. */
export function loadRaster() {
  const module = link({
    sources: ['graphics/blend_modes.c', 'graphics/row_copies.c'],
    objects: ['raster'],
    exports: ['gUseNEON', DRAW, ...BACKGROUND, ...COMPOSITE, ...COMPOSITE_SOLID, ...BLEND],
  });
  const native = new NativeModule(module, {}, true);
  native.bytes()[native.address('gUseNEON')] = 1;
  const source = native.allocate(16_384);
  const targets: [number, number] = [native.allocate(16_384), native.allocate(16_384)];
  const context = native.allocate(1024);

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

  return { native, source, targets, context, channels, fillRow, blend };
}

/** The box blur, ours and AIR's: images, single channels, and our passes by bands of columns. */
export const AIR = 'air_orig_BoxBlurPass';
export const OURS = '_ZL11BoxBlurPassPhiS_ijjdi';
export const AIR_CHANNEL = 'air_orig_BoxBlurPassByte';
export const OURS_CHANNEL = '_ZL15BoxBlurPassBytePhiS_ijjdi';
export const BLUR_TEMP = 'reflashed_blur_temp';
export const BLUR_BANDS = 'reflashed_blur_pass';
/** Bytes around a target that a blur must leave. */
export const MARGIN = 64;

export interface Pass {
  width: number;
  height: number;
  sourceStride: number;
  targetStride: number;
  blur: number;
  quality: number;
}

export function loadBlur(): NativeModule {
  const module = link({
    sources: ['graphics/box_blur_color.c', 'graphics/box_blur_alpha.c', 'graphics/box_blur_bands.c'],
    objects: ['bmpfilters'],
    exports: [AIR, OURS, AIR_CHANNEL, OURS_CHANNEL, BLUR_TEMP, BLUR_BANDS],
  });
  const allocate = (size: number): number => native.allocate(size);
  const native: NativeModule = new NativeModule(module, {
    floor: Math.floor,
    _ZN4MMgc12SystemDeleteEPv: () => {},
    _ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE: allocate,
    _ZN4MMgc11FixedMalloc14OutOfLineAllocEmNS_15FixedMallocOptsE: (_heap, size) => allocate(size),
  });
  return native;
}

export function runBlur(
  native: NativeModule,
  name: string,
  source: number,
  target: number,
  pass: Pass,
): void {
  const { width, height, sourceStride, targetStride, blur, quality } = pass;
  // its own memory comes after the target
  native.reset(target + targetStride * width + MARGIN);
  native.call(name)(source, sourceStride, target, targetStride, width, height, blur, quality);
}
