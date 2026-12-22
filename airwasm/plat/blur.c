/* The box blur pass of BlurFilter, GlowFilter and DropShadowFilter (AIR's BoxBlurPass in bmpfilters), four rows at a
 * time in SIMD128. AIR's own runs one row at a time and writes each output pixel into another line (the pass transposes:
 * the horizontal and the vertical blur are the same code), so a full-screen blur misses the cache on every pixel.
 * tools/air/irpatch.txt renames AIR's (air_orig_BoxBlurPass) and makes getBlurParams, which picks the integer weights,
 * callable. The pixels are the same as AIR's bit for bit: tools/tests/blurcmp.sh compares the two.
 *
 * The window: output i is (sum + wIn * src[i + n] - wOut * src[i - n]) / total, src clamped to the row, where sum is the
 * running sum of the full-weight pixels; then sum += (src[i + n] - src[i - n]) << shl. All of AIR's special cases
 * (weights that are powers of two) are this formula. Channel sums stay under 65536. */
#include <wasm_simd128.h>
#include <stddef.h>
#include <stdint.h>
void *malloc(size_t); void free(void *);

typedef struct { uint32_t n, span, shift, r3, r4, mul, start, shl, wIn, wOut, p10, p11, middle; } blur_params;   /* struct blur_params_t */
_Bool _ZL13getBlurParamsdiR13blur_params_t(double blur, int width, blur_params *p);

/* four pixels of four rows <-> one vector per column */
#define TRANSPOSE4(a, b, c, d) do { v128_t t0 = wasm_i32x4_shuffle(a, b, 0, 4, 1, 5), t1 = wasm_i32x4_shuffle(c, d, 0, 4, 1, 5), \
    t2 = wasm_i32x4_shuffle(a, b, 2, 6, 3, 7), t3 = wasm_i32x4_shuffle(c, d, 2, 6, 3, 7); \
    a = wasm_i64x2_shuffle(t0, t1, 0, 2); b = wasm_i64x2_shuffle(t0, t1, 1, 3); c = wasm_i64x2_shuffle(t2, t3, 0, 2); d = wasm_i64x2_shuffle(t2, t3, 1, 3); } while (0)

static inline void put(uint8_t *d, v128_t v, int rows) {
    if (rows == 4) { wasm_v128_store(d, v); return; }
    uint32_t t[4]; wasm_v128_store(t, v);
    for (int r = 0; r < rows; r++) ((uint32_t *)d)[r] = t[r];
}

typedef struct { v128_t lo, hi; } sums;   /* u16 per channel: rows 0-1, rows 2-3 */

/* the sums divided by the total weight; a pixel whose alpha comes out below 1 is 0, as in AIR */
static inline __attribute__((always_inline)) v128_t divide(v128_t lo, v128_t hi, v128_t mul, uint32_t shift) {
    v128_t alpha = wasm_i16x8_shuffle(lo, hi, 3, 3, 7, 7, 11, 11, 15, 15), px;
    if (shift) {
        v128_t m = wasm_i16x8_const_splat(255);
        px = wasm_u8x16_narrow_i16x8(wasm_v128_and(wasm_u16x8_shr(lo, shift), m), wasm_v128_and(wasm_u16x8_shr(hi, shift), m));
    } else {
        v128_t a = wasm_u32x4_shr(wasm_i32x4_mul(wasm_u32x4_extend_low_u16x8(lo), mul), 24), b = wasm_u32x4_shr(wasm_i32x4_mul(wasm_u32x4_extend_high_u16x8(lo), mul), 24);
        v128_t c = wasm_u32x4_shr(wasm_i32x4_mul(wasm_u32x4_extend_low_u16x8(hi), mul), 24), d = wasm_u32x4_shr(wasm_i32x4_mul(wasm_u32x4_extend_high_u16x8(hi), mul), 24);
        px = wasm_u8x16_narrow_i16x8(wasm_i16x8_narrow_i32x4(a, b), wasm_i16x8_narrow_i32x4(c, d));
    }
    return wasm_v128_andnot(px, wasm_i32x4_eq(alpha, wasm_i32x4_const_splat(0)));
}

