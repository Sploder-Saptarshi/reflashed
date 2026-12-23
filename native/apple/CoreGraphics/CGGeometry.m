// Points, rectangles and affine transforms.
#include "CoreGraphics.h"

static float fsin(float a) {
  return (float)__builtin_sin(a);
}

static float fcos(float a) {
  return (float)__builtin_cos(a);
}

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

CGRect CGRectMake(CGFloat x, CGFloat y, CGFloat w, CGFloat h) {
  CGRect r = {{x, y}, {w, h}};
  return r;
}
