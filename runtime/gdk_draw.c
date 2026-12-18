/* GDK drawing shims: one software framebuffer; gdk_draw_image / pixbuf / rectangle blit into it. */
#include <stdlib.h>
#include <string.h>
#include "rt.h"
#define ARG(n) LD32(esp + 4 + 4 * (n))
#define RV(v) do { eax = (u32)(unsigned long)(v); } while (0)
__attribute__((import_module("env"), import_name("host_present"))) void host_present(const unsigned *fb, int w, int h);
#define FBW 1024
#define FBH 768
static unsigned fb[FBW * FBH]; static int dirty, curw = 320, curh = 240;
void rt_fb_size(int w, int h) { if (w > 0 && w <= FBW) curw = w; if (h > 0 && h <= FBH) curh = h; }
void rt_present(void) { if (dirty) { host_present(fb, curw, curh); dirty = 0; } }
/* GdkImage: GObject(12) type@12 visual@16 byte_order@20 width@24 height@28 depth@32(u16) bpp@34 bpl@36 bits_per_pixel@38 mem@40 */
void imp_gdk_image_new(void) {
  int w = ARG(2), h = ARG(3); u8 *o = calloc(1, 96); u32 mem = (u32)(unsigned long)calloc(1, (size_t)w * h * 4 + 16);
  u32 a = (u32)(unsigned long)o; ST32(a + 4, 1); ST32(a + 12, ARG(0)); ST32(a + 16, ARG(1)); ST32(a + 24, w); ST32(a + 28, h);
  *(u16 *)(o + 32) = 24; *(u16 *)(o + 34) = 4; *(u16 *)(o + 36) = w * 4; *(u16 *)(o + 38) = 32; ST32(a + 40, mem); RV(a);
}
static void blit(const u32 *src, int sstride, int sx, int sy, int dx, int dy, int w, int h, int alpha) {
  for (int y = 0; y < h; y++) { int Y = dy + y; if (Y < 0 || Y >= FBH) continue;
    for (int x = 0; x < w; x++) { int X = dx + x; if (X < 0 || X >= FBW) continue; u32 p = src[(size_t)(sy + y) * sstride + sx + x];
      if (alpha) { u32 a = p >> 24; if (!a) continue; if (a != 255) { u32 d = fb[Y * FBW + X]; u32 r = ((p & 255) * a + (d & 255) * (255 - a)) / 255, g = (((p >> 8) & 255) * a + ((d >> 8) & 255) * (255 - a)) / 255, b = (((p >> 16) & 255) * a + ((d >> 16) & 255) * (255 - a)) / 255; p = r | g << 8 | b << 16; } }
      fb[Y * FBW + X] = p & 0xffffff | 0xff000000; } }
  dirty = 1;
}
void imp_gdk_draw_image(void) {
  u32 im = ARG(2); int xs = ARG(3), ys = ARG(4), xd = ARG(5), yd = ARG(6), w = ARG(7), h = ARG(8);
  int iw = LD32(im + 24); blit((const u32 *)(unsigned long)LD32(im + 40), iw, xs, ys, xd, yd, w, h, 0);
}
/* pixbuf: opaque struct {w,h,rowstride,alpha,pixels} -- plugin only uses accessors */
typedef struct { int w, h, rs, alpha; u8 *px; int ref; } PB;
void imp_gdk_pixbuf_new(void) { int a = ARG(1), w = ARG(3), h = ARG(4); PB *p = calloc(1, sizeof *p); p->w = w; p->h = h; p->alpha = a; p->rs = (w * (a ? 4 : 3) + 3) & ~3; p->px = calloc(1, (size_t)p->rs * h + 16); p->ref = 1; RV(p); }
void imp_gdk_pixbuf_get_width(void) { RV(((PB *)(unsigned long)ARG(0))->w); }
void imp_gdk_pixbuf_get_height(void) { RV(((PB *)(unsigned long)ARG(0))->h); }
void imp_gdk_pixbuf_get_rowstride(void) { RV(((PB *)(unsigned long)ARG(0))->rs); }
void imp_gdk_pixbuf_get_pixels(void) { RV(((PB *)(unsigned long)ARG(0))->px); }
void imp_gdk_pixbuf_fill(void) { PB *p = (PB *)(unsigned long)ARG(0); u32 v = ARG(1); for (int y = 0; y < p->h; y++) for (int x = 0; x < p->w; x++) { u8 *q = p->px + y * p->rs + x * (p->alpha ? 4 : 3); q[0] = v >> 24; q[1] = v >> 16; q[2] = v >> 8; if (p->alpha) q[3] = v; } }
void imp_gdk_pixbuf_unref(void) { PB *p = (PB *)(unsigned long)ARG(0); if (p && --p->ref <= 0) { free(p->px); free(p); } }
void imp_gdk_draw_pixbuf(void) {
  PB *p = (PB *)(unsigned long)ARG(2); int sx = ARG(3), sy = ARG(4), dx = ARG(5), dy = ARG(6), w = ARG(7), h = ARG(8);
  if (!p) return; if (w < 0) w = p->w; if (h < 0) h = p->h;
  u32 *tmp = malloc((size_t)p->w * p->h * 4);
  for (int y = 0; y < p->h; y++) for (int x = 0; x < p->w; x++) { u8 *q = p->px + y * p->rs + x * (p->alpha ? 4 : 3); tmp[y * p->w + x] = q[0] | q[1] << 8 | q[2] << 16 | (p->alpha ? (u32)q[3] : 255u) << 24; }
  blit(tmp, p->w, sx, sy, dx, dy, w, h, 1); free(tmp);
}
/* gc: {fg} */
void imp_gdk_gc_new(void) { RV(calloc(1, 64)); }
void imp_gdk_gc_unref(void) { free((void *)(unsigned long)ARG(0)); }
void imp_gdk_gc_set_rgb_fg_color(void) { u32 gc = ARG(0), c = ARG(1); if (!c) return; u32 r = *(u16 *)(unsigned long)(c + 4) >> 8, g = *(u16 *)(unsigned long)(c + 6) >> 8, b = *(u16 *)(unsigned long)(c + 8) >> 8; ST32(gc, r | g << 8 | b << 16); }
void imp_gdk_gc_set_foreground(void) { u32 gc = ARG(0), c = ARG(1); if (!c) return; u32 px = LD32(c); ST32(gc, (px >> 16 & 255) | (px & 0xff00) | (px & 255) << 16); }
void imp_gdk_gc_set_background(void) {}
void imp_gdk_draw_rectangle(void) {
  u32 gc = ARG(1); int fill = ARG(2), x = ARG(3), y = ARG(4), w = ARG(5), h = ARG(6); u32 c = gc ? LD32(gc) : 0;
  for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { int X = x + i, Y = y + j; if (X < 0 || Y < 0 || X >= FBW || Y >= FBH) continue; if (fill || j == 0 || i == 0 || j == h - 1 || i == w - 1) fb[Y * FBW + X] = c | 0xff000000; }
  dirty = 1;
}
void imp_gdk_drawable_get_size(void) { if (ARG(1)) ST32(ARG(1), curw); if (ARG(2)) ST32(ARG(2), curh); }
void imp_gdk_drawable_get_depth(void) { RV(24); }
void imp_gdk_flush(void) { rt_present(); }