static inline __attribute__((always_inline)) void run(const v128_t *src, uint8_t *dst, int step, int rows, uint32_t w, const blur_params *p, const uint32_t shift) {
    const v128_t mul = wasm_i32x4_splat((int)p->mul), wIn = wasm_i16x8_splat((short)p->wIn), wOut = wasm_i16x8_splat((short)p->wOut);
    const uint32_t n = p->n, shl = p->shl;
#define LO(v) wasm_u16x8_extend_low_u8x16(v)
#define HI(v) wasm_u16x8_extend_high_u8x16(v)
    v128_t flo = LO(src[0]), fhi = HI(src[0]), start = wasm_i16x8_splat((short)p->start);
    v128_t slo = wasm_i16x8_mul(flo, start), shi = wasm_i16x8_mul(fhi, start);
    for (uint32_t i = 0; i < n; i++) {
        slo = wasm_i16x8_add(slo, wasm_i16x8_shl(wasm_i16x8_sub(LO(src[i]), flo), shl));
        shi = wasm_i16x8_add(shi, wasm_i16x8_shl(wasm_i16x8_sub(HI(src[i]), fhi), shl));
    }
#define STEP(IN, OUT) do { \
        v128_t in = (IN), ou = (OUT), il = LO(in), ih = HI(in), ol = LO(ou), oh = HI(ou); \
        put(dst, divide(wasm_i16x8_sub(wasm_i16x8_add(slo, wasm_i16x8_mul(il, wIn)), wasm_i16x8_mul(ol, wOut)), \
                        wasm_i16x8_sub(wasm_i16x8_add(shi, wasm_i16x8_mul(ih, wIn)), wasm_i16x8_mul(oh, wOut)), mul, shift), rows); \
        slo = wasm_i16x8_add(slo, wasm_i16x8_shl(wasm_i16x8_sub(il, ol), shl)); shi = wasm_i16x8_add(shi, wasm_i16x8_shl(wasm_i16x8_sub(ih, oh), shl)); \
        dst += step; } while (0)
    for (uint32_t i = 0; i < n; i++) STEP(src[i + n], src[0]);
    for (uint32_t i = 0; i < p->middle; i++) STEP(src[i + p->span], src[i]);
    for (uint32_t i = w - 2 * n; i < w - n; i++) STEP(src[w - 1], src[i]);
}

void _ZL11BoxBlurPassPhiS_ijjdi(uint8_t *src, int srcStride, uint8_t *dst, int dstStride, uint32_t w, uint32_t h, double blur, int quality) {
    if (!w || !h) return;
    blur_params p; _Bool on = _ZL13getBlurParamsdiR13blur_params_t(blur, (int)w, &p);
    if (on && quality <= 0) return;
    uint32_t cols = (w + 3) & ~3u;
    v128_t *buf = malloc((size_t)cols * 16 * 2 + 16); if (!buf) return;
    v128_t *a = (v128_t *)(((uintptr_t)buf + 15) & ~15u), *b = a + cols;
    for (uint32_t y = 0; y < h; y += 4, src += 4 * srcStride, dst += 16) {
        int rows = h - y < 4 ? (int)(h - y) : 4;
        const uint8_t *r0 = src, *r1 = rows > 1 ? r0 + srcStride : r0, *r2 = rows > 2 ? r1 + srcStride : r0, *r3 = rows > 3 ? r2 + srcStride : r0;
        uint32_t x = 0;
        for (; x + 4 <= w; x += 4) {
            v128_t c0 = wasm_v128_load(r0 + 4 * x), c1 = wasm_v128_load(r1 + 4 * x), c2 = wasm_v128_load(r2 + 4 * x), c3 = wasm_v128_load(r3 + 4 * x);
            TRANSPOSE4(c0, c1, c2, c3); a[x] = c0; a[x + 1] = c1; a[x + 2] = c2; a[x + 3] = c3;
        }
        for (; x < w; x++) a[x] = wasm_i32x4_make(((const int *)r0)[x], ((const int *)r1)[x], ((const int *)r2)[x], ((const int *)r3)[x]);
        if (!on) { uint8_t *d = dst; for (x = 0; x < w; x++, d += dstStride) put(d, a[x], rows); continue; }   /* too small to blur: copied */
        v128_t *s = a, *t = b;
        for (int q = 0; q < quality; q++) {
            int last = q == quality - 1; uint8_t *d = last ? dst : (uint8_t *)t; int step = last ? dstStride : 16, rr = last ? rows : 4;
            if (p.shift) run(s, d, step, rr, w, &p, p.shift); else if (rr == 4) run(s, d, step, 4, w, &p, 0); else run(s, d, step, rr, w, &p, 0);
            v128_t *z = s; s = t; t = z;
        }
    }
    free(buf);
}
