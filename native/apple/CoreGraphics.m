// CoreGraphics: affine transforms and rects, CGImage (RGBA memory), data providers, color spaces, and a
// software CGBitmapContext (fill, image draw through the CTM, line segments, clip rect, glyphs through the
// host).
#include "fw.h"

// returns an image id, size in wh; 0 on failure
int host_image_decode(const void *bytes, int n, int *wh);
// premultiplied RGBA, then releases the id
void host_image_pixels(int img, void *rgba);
// malloc'ed PNG in *out, length returned
int host_png_encode(const void *rgba, int w, int h, void **out);
void host_glyphs(const char *font, float size, const unsigned short *glyphs, const float *xy, int n,
                 const float *ctm, float r, float g, float b, float a, void *rgba, int w, int h, int stride);
float sqrtf(float);
float sinf(float);
float cosf(float);

static float fsin(float a) {
  return (float)__builtin_sin(a);
}

static float fcos(float a) {
  return (float)__builtin_cos(a);
}

// ---- geometry
const CGPoint CGPointZero = {0, 0};
const CGRect CGRectZero = {{0, 0}, {0, 0}};
const CGAffineTransform CGAffineTransformIdentity = {1, 0, 0, 1, 0, 0};

CGAffineTransform CGAffineTransformMake(CGFloat a, CGFloat b, CGFloat c, CGFloat d, CGFloat tx, CGFloat ty) {
  CGAffineTransform t = {a, b, c, d, tx, ty};
  return t;
}

CGAffineTransform CGAffineTransformMakeTranslation(CGFloat x, CGFloat y) {
  return CGAffineTransformMake(1, 0, 0, 1, x, y);
}

CGAffineTransform CGAffineTransformMakeScale(CGFloat x, CGFloat y) {
  return CGAffineTransformMake(x, 0, 0, y, 0, 0);
}

CGAffineTransform CGAffineTransformMakeRotation(CGFloat r) {
  CGFloat c = fcos(r), s = fsin(r);
  return CGAffineTransformMake(c, s, -s, c, 0, 0);
}

CGAffineTransform CGAffineTransformConcat(CGAffineTransform t1, CGAffineTransform t2) {
  return CGAffineTransformMake(t1.a * t2.a + t1.b * t2.c, t1.a * t2.b + t1.b * t2.d,
                               t1.c * t2.a + t1.d * t2.c, t1.c * t2.b + t1.d * t2.d,
                               t1.tx * t2.a + t1.ty * t2.c + t2.tx, t1.tx * t2.b + t1.ty * t2.d + t2.ty);
}

CGAffineTransform CGAffineTransformTranslate(CGAffineTransform t, CGFloat x, CGFloat y) {
  return CGAffineTransformConcat(CGAffineTransformMakeTranslation(x, y), t);
}

CGAffineTransform CGAffineTransformScale(CGAffineTransform t, CGFloat x, CGFloat y) {
  return CGAffineTransformConcat(CGAffineTransformMakeScale(x, y), t);
}

CGAffineTransform CGAffineTransformRotate(CGAffineTransform t, CGFloat r) {
  return CGAffineTransformConcat(CGAffineTransformMakeRotation(r), t);
}

CGAffineTransform CGAffineTransformInvert(CGAffineTransform t) {
  CGFloat det = t.a * t.d - t.b * t.c;
  if (det == 0) {
    return t;
  }
  return CGAffineTransformMake(t.d / det, -t.b / det, -t.c / det, t.a / det, (t.c * t.ty - t.d * t.tx) / det,
                               (t.b * t.tx - t.a * t.ty) / det);
}

BOOL CGAffineTransformEqualToTransform(CGAffineTransform a, CGAffineTransform b) {
  return a.a == b.a && a.b == b.b && a.c == b.c && a.d == b.d && a.tx == b.tx && a.ty == b.ty;
}

BOOL CGAffineTransformIsIdentity(CGAffineTransform t) {
  return CGAffineTransformEqualToTransform(t, CGAffineTransformIdentity);
}

CGPoint CGPointApplyAffineTransform(CGPoint p, CGAffineTransform t) {
  CGPoint r = {t.a * p.x + t.c * p.y + t.tx, t.b * p.x + t.d * p.y + t.ty};
  return r;
}

