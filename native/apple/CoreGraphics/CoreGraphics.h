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

// CGBitmapInfo
enum {
  ALPHA_INFO = 31,
  NO_ALPHA = 0,
  ALPHA_LAST_PREMULTIPLIED = 1,
  ALPHA_FIRST_PREMULTIPLIED = 2,
  ALPHA_FIRST = 4,
  UNUSED_LAST = 5,
  UNUSED_FIRST = 6,
  BYTE_ORDER = 0x7000,
  LITTLE_ENDIAN_32 = 0x2000,  // blue first in memory
};

typedef struct {
  int references;
  int width, height, stride;
  int bits_per_pixel;
  unsigned info;
  unsigned char *pixels;
  BOOL owns_pixels;
  id provider;  // of the pixels, if it doesn't own them
} Image;

typedef struct {
  float red, green, blue, alpha;
} Color;

typedef struct {
  CGAffineTransform transform;
  CGRect clip;
  Color fill, stroke;
  id font;
  float font_size, character_spacing;
  CGAffineTransform text_matrix;
  CGPoint text_position;
} GraphicsState;

enum { MAX_SAVED_STATES = 16 };

typedef struct {
  int references;
  int width, height, stride;
  unsigned info;
  unsigned char *pixels;
  BOOL owns_pixels;
  GraphicsState state;
  GraphicsState saved[MAX_SAVED_STATES];
  int saved_count;
} Context;

// a name, for the page to draw glyphs with and to give the TrueType tables of
@interface FWCGFont : NSObject {
@public
  id _name;
}
@end
