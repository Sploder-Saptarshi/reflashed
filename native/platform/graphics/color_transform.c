/* ColorTransform on a row of premultiplied pixels: BitmapData.colorTransform, draw with a transform, and
 * MovieClip / alpha and tint on bitmaps. AIR's ARM code goes through 8-bit tables; Flash Player on Intel does
 * rows of 16 pixels or more in single floats, four pixels at a time, dividing by alpha with rcpps, and only
 * the last n % 4 pixels (or a short row) by table. Translucent pixels show the difference (up to 36 levels),
 * opaque ones by 1. Read from Flash Player 35's x86_64 code and the same in the Windows projector;
 * tests/movies/adobe/src/colortransform compares them. native/retarget/ir-patches.txt renames AIR's. */
#include <wasm_simd128.h>
#include <stdint.h>
#include "../../air-names.h"

typedef struct {
  uint8_t r[256], g[256], b[256], a[256], type;
  _Alignas(4) int16_t mul[4], add[4];
} RColorMap; /* mul, add: B G R A */

_Static_assert(__builtin_offsetof(RColorMap, mul) == 1028, "RColorMap");

typedef struct {
  uint16_t b, g, r, a;
} RGBI;

extern const uint32_t unmultiplyTable[256];

/* what rcpps gives on Intel (12 bits) for a / 255 + 1.5318628e-5, a = 0..255 */
static const uint32_t rcp[256] = {
    0x477ef000, 0x437df800, 0x42fe7000, 0x42a9c000, 0x427eb000, 0x424bd000, 0x4229e000, 0x4211a000,
    0x41fed000, 0x41e28800, 0x41cbe000, 0x41b95800, 0x41a9e800, 0x419cd800, 0x4191a800, 0x4187f000,
    0x417ef000, 0x416fe800, 0x4162a000, 0x4156a800, 0x414bf800, 0x41423800, 0x41397000, 0x41315800,
    0x4129f800, 0x41232800, 0x411ce800, 0x41171000, 0x4111b000, 0x410ca800, 0x41080000, 0x41039800,
    0x40fef000, 0x40f74000, 0x40f00000, 0x40e91000, 0x40e2a000, 0x40dc8800, 0x40d6c000, 0x40d12800,
    0x40cbf800, 0x40c70000, 0x40c24800, 0x40bdb800, 0x40b97000, 0x40b55000, 0x40b16800, 0x40ad9000,
    0x40a9f800, 0x40a68800, 0x40a33000, 0x409ff800, 0x409ce800, 0x4099f800, 0x40972000, 0x40945800,
    0x4091b000, 0x408f2800, 0x408cb000, 0x408a4800, 0x40880000, 0x4085c000, 0x4083a000, 0x40818000,
    0x407ef000, 0x407b0800, 0x40774000, 0x40739000, 0x40700000, 0x406c8800, 0x40693000, 0x4065d000,
    0x4062a000, 0x405f8800, 0x405c8800, 0x40599800, 0x4056c000, 0x4053f800, 0x40514000, 0x404e8800,
    0x404bf800, 0x40497800, 0x40470000, 0x4044a000, 0x40424800, 0x40400000, 0x403dc800, 0x403b9000,
    0x40397000, 0x40375800, 0x40355000, 0x40335800, 0x40316800, 0x402f8000, 0x402da000, 0x402bc000,
    0x4029f800, 0x40283800, 0x40268800, 0x4024d800, 0x40233000, 0x40219800, 0x40200000, 0x401e6800,
    0x401ce800, 0x401b6800, 0x4019f800, 0x40188800, 0x40172000, 0x4015b800, 0x40146000, 0x40130000,
    0x4011b000, 0x40106800, 0x400f2800, 0x400de800, 0x400cb000, 0x400b8000, 0x400a5000, 0x40092000,
    0x40080000, 0x4006e000, 0x4005c000, 0x4004b000, 0x4003a000, 0x40029000, 0x40018800, 0x40008000,
    0x3ffef000, 0x3ffcf800, 0x3ffb0800, 0x3ff92000, 0x3ff74000, 0x3ff56800, 0x3ff39000, 0x3ff1c800,
    0x3ff00000, 0x3fee4000, 0x3fec8800, 0x3fead800, 0x3fe93000, 0x3fe78800, 0x3fe5e800, 0x3fe43000,
    0x3fe2a000, 0x3fe11000, 0x3fdf8800, 0x3fde0000, 0x3fdc8800, 0x3fdb0800, 0x3fd99800, 0x3fd82800,
    0x3fd6c000, 0x3fd55800, 0x3fd3f800, 0x3fd29800, 0x3fd14000, 0x3fcff000, 0x3fcea000, 0x3fcd4000,
    0x3fcbf800, 0x3fcab000, 0x3fc97800, 0x3fc83800, 0x3fc70000, 0x3fc5d000, 0x3fc4a000, 0x3fc37000,
    0x3fc24800, 0x3fc12800, 0x3fc00000, 0x3fbee800, 0x3fbdc800, 0x3fbcb000, 0x3fbba000, 0x3fba7800,
    0x3fb97000, 0x3fb86000, 0x3fb75800, 0x3fb65800, 0x3fb55000, 0x3fb45000, 0x3fb35800, 0x3fb26000,
    0x3fb16800, 0x3fb07000, 0x3faf8000, 0x3fae9000, 0x3fada000, 0x3facb800, 0x3fabd000, 0x3faae000,
    0x3fa9f800, 0x3fa91800, 0x3fa83800, 0x3fa76000, 0x3fa68800, 0x3fa5b000, 0x3fa4d800, 0x3fa40800,
    0x3fa33000, 0x3fa26800, 0x3fa19800, 0x3fa0d000, 0x3fa00000, 0x3f9f4000, 0x3f9e7800, 0x3f9da800,
    0x3f9ce800, 0x3f9c2800, 0x3f9b6800, 0x3f9ab000, 0x3f99f800, 0x3f993800, 0x3f988800, 0x3f97d000,
    0x3f972000, 0x3f966800, 0x3f95b800, 0x3f951000, 0x3f946000, 0x3f93b800, 0x3f930800, 0x3f925800,
    0x3f91b000, 0x3f911000, 0x3f906800, 0x3f8fc800, 0x3f8f2800, 0x3f8e8800, 0x3f8de800, 0x3f8d5000,
    0x3f8cb000, 0x3f8c1800, 0x3f8b8000, 0x3f8ae800, 0x3f8a5000, 0x3f89c000, 0x3f892800, 0x3f889000,
    0x3f880000, 0x3f877000, 0x3f86e000, 0x3f865000, 0x3f85c000, 0x3f853800, 0x3f84b000, 0x3f842800,
    0x3f83a000, 0x3f831800, 0x3f829000, 0x3f821000, 0x3f818800, 0x3f810800, 0x3f808000, 0x3f7ff000,
};
/* one x86 instruction each: the numbers are 0..65535 and never NaN, so the signed conversion and minps/maxps
 * do */