CGRect CGRectApplyAffineTransform(CGRect r, CGAffineTransform t) {
  CGPoint p[4] = {{r.origin.x, r.origin.y},
                  {r.origin.x + r.size.width, r.origin.y},
                  {r.origin.x, r.origin.y + r.size.height},
                  {r.origin.x + r.size.width, r.origin.y + r.size.height}};
  CGFloat x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
  for (int i = 0; i < 4; i++) {
    CGPoint q = CGPointApplyAffineTransform(p[i], t);
    if (q.x < x0) {
      x0 = q.x;
    }
    if (q.y < y0) {
      y0 = q.y;
    }
    if (q.x > x1) {
      x1 = q.x;
    }
    if (q.y > y1) {
      y1 = q.y;
    }
  }
  CGRect o = {{x0, y0}, {x1 - x0, y1 - y0}};
  return o;
}

CGFloat CGRectGetMinX(CGRect r) {
  return r.size.width < 0 ? r.origin.x + r.size.width : r.origin.x;
}

CGFloat CGRectGetMinY(CGRect r) {
  return r.size.height < 0 ? r.origin.y + r.size.height : r.origin.y;
}

CGFloat CGRectGetMaxX(CGRect r) {
  return r.size.width < 0 ? r.origin.x : r.origin.x + r.size.width;
}

CGFloat CGRectGetMaxY(CGRect r) {
  return r.size.height < 0 ? r.origin.y : r.origin.y + r.size.height;
}

CGFloat CGRectGetMidX(CGRect r) {
  return r.origin.x + r.size.width / 2;
}

CGFloat CGRectGetMidY(CGRect r) {
  return r.origin.y + r.size.height / 2;
}

CGFloat CGRectGetWidth(CGRect r) {
  return r.size.width < 0 ? -r.size.width : r.size.width;
}

CGFloat CGRectGetHeight(CGRect r) {
  return r.size.height < 0 ? -r.size.height : r.size.height;
}

BOOL CGRectContainsPoint(CGRect r, CGPoint p) {
  return p.x >= CGRectGetMinX(r) && p.x < CGRectGetMaxX(r) && p.y >= CGRectGetMinY(r) &&
         p.y < CGRectGetMaxY(r);
}

BOOL CGRectIntersectsRect(CGRect a, CGRect b) {
  return CGRectGetMinX(a) < CGRectGetMaxX(b) && CGRectGetMinX(b) < CGRectGetMaxX(a) &&
         CGRectGetMinY(a) < CGRectGetMaxY(b) && CGRectGetMinY(b) < CGRectGetMaxY(a);
}

BOOL CGRectEqualToRect(CGRect a, CGRect b) {
  return !memcmp(&a, &b, sizeof a);
}

BOOL CGRectIsEmpty(CGRect r) {
  return r.size.width == 0 || r.size.height == 0;
}

CGRect CGRectMake(CGFloat x, CGFloat y, CGFloat w, CGFloat h) {
  CGRect r = {{x, y}, {w, h}};
  return r;
}

// ---- CGImage: 32-bit pixels in memory with a ref count
typedef struct cgimage {
  int rc;
  int w, h, bpc, bpp, stride;
  unsigned bitmapInfo;
  unsigned char *px;
  id provider;
  int ownsPx;
} cgimage;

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

size_t CGImageGetBytesPerRow(cgimage *i) {
  return i ? i->stride : 0;
}

size_t CGImageGetBitsPerComponent(cgimage *i) {
  return i ? i->bpc : 0;
}

size_t CGImageGetBitsPerPixel(cgimage *i) {
  return i ? i->bpp : 0;
}

unsigned CGImageGetAlphaInfo(cgimage *i) {
  return i ? i->bitmapInfo & 31 : 0;
}

unsigned CGImageGetBitmapInfo(cgimage *i) {
  return i ? i->bitmapInfo : 0;
}

// providers wrap NSData
id CGDataProviderCreateWithCFData(id d) {
  return [d retain];
}

id CGDataProviderCreateWithData(void *info, const void *b, size_t n,
                                void (*rel)(void *, const void *, size_t)) {
  (void)info;
  (void)rel;
  return [[NSData alloc] initWithBytes:b length:n];
}

void CGDataProviderRelease(id p) {
  [p release];
}

