// Images, their data providers and colour spaces. The page decodes and encodes them.
#include "CoreGraphics.h"

// returns an image id, size in wh; 0 on failure
int host_image_decode(const void *bytes, int n, int *wh);
// premultiplied RGBA, then releases the id
void host_image_pixels(int img, void *rgba);
// malloc'ed PNG in *out, length returned
int host_png_encode(const void *rgba, int w, int h, void **out);

void *CGImageRetain(cgimage *i) {
  if (i) {
    i->rc++;
  }
  return i;
}

void CGImageRelease(cgimage *i) {
  if (i && --i->rc == 0) {
    if (i->ownsPx) {
      free(i->px);
    }
    [i->provider release];
    free(i);
  }
}

size_t CGImageGetWidth(cgimage *i) {
  return i ? i->w : 0;
}

size_t CGImageGetHeight(cgimage *i) {
  return i ? i->h : 0;
}

unsigned CGImageGetAlphaInfo(cgimage *i) {
  return i ? i->bitmapInfo & 31 : 0;
}

// providers wrap NSData
id CGDataProviderCreateWithCFData(id d) {
  return [d retain];
}

void CGDataProviderRelease(id p) {
  [p release];
}

cgimage *CGImageCreate(size_t w, size_t h, size_t bpc, size_t bpp, size_t stride, void *cs, unsigned info,
                       id provider, const CGFloat *decode, BOOL interp, int intent) {
  (void)cs;
  (void)decode;
  (void)interp;
  (void)intent;
  cgimage *i = calloc(1, sizeof *i);
  i->rc = 1;
  i->w = (int)w;
  i->h = (int)h;
  i->bpc = (int)bpc;
  i->bpp = (int)bpp;
  i->stride = (int)stride;
  i->bitmapInfo = info;
  i->provider = [provider retain];
  i->px = (unsigned char *)[provider bytes];
  return i;
}

void *fw_cgimage_decode(const void *b, unsigned n) {
  int wh[2];
  int id_ = host_image_decode(b, (int)n, wh);
  if (!id_) {
    return 0;
  }
  cgimage *i = calloc(1, sizeof *i);
  i->rc = 1;
  i->w = wh[0];
  i->h = wh[1];
  i->bpc = 8;
  i->bpp = 32;
  i->stride = wh[0] * 4;
  i->bitmapInfo = 1;  // kCGImageAlphaPremultipliedLast, RGBA bytes
  i->px = malloc((size_t)wh[0] * wh[1] * 4);
  i->ownsPx = 1;
  host_image_pixels(id_, i->px);
  return i;
}

id fw_cgimage_png(cgimage *i) {
  if (!i) {
    return nil;
  }
  void *out = 0;
  int n = host_png_encode(i->px, i->w, i->h, &out);
  return n > 0 ? [NSData dataWithBytesNoCopy:out length:n freeWhenDone:YES] : nil;
}

static char rgbspace[4];

void *CGColorSpaceCreateDeviceRGB(void) {
  return rgbspace;
}

void CGColorSpaceRelease(void *c) {
  (void)c;
}
