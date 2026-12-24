// The rasteriser's pixels: rows are composited with 16 bits a channel, and surfaces have 32-bit BGRA.
#pragma once
#include <stdint.h>
#include <wasm_simd128.h>

typedef struct {
  uint16_t blue, green, red, alpha;
} RGBI;

extern const uint32_t unmultiplyTable[256];  // 255 / alpha, in 256ths
uint32_t PreMultiplyColor(uint32_t color, uint32_t alpha);
uint32_t UnMultiplyColor(uint32_t color);