id CGDataProviderCopyData(id p) {
  return [p retain];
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

cgimage *CGImageCreateWithPNGDataProvider(id p, const CGFloat *d, BOOL i, int r) {
  (void)d;
  (void)i;
  (void)r;
  return fw_cgimage_decode([p bytes], [p length]);
}

cgimage *CGImageCreateWithJPEGDataProvider(id p, const CGFloat *d, BOOL i, int r) {
  (void)d;
  (void)i;
  (void)r;
  return fw_cgimage_decode([p bytes], [p length]);
}

static char rgbspace[4];

void *CGColorSpaceCreateDeviceRGB(void) {
  return rgbspace;
}

void *CGColorSpaceCreateDeviceGray(void) {
  return rgbspace + 1;
}

void CGColorSpaceRelease(void *c) {
  (void)c;
}

void *CGColorSpaceRetain(void *c) {
  return c;
}

// ---- bitmap contexts: RGBA8 premultiplied, y-up like Quartz
typedef struct {
  CGAffineTransform ctm;
  CGRect clip;
  float fill[4], stroke[4];
  float fontSize, charSpacing;
  id font;
  CGAffineTransform textMatrix;
  CGPoint textPos;
  int textMode;
} gstate;

typedef struct cgctx {
  int rc;
  unsigned char *px;
  int w, h, stride, owns;
  unsigned info;
  gstate g, stack[16];
  int sp;
  float lineWidth;
} cgctx;

cgctx *CGBitmapContextCreate(void *data, size_t w, size_t h, size_t bpc, size_t stride, void *cs,
                             unsigned info) {
  (void)bpc;
  (void)cs;
  cgctx *c = calloc(1, sizeof *c);
  c->rc = 1;
  c->w = (int)w;
  c->h = (int)h;
  c->stride = stride ? (int)stride : (int)w * 4;
  c->info = info;
  if (data) {
    c->px = data;
  } else {
    c->px = calloc((size_t)c->stride, h);
    c->owns = 1;
  }
  c->g.ctm = CGAffineTransformIdentity;
  c->g.textMatrix = CGAffineTransformIdentity;
  c->g.clip = CGRectMake(0, 0, w, h);
  c->g.fill[3] = 1;
  c->g.stroke[3] = 1;
  c->lineWidth = 1;
  c->g.fontSize = 12;
  return c;
}

void CGContextRelease(cgctx *c) {
  if (c && --c->rc == 0) {
    if (c->owns) {
      free(c->px);
    }
    [c->g.font release];
    free(c);
  }
}

cgctx *CGContextRetain(cgctx *c) {
  if (c) {
    c->rc++;
  }
  return c;
}

void *CGBitmapContextGetData(cgctx *c) {
  return c->px;
}

size_t CGBitmapContextGetWidth(cgctx *c) {
  return c->w;
}

size_t CGBitmapContextGetHeight(cgctx *c) {
  return c->h;
}

size_t CGBitmapContextGetBytesPerRow(cgctx *c) {
  return c->stride;
}

void CGContextSaveGState(cgctx *c) {
  if (c->sp < 16) {
    c->stack[c->sp++] = c->g;
    [c->g.font retain];
  }
}

void CGContextRestoreGState(cgctx *c) {
  if (c->sp > 0) {
    [c->g.font release];
    c->g = c->stack[--c->sp];
  }
}

void CGContextConcatCTM(cgctx *c, CGAffineTransform t) {
  c->g.ctm = CGAffineTransformConcat(t, c->g.ctm);
}

void CGContextTranslateCTM(cgctx *c, CGFloat x, CGFloat y) {
  c->g.ctm = CGAffineTransformTranslate(c->g.ctm, x, y);
}

void CGContextScaleCTM(cgctx *c, CGFloat x, CGFloat y) {
  c->g.ctm = CGAffineTransformScale(c->g.ctm, x, y);
}

void CGContextRotateCTM(cgctx *c, CGFloat r) {
  c->g.ctm = CGAffineTransformRotate(c->g.ctm, r);
}

CGAffineTransform CGContextGetCTM(cgctx *c) {
  return c->g.ctm;
}

void CGContextClipToRect(cgctx *c, CGRect r) {
  CGRect d = CGRectApplyAffineTransform(r, c->g.ctm);
  CGFloat x0 = d.origin.x > c->g.clip.origin.x ? d.origin.x : c->g.clip.origin.x,
          y0 = d.origin.y > c->g.clip.origin.y ? d.origin.y : c->g.clip.origin.y;
  CGFloat x1 = CGRectGetMaxX(d) < CGRectGetMaxX(c->g.clip) ? CGRectGetMaxX(d) : CGRectGetMaxX(c->g.clip),
          y1 = CGRectGetMaxY(d) < CGRectGetMaxY(c->g.clip) ? CGRectGetMaxY(d) : CGRectGetMaxY(c->g.clip);
  c->g.clip = CGRectMake(x0, y0, x1 > x0 ? x1 - x0 : 0, y1 > y0 ? y1 - y0 : 0);
}

void CGContextSetRGBFillColor(cgctx *c, CGFloat r, CGFloat g, CGFloat b, CGFloat a) {
  c->g.fill[0] = r;
  c->g.fill[1] = g;
  c->g.fill[2] = b;
  c->g.fill[3] = a;
}

void CGContextSetRGBStrokeColor(cgctx *c, CGFloat r, CGFloat g, CGFloat b, CGFloat a) {
  c->g.stroke[0] = r;
  c->g.stroke[1] = g;
  c->g.stroke[2] = b;
  c->g.stroke[3] = a;
}

void CGContextSetFillColorWithColor(cgctx *c, const float *col) {
  if (col) {
    memcpy(c->g.fill, col, 16);
  }
}

void CGContextSetStrokeColorWithColor(cgctx *c, const float *col) {
  if (col) {
    memcpy(c->g.stroke, col, 16);
  }
}

void CGContextSetLineWidth(cgctx *c, CGFloat w) {
  c->lineWidth = w;
}

void CGContextSetShouldAntialias(cgctx *c, BOOL b) {
  (void)c;
  (void)b;
}

void CGContextSetAllowsAntialiasing(cgctx *c, BOOL b) {
  (void)c;
  (void)b;
}

void CGContextSetShouldSmoothFonts(cgctx *c, BOOL b) {
  (void)c;
  (void)b;
}

void CGContextSetInterpolationQuality(cgctx *c, int q) {
  (void)c;
  (void)q;
}

void CGContextSetBlendMode(cgctx *c, int m) {
  (void)c;
  (void)m;
}

void CGContextFlush(cgctx *c) {
  (void)c;
}

// device pixel (x, y in Quartz space, y up) -> byte pointer, NULL if clipped
static unsigned char *pix(cgctx *c, int x, int y) {
  if (x < c->g.clip.origin.x || y < c->g.clip.origin.y || x >= CGRectGetMaxX(c->g.clip) ||
      y >= CGRectGetMaxY(c->g.clip)) {
    return 0;
  }
  if (x < 0 || y < 0 || x >= c->w || y >= c->h) {
    return 0;
  }
  return c->px + (size_t)(c->h - 1 - y) * c->stride + x * 4;
}

static void blend(unsigned char *p, const float *col) {  // source-over, premultiplied
  float a = col[3];
  if (a <= 0) {
    return;
  }
  for (int k = 0; k < 3; k++) {
    p[k] = (unsigned char)(col[k] * a * 255 + p[k] * (1 - a) + 0.5f);
  }
  p[3] = (unsigned char)(a * 255 + p[3] * (1 - a) + 0.5f);
}

void CGContextFillRect(cgctx *c, CGRect r) {
  CGRect d = CGRectApplyAffineTransform(r, c->g.ctm);
  int x0 = (int)(d.origin.x + 0.5f), y0 = (int)(d.origin.y + 0.5f), x1 = (int)(CGRectGetMaxX(d) + 0.5f),
      y1 = (int)(CGRectGetMaxY(d) + 0.5f);
  for (int y = y0; y < y1; y++) {
    for (int x = x0; x < x1; x++) {
      unsigned char *p = pix(c, x, y);
      if (p) {
        blend(p, c->g.fill);
      }
    }
  }
}

void CGContextClearRect(cgctx *c, CGRect r) {
  CGRect d = CGRectApplyAffineTransform(r, c->g.ctm);
  for (int y = (int)d.origin.y; y < (int)CGRectGetMaxY(d); y++) {
    for (int x = (int)d.origin.x; x < (int)CGRectGetMaxX(d); x++) {
      unsigned char *p = pix(c, x, y);
      if (p) {
        memset(p, 0, 4);
      }
    }
  }
}

void CGContextStrokeLineSegments(cgctx *c, const CGPoint *pts, size_t n) {
  for (size_t i = 0; i + 1 < n; i += 2) {
    CGPoint a = CGPointApplyAffineTransform(pts[i], c->g.ctm),
            b = CGPointApplyAffineTransform(pts[i + 1], c->g.ctm);
    float dx = b.x - a.x, dy = b.y - a.y, len = sqrtf(dx * dx + dy * dy);
    int steps = (int)len + 1;
    for (int s = 0; s <= steps; s++) {
      float t = (float)s / steps;
      unsigned char *p = pix(c, (int)(a.x + dx * t), (int)(a.y + dy * t));
      if (p) {
        blend(p, c->g.stroke);
      }
    }
  }
}

static CGPoint pathPts[256];
static int npath;

void CGContextBeginPath(cgctx *c) {
  (void)c;
  npath = 0;
}

void CGContextMoveToPoint(cgctx *c, CGFloat x, CGFloat y) {
  (void)c;
  if (npath < 256) {
    pathPts[npath++] = (CGPoint){x, y};
  }
}

void CGContextAddLineToPoint(cgctx *c, CGFloat x, CGFloat y) {
  (void)c;
  if (npath < 256) {
    pathPts[npath++] = (CGPoint){x, y};
  }
}

void CGContextAddRect(cgctx *c, CGRect r) {
  CGContextMoveToPoint(c, r.origin.x, r.origin.y);
  CGContextAddLineToPoint(c, CGRectGetMaxX(r), r.origin.y);
  CGContextAddLineToPoint(c, CGRectGetMaxX(r), CGRectGetMaxY(r));
  CGContextAddLineToPoint(c, r.origin.x, CGRectGetMaxY(r));
  CGContextAddLineToPoint(c, r.origin.x, r.origin.y);
}

void CGContextClosePath(cgctx *c) {
  if (npath) {
    CGContextAddLineToPoint(c, pathPts[0].x, pathPts[0].y);
  }
}

void CGContextDrawPath(cgctx *c, int mode) {
  // fill (even-odd scanline over the transformed polygon) for fill modes, outline for stroke modes
  if (npath < 2) {
    return;
  }
  CGPoint d[256];
  for (int i = 0; i < npath; i++) {
    d[i] = CGPointApplyAffineTransform(pathPts[i], c->g.ctm);
  }
  if (mode == 0 || mode == 1 || mode == 3 || mode == 4) {
    float y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < npath; i++) {
      if (d[i].y < y0) {
        y0 = d[i].y;
      }
      if (d[i].y > y1) {
        y1 = d[i].y;
      }
    }
    for (int y = (int)y0; y <= (int)y1; y++) {
      float xs[64];
      int nx = 0;
      float sy = y + 0.5f;
      for (int i = 0; i < npath; i++) {
        CGPoint a = d[i], b = d[(i + 1) % npath];
        if ((a.y <= sy) != (b.y <= sy) && nx < 64) {
          xs[nx++] = a.x + (sy - a.y) / (b.y - a.y) * (b.x - a.x);
        }
      }
      for (int i = 1; i < nx; i++) {
        float v = xs[i];
        int j = i;
        while (j > 0 && xs[j - 1] > v) {
          xs[j] = xs[j - 1];
          j--;
        }
        xs[j] = v;
      }
      for (int i = 0; i + 1 < nx; i += 2) {
        for (int x = (int)(xs[i] + 0.5f); x < (int)(xs[i + 1] + 0.5f); x++) {
          unsigned char *p = pix(c, x, y);
          if (p) {
            blend(p, c->g.fill);
          }
        }
      }
    }
  }
  if (mode == 2 || mode == 3 || mode == 4) {
    CGPoint seg[512];
    int k = 0;
    for (int i = 0; i + 1 < npath; i++) {
      seg[k++] = pathPts[i];
      seg[k++] = pathPts[i + 1];
    }
    CGContextStrokeLineSegments(c, seg, k);
  }
  npath = 0;
}

