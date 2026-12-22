/* The YUV to RGB conversion of video drawn by the software rasteriser, as desktop Flash Player's. AIR for iOS converts
 * with lookup tables; desktop Flash uses SIMD with the seven integer coefficients its ColorConverter_t still carries
 * here (offset 3072: luma offset, Y*128, RV, BU, GV, GU *64, 128), and the tables only for a picture's last column, drawn
 * straight from the decoder (whole pictures, of streams, have none).
 * The two differ by up to 2/255.
 * Full-range luma is multiplied by 129/128 on the desktop, not 1. */
#include <stdint.h>
typedef struct { uint32_t y[256], v[256], u[256]; int32_t k[7]; int32_t space; uint8_t full; } conv;   /* ColorConverter_t */
typedef struct { int32_t id, w, h, flipped, rowbytes; uint8_t *bits; } image;                           /* SMImage_t */

static inline int clamp(int v) { v >>= 7; return v < 0 ? 0 : v > 255 ? 255 : v; }

/* n pixels from column x of the rows Y, U and V */
static void simd_run(const conv *c, const uint8_t *restrict Y, const uint8_t *restrict U, const uint8_t *restrict V, uint32_t *restrict out, int x, int n) {
    const int off = c->k[0], ky = c->k[1] + c->full, rv = c->k[2] * 2, bu = c->k[3] * 2, gv = c->k[4] * 2, gu = c->k[5] * 2;
    for (int i = 0; i < n; i++) {
        int s = x + i, l = (Y[s] - off) * ky, u = U[s >> 1] - 128, v = V[s >> 1] - 128;
        out[i] = 0xff000000u | clamp(l + rv * v) << 16 | clamp(l - gu * u - gv * v) << 8 | clamp(l + bu * u);
    }
}

/* AIR's own conversion: three ten-bit sums in a word, clamped one by one */
static uint32_t table_pixel(const conv *c, int y, int u, int v) {
    uint32_t s = c->y[y] + c->v[v] + c->u[u] - 0x80200800u;
    if (s & 0x40100400u) {
        if (s & 0x400) s = s & 0x800 ? (s & ~0x3ffu) + 0x400 : s | 0x3ff;
        if (s & 0x100000) s = s & 0x200000 ? (s & 0xfff003ffu) + 0x100000 : s | 0xffc00;
        if (s & 0x40000000) s = s >> 31 ? (s & 0xc00fffffu) + 0x40000000 : (s & 0xfffff) | 0x3ff00000;
    }
    return 0xff000000u | (s >> 6 & 0xff0000) | (s >> 4 & 0xff00) | (s >> 2 & 0xff);
}

static void row(const conv *c, int w, const uint8_t *Y, const uint8_t *U, const uint8_t *V, uint32_t *out, int x, int n) {
    int m = x + n >= w && x < w ? w - 1 - x : n;
    simd_run(c, Y, U, V, out, x, m);
    for (; m < n; m++) out[m] = table_pixel(c, Y[x + m], U[(x + m) >> 1], V[(x + m) >> 1]);
}

void _Z22ConvertYUV12ToRGBASpanP16ColorConverter_tiiiiPKhS2_S2_Pjill(const conv *c, int w, int h, int ys, int uvs,
        const uint8_t *Y, const uint8_t *U, const uint8_t *V, uint32_t *out, int n, int x, int y) {
    y >>= 16;
    row(c, w, Y + y * ys, U + y / 2 * uvs, V + y / 2 * uvs, out, x >> 16, n);
}

void _Z18ConvertYUV12ToBGRAP16ColorConverter_tiiiiPKhS2_S2_P9SMImage_tl(const conv *c, int w, int h, int ys, int uvs,
        const uint8_t *Y, const uint8_t *U, const uint8_t *V, const image *m, int unused) {
    for (int y = 0; y < h; y++)
        simd_run(c, Y + y * ys, U + y / 2 * uvs, V + y / 2 * uvs, (uint32_t *)(m->bits + (m->flipped ? h - 1 - y : y) * m->rowbytes), 0, w);
}
