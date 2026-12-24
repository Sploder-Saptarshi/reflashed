// ColorTransform on a row of premultiplied pixels: BitmapData.colorTransform, draw with a transform, and
// MovieClip alpha and tint on bitmaps. AIR's ARM code goes through 8-bit tables; Flash Player on Intel does
// rows of 16 pixels or more in single floats, four pixels at a time, dividing by alpha with rcpps, and only
// the last count % 4 pixels (or a short row) by table. Translucent pixels show the difference (up to 36
// levels), opaque ones by 1. Read from Flash Player 35's x86_64 code and the same in the Windows projector;
// tests/movies/adobe/src/colortransform compares them. native/retarget/ir-patches.txt renames AIR's.
#include "../../air-names.h"
#include "pixels.h"

enum { OPAQUE = 0, ALPHA_MULTIPLIER_ALONE = 3 };  // types

typedef struct {
  uint8_t red[256], green[256], blue[256], alpha[256], type;
  _Alignas(4) int16_t multipliers[4], offsets[4];  // blue, green, red, alpha
} RColorMap;

_Static_assert(__builtin_offsetof(RColorMap, multipliers) == 1028, "RColorMap");

enum { SHORT_ROW = 16 };

// The bits of what rcpps gives on Intel (12 bits) for alpha / 255 + 1.5318628e-5
static const uint32_t reciprocals[256] = {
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

// ---- With tables

static inline RGBI map_channels(const RColorMap *map, uint8_t red, uint8_t green, uint8_t blue) {
  return (RGBI){.red = map->red[red], .green = map->green[green], .blue = map->blue[blue]};
}

static void map_opaque(const RColorMap *map, RGBI *pixels, int count) {
  for (int i = 0; i < count; i++) {
    RGBI pixel = pixels[i];
    pixels[i] = map_channels(map, pixel.red, pixel.green, pixel.blue);
    pixels[i].alpha = map->alpha[(uint8_t)pixel.alpha];
  }
}

static void map_translucent(const RColorMap *map, RGBI *pixels, int count) {
  for (int i = 0; i < count; i++) {
    RGBI pixel = pixels[i];
    uint32_t alpha = map->alpha[(uint8_t)pixel.alpha];
    if (!alpha) {
      pixels[i] = (RGBI){0};
      continue;
    }
    if (pixel.alpha < 255) {
      uint32_t factor = unmultiplyTable[pixel.alpha];
      pixel.red = pixel.red * factor >> 8;
      pixel.green = pixel.green * factor >> 8;
      pixel.blue = pixel.blue * factor >> 8;
    }
    RGBI mapped = map_channels(map, pixel.red, pixel.green, pixel.blue);
    pixels[i] = (RGBI){
        .red = mapped.red * (alpha + 1) >> 8,
        .green = mapped.green * (alpha + 1) >> 8,
        .blue = mapped.blue * (alpha + 1) >> 8,
        .alpha = alpha,
    };
  }
}

// ---- With vectors

static void multiply_all(RGBI *pixels, int count, int16_t factor) {
  const v128_t factors = wasm_i16x8_splat(factor);
  for (; count >= 2; count -= 2, pixels += 2) {
    wasm_v128_store(pixels, wasm_u16x8_shr(wasm_i16x8_mul(wasm_v128_load(pixels), factors), 8));
  }
  if (count) {
    v128_t last = wasm_v128_load64_zero(pixels);
    wasm_v128_store64_lane(pixels, wasm_u16x8_shr(wasm_i16x8_mul(last, factors), 8), 0);
  }
}

// One x86 instruction each: the numbers are 0..65535 and never NaN, so the signed conversion and minps and
// maxps do

static inline v128_t to_floats(v128_t whole) {
  return wasm_f32x4_convert_i32x4(whole);
}

static inline v128_t clamp(v128_t values) {
  return wasm_f32x4_pmax(wasm_f32x4_const_splat(0), wasm_f32x4_pmin(wasm_f32x4_const_splat(255), values));
}

// Of 0..255: the low bits of 2^23 + floor(value)
static inline v128_t truncate(v128_t values) {
  return wasm_v128_and(wasm_f32x4_add(wasm_f32x4_floor(values), wasm_f32x4_const_splat(8388608.f)),
                       wasm_i32x4_const_splat(255));
}

typedef struct {
  v128_t multipliers, offsets;  // of one pixel's channels
} Transform;

static inline v128_t transform(v128_t values, v128_t multipliers, v128_t offsets) {
  return clamp(wasm_f32x4_add(wasm_f32x4_mul(values, multipliers), offsets));
}

// `alpha` is the new one, in 255ths and as a share of 1
static inline v128_t transform_pixel(v128_t channels, uint16_t old_alpha, const Transform *by, v128_t alpha,
                                     v128_t alpha_share) {
  v128_t reciprocal = wasm_v128_load32_splat(&reciprocals[old_alpha < 255 ? old_alpha : 255]);
  v128_t color = wasm_f32x4_mul(to_floats(channels), reciprocal);
  color = wasm_f32x4_mul(transform(color, by->multipliers, by->offsets), alpha_share);
  return truncate(wasm_i32x4_shuffle(color, alpha, 0, 1, 2, 4));
}

#define SPLAT_LANE(vector, lane) wasm_i32x4_shuffle(vector, vector, lane, lane, lane, lane)

static inline void transform_four(const Transform *by, v128_t alpha_multiplier, v128_t alpha_offset,
                                  RGBI *pixels) {
  const v128_t zero = wasm_i32x4_const_splat(0);
  v128_t first = wasm_v128_load(pixels), second = wasm_v128_load(pixels + 2);
  v128_t old_alphas = to_floats(wasm_u32x4_shr(wasm_i32x4_shuffle(first, second, 1, 3, 5, 7), 16));
  v128_t alphas = transform(old_alphas, alpha_multiplier, alpha_offset);
  alphas = wasm_v128_and(alphas, wasm_f32x4_ne(old_alphas, zero));
  if (!wasm_v128_any_true(alphas)) {
    wasm_v128_store(pixels, zero);
    wasm_v128_store(pixels + 2, zero);
    return;
  }
  v128_t shares = wasm_f32x4_mul(alphas, wasm_f32x4_const_splat(1 / 255.f));
#define TRANSFORM(index, channels) \
  transform_pixel(channels, pixels[index].alpha, by, SPLAT_LANE(alphas, index), SPLAT_LANE(shares, index))
  v128_t pixel_0 = TRANSFORM(0, wasm_u32x4_extend_low_u16x8(first));
  v128_t pixel_1 = TRANSFORM(1, wasm_u32x4_extend_high_u16x8(first));
  v128_t pixel_2 = TRANSFORM(2, wasm_u32x4_extend_low_u16x8(second));
  v128_t pixel_3 = TRANSFORM(3, wasm_u32x4_extend_high_u16x8(second));
#undef TRANSFORM
  wasm_v128_store(pixels, wasm_i16x8_narrow_i32x4(pixel_0, pixel_1));
  wasm_v128_store(pixels + 2, wasm_i16x8_narrow_i32x4(pixel_2, pixel_3));
}

void ApplyColorMap(const RColorMap *map, RGBI *pixels, int count) {
  if (count < 1) {
    return;
  }
  if (map->type == OPAQUE) {
    map_opaque(map, pixels, count);
    return;
  }
  if (map->type == ALPHA_MULTIPLIER_ALONE) {
    multiply_all(pixels, count, map->multipliers[3]);
    return;
  }
  if (count >= SHORT_ROW) {
    const Transform by = {
        .multipliers = wasm_f32x4_mul(to_floats(wasm_i32x4_load16x4(map->multipliers)),
                                      wasm_f32x4_const_splat(1 / 256.f)),
        .offsets = to_floats(wasm_i32x4_load16x4(map->offsets)),
    };
    const v128_t alpha_multiplier = SPLAT_LANE(by.multipliers, 3), alpha_offset = SPLAT_LANE(by.offsets, 3);
    for (; count >= 4; count -= 4, pixels += 4) {
      transform_four(&by, alpha_multiplier, alpha_offset, pixels);
    }
  }
  map_translucent(map, pixels, count);
}