void CGContextFillPath(cgctx *c) {
  CGContextDrawPath(c, 0);
}

void CGContextStrokePath(cgctx *c) {
  CGContextDrawPath(c, 2);
}

// image draw: inverse-map each device pixel of the destination rect through the CTM (nearest sample)
void CGContextDrawImage(cgctx *c, CGRect r, cgimage *img) {
  if (!img || !img->px) {
    return;
  }
  CGAffineTransform m = CGAffineTransformConcat(
      CGAffineTransformMake(r.size.width, 0, 0, r.size.height, r.origin.x, r.origin.y), c->g.ctm);
  CGAffineTransform inv = CGAffineTransformInvert(m);
  CGRect d = CGRectApplyAffineTransform(CGRectMake(0, 0, 1, 1), m);
  int alphaFirst = (img->bitmapInfo & 31) == 2 || (img->bitmapInfo & 31) == 4 || (img->bitmapInfo & 31) == 6;
  int bgr = (img->bitmapInfo & 0x7000) == 0x2000;  // kCGBitmapByteOrder32Little
  for (int y = (int)d.origin.y; y < (int)(CGRectGetMaxY(d) + 0.999f); y++) {
    for (int x = (int)d.origin.x; x < (int)(CGRectGetMaxX(d) + 0.999f); x++) {
      unsigned char *p = pix(c, x, y);
      if (!p) {
        continue;
      }
      CGPoint u = CGPointApplyAffineTransform((CGPoint){x + 0.5f, y + 0.5f}, inv);
      if (u.x < 0 || u.y < 0 || u.x >= 1 || u.y >= 1) {
        continue;
      }
      int sx = (int)(u.x * img->w), sy = img->h - 1 - (int)(u.y * img->h);
      const unsigned char *s = img->px + (size_t)sy * img->stride + sx * (img->bpp / 8);
      unsigned char rgba[4];
      if (bgr) {
        rgba[0] = s[2];
        rgba[1] = s[1];
        rgba[2] = s[0];
        rgba[3] = s[3];
      } else if (alphaFirst) {
        rgba[0] = s[1];
        rgba[1] = s[2];
        rgba[2] = s[3];
        rgba[3] = s[0];
      } else {
        memcpy(rgba, s, 4);
      }
      // no alpha
      if ((img->bitmapInfo & 31) == 5 || (img->bitmapInfo & 31) == 6 || (img->bitmapInfo & 31) == 0) {
        rgba[3] = 255;
      }
      float a = rgba[3] / 255.0f;
      for (int k = 0; k < 3; k++) {
        p[k] = (unsigned char)(rgba[k] + p[k] * (1 - a) + 0.5f);
      }
      p[3] = (unsigned char)(rgba[3] + p[3] * (1 - a) + 0.5f);
    }
  }
}

