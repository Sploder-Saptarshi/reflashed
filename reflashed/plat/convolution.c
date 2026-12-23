/* ConvolutionFilter's inner loop. AIR's (air_orig_ConvolutionCore) reads, checks and un-multiplies every
 * source pixel once per matrix cell; here each source row is unpacked to floats once and the four channels
 * are summed together, in the same order, so the rounding is the same. tools/air/irpatch.txt renames AIR's.
 */
#include <wasm_simd128.h>
#include <stdint.h>
#include <stddef.h>

typedef struct {
  int l, r, t, b;
} SRECT;

typedef struct {
  void *vt;
  int f4;
  int height[2], width[2], type[2];
} Canvas; /* type 2: premultiplied */

typedef struct {
  char base[40];
  int w, h;
  float *m;
  int f52;
  float divisor, bias;
  uint8_t preserveAlpha, clamp;
  int color;
} Filter;

_Static_assert(offsetof(Filter, color) == 68, "ConvolutionFilter");
extern const uint32_t unmultiplyTable[256];
_Bool air_orig_ConvolutionCore(const Filter *, Canvas *, const SRECT *, Canvas *, const SRECT *,
                               const SRECT *);
char *_Z15CalcStartOffsetP6CanvasRK5SRECTPi(Canvas *, const SRECT *, int *);
uint32_t _Z16PreMultiplyColorjj(uint32_t, uint32_t), _Z15UnMultiplyColorj(uint32_t);
void *malloc(unsigned long);
void free(void *);

static inline v128_t unpack(uint32_t p, int premul) {
  v128_t c = wasm_u32x4_extend_low_u16x8(wasm_u16x8_extend_low_u8x16(wasm_i32x4_make(p, 0, 0, 0)));
  uint32_t a = p >> 24;
  if (premul && p && a != 255) {
    if ((p & 255) > a || (p >> 8 & 255) > a || (p >> 16 & 255) > a) {
      return unpack(_Z15UnMultiplyColorj(p), 0);
    }
    uint32_t t = unmultiplyTable[a];
    c = wasm_u32x4_shr(
        wasm_i32x4_add(wasm_i32x4_mul(c, wasm_i32x4_make(t, t, t, 256)), wasm_i32x4_const_splat(127)), 8);
  }
  return wasm_f32x4_convert_i32x4(c);
}

static inline int in(int v, int n) {
  return v < 0 ? 0 : v < n ? v : n - 1;
}

_Bool _ZN17ConvolutionFilter17PerformCoreFilterEP6CanvasRK5SRECTS1_S4_S4_(const Filter *f, Canvas *src,
                                                                          const SRECT *sr, Canvas *dst,
                                                                          const SRECT *dr, const SRECT *sb) {
  int kw = f->w, kh = f->h, W = sb->r - sb->l, H = sb->b - sb->t, w = dr->r - dr->l, h = dr->b - dr->t, sp,
      dp, used = 0;
  if (kw < 1 || kh < 1 || kw > 64 || kh > 64 || w < 1 || h < 1 || W < 1 || H < 1 || w > 8192 || src == dst) {
    return air_orig_ConvolutionCore(f, src, sr, dst, dr, sb);
  }
  SRECT zero = {0, 0, 0, 0};
  const uint32_t *s = (const uint32_t *)_Z15CalcStartOffsetP6CanvasRK5SRECTPi(src, &zero, &sp);
  uint32_t *d = (uint32_t *)_Z15CalcStartOffsetP6CanvasRK5SRECTPi(dst, dr, &dp);
  if (!s || !d) {
    return 0;
  }
  sp >>= 2;
  dp >>= 2;
  int line = w + kw - 1, ps = src->type[0] == 2, pd = dst->type[0] == 2, x0 = kw / -2 + sr->l,
      y0 = kh / -2 + sr->t;

  typedef struct {
    int row, col;
    float k;
  } Cell;

  char *mem = malloc((unsigned long)line * kh * 16 + 16 + kw * kh * sizeof(Cell));
  if (!mem) {
    return air_orig_ConvolutionCore(f, src, sr, dst, dr, sb);
  }
  v128_t *rows = (v128_t *)(((uintptr_t)mem + 15) & ~15);
  Cell *cell = (Cell *)(rows + line * kh);
  for (int i = 0; i < kw * kh; i++) {
    if (f->m[i] != 0) {
      cell[used++] = (Cell){i / kw, i % kw, f->m[i]};
    }
  }
  v128_t div = wasm_f32x4_splat(f->divisor == 0 ? 1.0f : 1.0f / f->divisor),
         bias = wasm_f32x4_splat(f->bias + (float)-0x1.fef9dcp-2);
  int have = 0; /* source rows unpacked so far */
  for (int y = 0; y < h; y++, d += dp) {
    for (; have < y + kh; have++) {
      v128_t *o = rows + (have % kh) * line;
      int sy = y0 + have;
      if (!f->clamp && (sy < 0 || sy >= H)) {
        v128_t c = unpack(f->color, 0);
        for (int x = 0; x < line; x++) {
          o[x] = c;
        }
        continue;
      }
      const uint32_t *r = s + in(sy, H) * sp;
      for (int x = 0; x < line; x++) {
        int sx = x0 + x;
        o[x] = f->clamp            ? unpack(r[in(sx, W)], ps)
               : sx < 0 || sx >= W ? unpack(f->color, 0)
                                   : unpack(r[sx], ps);
      }
    }
    const v128_t *at[used + 1];
    v128_t k[used + 1];
    for (int i = 0; i < used; i++) {
      at[i] = rows + ((y + cell[i].row) % kh) * line + cell[i].col, k[i] = wasm_f32x4_splat(cell[i].k);
    }
    int ay = sr->t + y;
    const uint32_t *ar = f->clamp ? s + in(ay, H) * sp : ay < 0 || ay >= H ? 0 : s + ay * sp;
    for (int x = 0; x < w; x++) {
      v128_t sum = wasm_f32x4_const_splat(0);
      for (int i = 0; i < used; i++) {
        sum = wasm_f32x4_add(sum, wasm_f32x4_mul(k[i], at[i][x]));
      }
      v128_t v = wasm_i32x4_trunc_sat_f32x4(
          wasm_f32x4_nearest(wasm_f32x4_add(bias, wasm_f32x4_mul(div, sum))));
      v = wasm_i32x4_min(wasm_i32x4_max(v, wasm_i32x4_const_splat(0)), wasm_i32x4_const_splat(255));
      v = wasm_i16x8_narrow_i32x4(v, v);
      uint32_t p = wasm_i32x4_extract_lane(wasm_u8x16_narrow_i16x8(v, v), 0), a = p >> 24;
      p |= 0xff000000;
      if (pd) {
        if (f->preserveAlpha) {
          int ax = sr->l + x;
          a = (f->clamp ? ar[in(ax, W)] : ar && ax >= 0 && ax < W ? ar[ax] : (uint32_t)f->color) >> 24;
        }
        if (a != 255) {
          p = _Z16PreMultiplyColorjj(p, a);
        }
      }
      d[x] = p;
    }
  }
  free(mem);
  return 1;
}