#define F(v) wasm_f32x4_convert_i32x4(v)

static inline v128_t clamp255(v128_t v) {
  return wasm_f32x4_pmax(wasm_f32x4_const_splat(0), wasm_f32x4_pmin(wasm_f32x4_const_splat(255), v));
}

/* 0 <= v <= 255 truncated: the low bits of 2^23 + floor(v) */
static inline v128_t whole(v128_t v) {
  return wasm_v128_and(wasm_f32x4_add(wasm_f32x4_floor(v), wasm_f32x4_const_splat(8388608.f)),
                       wasm_i32x4_const_splat(255));
}

void ApplyColorMap(const RColorMap *m, RGBI *p, int n) {
  if (n < 1) {
    return;
  }
  if (m->type == 0) { /* opaque */
    for (; n; n--, p++) {
      p->r = m->r[(uint8_t)p->r];
      p->g = m->g[(uint8_t)p->g];
      p->b = m->b[(uint8_t)p->b];
      p->a = m->a[(uint8_t)p->a];
    }
    return;
  }
  if (m->type == 3) { /* alpha multiplier alone */
    v128_t k = wasm_i16x8_splat(m->mul[3]);
    for (; n >= 2; n -= 2, p += 2) {
      wasm_v128_store(p, wasm_u16x8_shr(wasm_i16x8_mul(wasm_v128_load(p), k), 8));
    }
    if (n) {
      wasm_v128_store64_lane(p, wasm_u16x8_shr(wasm_i16x8_mul(wasm_v128_load64_zero(p), k), 8), 0);
    }
    return;
  }
  if (n >= 16) {
    v128_t mul = wasm_f32x4_mul(wasm_f32x4_convert_i32x4(wasm_i32x4_load16x4(m->mul)),
                                wasm_f32x4_const_splat(1 / 256.f));
    v128_t add = wasm_f32x4_convert_i32x4(wasm_i32x4_load16x4(m->add)), zero = wasm_i32x4_const_splat(0);
    float ka = wasm_f32x4_extract_lane(mul, 3), oa = wasm_f32x4_extract_lane(add, 3);
    for (; n >= 4; n -= 4, p += 4) {
      v128_t in[2] = {wasm_v128_load(p), wasm_v128_load(p + 2)};
      v128_t sa = F(wasm_u32x4_shr(wasm_i32x4_shuffle(in[0], in[1], 1, 3, 5, 7), 16));
      v128_t a = clamp255(wasm_f32x4_add(wasm_f32x4_mul(sa, wasm_f32x4_splat(ka)), wasm_f32x4_splat(oa)));
      a = wasm_v128_and(a, wasm_f32x4_ne(sa, zero));
      if (!wasm_v128_any_true(a)) {
        wasm_v128_store(p, zero);
        wasm_v128_store(p + 2, zero);
        continue;
      }
      v128_t q = wasm_f32x4_mul(a, wasm_f32x4_const_splat(1 / 255.f)), o[4];
#define PIX(i, half, lo)                                                                   \
  {                                                                                        \
    v128_t c = wasm_f32x4_mul(F(wasm_u32x4_extend_##lo##_u16x8(in[half])),                 \
                              wasm_v128_load32_splat(&rcp[p[i].a < 255 ? p[i].a : 255]));  \
    c = wasm_f32x4_mul(clamp255(wasm_f32x4_add(wasm_f32x4_mul(c, mul), add)),              \
                       wasm_i32x4_shuffle(q, q, i, i, i, i));                              \
    o[i] = whole(wasm_i32x4_shuffle(c, wasm_i32x4_shuffle(a, a, i, i, i, i), 0, 1, 2, 4)); \
  }
      PIX(0, 0, low)
      PIX(1, 0, high) PIX(2, 1, low) PIX(3, 1, high) wasm_v128_store(p, wasm_i16x8_narrow_i32x4(o[0], o[1]));
      wasm_v128_store(p + 2, wasm_i16x8_narrow_i32x4(o[2], o[3]));
    }
  }
  for (; n; n--, p++) {
    uint32_t a = m->a[(uint8_t)p->a], k = a + 1;
    if (!a) {
      *p = (RGBI){0};
      continue;
    }
    if (p->a >= 255) {
      p->r = m->r[(uint8_t)p->r] * k >> 8;
      p->g = m->g[(uint8_t)p->g] * k >> 8;
      p->b = m->b[(uint8_t)p->b] * k >> 8;
    } else {
      uint32_t u = unmultiplyTable[p->a];
      p->r = m->r[(uint8_t)(p->r * u >> 8)] * k >> 8;
      p->g = m->g[(uint8_t)(p->g * u >> 8)] * k >> 8;
      p->b = m->b[(uint8_t)(p->b * u >> 8)] * k >> 8;
    }
    p->a = a;
  }
}