cgimage *CGBitmapContextCreateImage(cgctx *c) {
  cgimage *i = calloc(1, sizeof *i);
  i->rc = 1;
  i->w = c->w;
  i->h = c->h;
  i->bpc = 8;
  i->bpp = 32;
  i->stride = c->stride;
  i->bitmapInfo = c->info;
  i->px = malloc((size_t)c->stride * c->h);
  memcpy(i->px, c->px, (size_t)c->stride * c->h);
  i->ownsPx = 1;
  return i;
}

// ---- fonts: CGFont is a name plus the TrueType tables the host can give for it; glyphs are drawn by the
// host
@interface FWCGFont : NSObject {
@public
  id _name;
}
@end
@implementation FWCGFont

- (void)dealloc {
  [_name release];
  [super dealloc];
}

@end
int host_font_table(const char *font, unsigned tag, void **out);  // malloc'ed table bytes; 0 if none
int host_font_tags(const char *font, unsigned *tags, int max);

id CGFontCreateWithFontName(id name) {
  FWCGFont *f = [[FWCGFont alloc] init];
  f->_name = [name copy];
  return f;
}

id CGFontRetain(id f) {
  return [f retain];
}

void CGFontRelease(id f) {
  [f release];
}

id CGFontCopyTableForTag(FWCGFont *f, unsigned tag) {
  void *b = 0;
  int n = host_font_table(fw_utf8(f->_name), tag, &b);
  return n > 0 ? [[NSData alloc] initWithBytesNoCopy:b length:n freeWhenDone:YES] : nil;
}

