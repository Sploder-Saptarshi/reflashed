/* PixelBlit32Ato32 (AIR's module mcbmpcache): a row of premultiplied pixels over an opaque or premultiplied
 * row, four at a time in SIMD128. The arithmetic is AIR's own, on 32-bit lanes, so the pixels are the same
 * bit for bit, also for colours above their alpha; runs of four transparent or four opaque pixels skip it. */
#include <wasm_simd128.h>
#include <stdint.h>
#include "../../air-names.h"

typedef struct {
  uint32_t *dst;
  const uint32_t *src;
  int n;
} blit;

static inline uint32_t over(uint32_t d, uint32_t s) {
  uint32_t a = s >> 24, k = 256 - a;
  if (a == 255) {
    return s;
  }
  if (!a) {
    return d;
  }
  return ((((d & 0xff00ff) * k >> 8) & 0xff00ff) + (s & 0xff00ff)) |
         ((((d >> 8) & 0xff00ff) * k & 0xff00ff00) + (s & 0xff00ff00));
}

void PixelBlit32Ato32_C(const blit *c) {
  uint32_t *d = c->dst;
  const uint32_t *s = c->src;
  int n = c->n, i = 0;
  uintptr_t gap = (uintptr_t)d - (uintptr_t)s;
  if (gap == 0 || gap >= 16) { /* a copy onto itself a few pixels on goes one by one, as AIR's */
    const v128_t rb = wasm_i32x4_const_splat(0xff00ff), ag = wasm_i32x4_const_splat((int)0xff00ff00),
                 top = wasm_i32x4_const_splat((int)0xff000000), zero = wasm_i32x4_const_splat(0);
    for (; i + 4 <= n; i += 4) {
      v128_t S_ = wasm_v128_load(s + i), al = wasm_v128_and(S_, top);
      if (!wasm_v128_any_true(al)) {
        continue;
      }
      v128_t full = wasm_i32x4_eq(al, top);
      if (wasm_i32x4_all_true(full)) {
        wasm_v128_store(d + i, S_);
        continue;
      }
      v128_t D = wasm_v128_load(d + i),
             k = wasm_i32x4_sub(wasm_i32x4_const_splat(256), wasm_u32x4_shr(S_, 24));
      v128_t lo = wasm_i32x4_add(
          wasm_v128_and(wasm_u32x4_shr(wasm_i32x4_mul(wasm_v128_and(D, rb), k), 8), rb),
          wasm_v128_and(S_, rb));
      v128_t hi = wasm_i32x4_add(
          wasm_v128_and(wasm_i32x4_mul(wasm_v128_and(wasm_u32x4_shr(D, 8), rb), k), ag),
          wasm_v128_and(S_, ag));
      v128_t r = wasm_v128_bitselect(S_, wasm_v128_or(lo, hi), full);
      wasm_v128_store(d + i, wasm_v128_bitselect(D, r, wasm_i32x4_eq(al, zero)));
    }
  }
  for (; i < n; i++) {
    d[i] = over(d[i], s[i]);
  }
}
