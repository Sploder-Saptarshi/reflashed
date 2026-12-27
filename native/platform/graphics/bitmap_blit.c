// PixelBlit32Ato32 (AIR's module mcbmpcache): a row of premultiplied pixels over an opaque or premultiplied
// row, four at a time. The arithmetic is AIR's own, on 32-bit lanes, so the pixels are the same bit for bit,
// also for colours above their alpha; runs of four transparent or four opaque pixels skip it.
#include "../../air_names.h"
#include "pixels.h"

typedef struct {
  uint32_t *output;
  const uint32_t *source;
  int count;
} Blit;

// Two channels of the four, with room above each
#define RED_BLUE 0x00ff00ffu
#define ALPHA_GREEN 0xff00ff00u

static inline uint32_t put_over(uint32_t top, uint32_t below) {
  uint32_t alpha = top >> 24, rest = 256 - alpha;
  if (alpha == 255) {
    return top;
  }
  if (!alpha) {
    return below;
  }
  uint32_t red_blue = ((below & RED_BLUE) * rest >> 8 & RED_BLUE) + (top & RED_BLUE);
  uint32_t alpha_green = ((below >> 8 & RED_BLUE) * rest & ALPHA_GREEN) + (top & ALPHA_GREEN);
  return red_blue | alpha_green;
}

static inline void put_four_over(const uint32_t *source, uint32_t *output) {
  const v128_t red_blue = wasm_i32x4_const_splat((int)RED_BLUE),
               alpha_green = wasm_i32x4_const_splat((int)ALPHA_GREEN);
  const v128_t opaque = wasm_i32x4_const_splat((int)0xff000000);
  v128_t top = wasm_v128_load(source), alphas = wasm_v128_and(top, opaque);
  if (!wasm_v128_any_true(alphas)) {
    return;
  }
  v128_t is_opaque = wasm_i32x4_eq(alphas, opaque);
  if (wasm_i32x4_all_true(is_opaque)) {
    wasm_v128_store(output, top);
    return;
  }
  v128_t below = wasm_v128_load(output);
  v128_t rest = wasm_i32x4_sub(wasm_i32x4_const_splat(256), wasm_u32x4_shr(top, 24));
  v128_t red_blue_below = wasm_u32x4_shr(wasm_i32x4_mul(wasm_v128_and(below, red_blue), rest), 8);
  v128_t alpha_green_below = wasm_i32x4_mul(wasm_v128_and(wasm_u32x4_shr(below, 8), red_blue), rest);
  v128_t mixed = wasm_v128_or(
      wasm_i32x4_add(wasm_v128_and(red_blue_below, red_blue), wasm_v128_and(top, red_blue)),
      wasm_i32x4_add(wasm_v128_and(alpha_green_below, alpha_green), wasm_v128_and(top, alpha_green)));
  v128_t is_transparent = wasm_i32x4_eq(alphas, wasm_i32x4_const_splat(0));
  mixed = wasm_v128_bitselect(top, mixed, is_opaque);
  wasm_v128_store(output, wasm_v128_bitselect(below, mixed, is_transparent));
}

void PixelBlit32Ato32_C(const Blit *blit) {
  uint32_t *output = blit->output;
  const uint32_t *source = blit->source;
  int i = 0;
  uintptr_t distance = (uintptr_t)output - (uintptr_t)source;
  if (distance == 0 ||
      distance >= sizeof(v128_t)) {  // a copy onto itself a few pixels on goes one by one, as AIR's
    for (; i + 4 <= blit->count; i += 4) {
      put_four_over(source + i, output + i);
    }
  }
  for (; i < blit->count; i++) {
    output[i] = put_over(source[i], output[i]);
  }
}