// CGFontCopyTableTags: a CFArray whose values are the tags themselves (no objects), as Quartz returns it;
// AIR's font source (CTS_FCM_FontSource_CocoaTouch) compares each value with 'glyf' / 'CFF ' to accept the
// font
@interface FWRawArray : NSObject {
@public
  unsigned _n;
  unsigned _v[64];
}
@end
@implementation FWRawArray

- (NSUInteger)count {
  return _n;
}

- (id)objectAtIndex:(NSUInteger)i {
  return i < _n ? (id)(unsigned long)_v[i] : nil;
}

@end

id CGFontCopyTableTags(FWCGFont *f) {
  FWRawArray *a = [[FWRawArray alloc] init];
  int n = host_font_tags(fw_utf8(f->_name), a->_v, 64);
  a->_n = n > 0 ? (unsigned)n : 0;
  return a;
}

id CGFontCopyFullName(FWCGFont *f) {
  return [f->_name retain];
}

id CGFontCopyPostScriptName(FWCGFont *f) {
  return [f->_name retain];
}

int CGFontGetUnitsPerEm(FWCGFont *f) {  // 'head' unitsPerEm (2048 when the host has no tables)
  void *b = 0;
  int n = host_font_table(fw_utf8(f->_name), 0x68656164, &b);
  int u = 2048;
  if (n >= 20) {
    unsigned char *h = b;
    u = h[18] << 8 | h[19];
    if (!u) {
      u = 2048;
    }
  }
  free(b);
  return u;
}

