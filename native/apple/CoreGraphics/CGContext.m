// Bitmap contexts, drawn in software: RGBA8 premultiplied, y upwards as in Quartz. The page draws the glyphs.
#include "CoreGraphics.h"

void host_glyphs(const char *font, float size, const unsigned short *glyphs, const float *xy, int n,
                 const float *ctm, float r, float g, float b, float a, void *rgba, int w, int h, int stride);
float sqrtf(float);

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

// ---- text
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
