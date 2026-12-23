// What the files of CoreGraphics share.
#pragma once
#include "frameworks.h"

extern const CGAffineTransform CGAffineTransformIdentity;
CGAffineTransform CGAffineTransformMake(CGFloat a, CGFloat b, CGFloat c, CGFloat d, CGFloat tx, CGFloat ty);
CGAffineTransform CGAffineTransformMakeTranslation(CGFloat x, CGFloat y);
CGAffineTransform CGAffineTransformMakeScale(CGFloat x, CGFloat y);
CGAffineTransform CGAffineTransformMakeRotation(CGFloat r);
CGAffineTransform CGAffineTransformConcat(CGAffineTransform t1, CGAffineTransform t2);
CGAffineTransform CGAffineTransformTranslate(CGAffineTransform t, CGFloat x, CGFloat y);
CGAffineTransform CGAffineTransformScale(CGAffineTransform t, CGFloat x, CGFloat y);
CGAffineTransform CGAffineTransformRotate(CGAffineTransform t, CGFloat r);
CGAffineTransform CGAffineTransformInvert(CGAffineTransform t);
BOOL CGAffineTransformEqualToTransform(CGAffineTransform a, CGAffineTransform b);
CGPoint CGPointApplyAffineTransform(CGPoint p, CGAffineTransform t);
CGRect CGRectApplyAffineTransform(CGRect r, CGAffineTransform t);
CGFloat CGRectGetMinX(CGRect r);
CGFloat CGRectGetMinY(CGRect r);
CGFloat CGRectGetMaxX(CGRect r);
CGFloat CGRectGetMaxY(CGRect r);
CGFloat CGRectGetWidth(CGRect r);
CGFloat CGRectGetHeight(CGRect r);
BOOL CGRectContainsPoint(CGRect r, CGPoint p);
BOOL CGRectIntersectsRect(CGRect a, CGRect b);
CGRect CGRectMake(CGFloat x, CGFloat y, CGFloat w, CGFloat h);

// 32-bit pixels in memory
typedef struct cgimage {
  int rc;
  int w, h, bpc, bpp, stride;
  unsigned bitmapInfo;
  unsigned char *px;
  id provider;
  int ownsPx;
} cgimage;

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

// a name, for the page to draw glyphs with and to give the TrueType tables of
@interface FWCGFont : NSObject {
@public
  id _name;
}
@end