void CGContextSetFont(cgctx *c, id f) {
  [f retain];
  [c->g.font release];
  c->g.font = f;
}

void CGContextSetFontSize(cgctx *c, CGFloat s) {
  c->g.fontSize = s;
}

void CGContextSetCharacterSpacing(cgctx *c, CGFloat s) {
  c->g.charSpacing = s;
}

void CGContextSetTextDrawingMode(cgctx *c, int m) {
  c->g.textMode = m;
}

void CGContextSetTextMatrix(cgctx *c, CGAffineTransform t) {
  c->g.textMatrix = t;
}

void CGContextSetTextPosition(cgctx *c, CGFloat x, CGFloat y) {
  c->g.textPos.x = x;
  c->g.textPos.y = y;
}

static void glyphs(cgctx *c, const unsigned short *g, const CGPoint *pos, size_t n) {
  float *xy = malloc(n * 8 + 8);
  for (size_t i = 0; i < n; i++) {
    CGPoint p = CGPointApplyAffineTransform(pos[i], c->g.textMatrix);
    p = CGPointApplyAffineTransform(p, c->g.ctm);
    xy[2 * i] = p.x;
    xy[2 * i + 1] = c->h - p.y;
  }
  CGAffineTransform t = CGAffineTransformConcat(c->g.textMatrix, c->g.ctm);
  float m[6] = {t.a, t.b, t.c, t.d, 0, 0};
  // a context made with kCGBitmapByteOrder32Little (AIR's text bitmaps: BGRA in memory) gets the colour with
  // red and blue swapped, since host_glyphs writes R, G, B, A in byte order
  int bgr = (c->info & 0x7000) == 0x2000;
  host_glyphs(c->g.font ? fw_utf8(((FWCGFont *)c->g.font)->_name) : "Helvetica", c->g.fontSize, g, xy, (int)n,
              m, c->g.fill[bgr ? 2 : 0], c->g.fill[1], c->g.fill[bgr ? 0 : 2], c->g.fill[3], c->px, c->w,
              c->h, c->stride);
  free(xy);
}

void CGContextShowGlyphsAtPositions(cgctx *c, const unsigned short *g, const CGPoint *pos, size_t n) {
  glyphs(c, g, pos, n);
}

void CGContextShowGlyphsWithAdvances(cgctx *c, const unsigned short *g, const CGSize *adv, size_t n) {
  CGPoint *pos = malloc(n * sizeof(CGPoint) + 8);
  CGPoint p = c->g.textPos;
  for (size_t i = 0; i < n; i++) {
    pos[i] = p;
    p.x += adv[i].width + c->g.charSpacing;
    p.y += adv[i].height;
  }
  glyphs(c, g, pos, n);
  c->g.textPos = p;
  free(pos);
}
