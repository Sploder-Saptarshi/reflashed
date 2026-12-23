// UIColor
#include "UIKit.h"

typedef struct {
  CGFloat r, g, b, a;
} rgba;

@interface UIColor : NSObject {
@public
  rgba _c;
}
@end

@implementation UIColor

+ (id)colorWithRed:(CGFloat)r green:(CGFloat)g blue:(CGFloat)b alpha:(CGFloat)a {
  UIColor *c = [[self alloc] init];
  c->_c = (rgba){r, g, b, a};
  return [c autorelease];
}

+ (id)colorWithWhite:(CGFloat)w alpha:(CGFloat)a {
  return [self colorWithRed:w green:w blue:w alpha:a];
}

+ (id)blackColor {
  return [self colorWithWhite:0 alpha:1];
}

+ (id)whiteColor {
  return [self colorWithWhite:1 alpha:1];
}

+ (id)grayColor {
  return [self colorWithWhite:0.5f alpha:1];
}

+ (id)clearColor {
  return [self colorWithWhite:0 alpha:0];
}

- (void *)CGColor {
  return &_c;
}

- (BOOL)getRed:(CGFloat *)r green:(CGFloat *)g blue:(CGFloat *)b alpha:(CGFloat *)a {
  if (r) {
    *r = _c.r;
  }
  if (g) {
    *g = _c.g;
  }
  if (b) {
    *b = _c.b;
  }
  if (a) {
    *a = _c.a;
  }
  return YES;
}

@end
