// UIFont (metrics from the page's text layout)
#include "frameworks.h"

float host_text_width(const char *font, float size, const char *utf8);  // CSS font metrics
void host_font_metrics(const char *font, float size, float *ascent_descent_line);

@interface UIFont : NSObject {
@public
  id _name;
  CGFloat _size;
}
@end

@implementation UIFont

+ (id)fontWithName:(id)n size:(CGFloat)s {
  UIFont *f = [[[self alloc] init] autorelease];
  f->_name = [n copy];
  f->_size = s;
  return f;
}

+ (id)systemFontOfSize:(CGFloat)s {
  return [self fontWithName:@"Helvetica" size:s];
}

+ (id)boldSystemFontOfSize:(CGFloat)s {
  return [self fontWithName:@"Helvetica-Bold" size:s];
}

+ (id)italicSystemFontOfSize:(CGFloat)s {
  return [self fontWithName:@"Helvetica-Oblique" size:s];
}

+ (id)familyNames {
  return [NSArray
      arrayWithObjects:@"Helvetica", @"Times New Roman", @"Courier", @"Arial", @"Georgia", @"Verdana", nil];
}

+ (id)fontNamesForFamilyName:(id)f {
  return [NSArray arrayWithObjects:f, nil];
}

+ (CGFloat)systemFontSize {
  return 14;
}

- (void)dealloc {
  [_name release];
  [super dealloc];
}

- (id)fontName {
  return _name;
}

- (id)familyName {
  return _name;
}

- (CGFloat)pointSize {
  return _size;
}

- (id)fontWithSize:(CGFloat)s {
  return [UIFont fontWithName:_name size:s];
}

- (CGFloat)ascender {
  float m[3];
  host_font_metrics(fw_utf8(_name), _size, m);
  return m[0];
}

- (CGFloat)descender {
  float m[3];
  host_font_metrics(fw_utf8(_name), _size, m);
  return -m[1];
}

- (CGFloat)lineHeight {
  float m[3];
  host_font_metrics(fw_utf8(_name), _size, m);
  return m[2];
}

- (CGFloat)capHeight {
  return _size * 0.7f;
}

- (CGFloat)xHeight {
  return _size * 0.5f;
}

- (CGFloat)leading {
  return 0;
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [self retain];
}

@end

@implementation NSString (UIKitSizing)

- (CGSize)sizeWithFont:(UIFont *)f {
  CGSize s = {host_text_width(fw_utf8(f->_name), f->_size, [self UTF8String]), [f lineHeight]};
  return s;
}

- (CGSize)sizeWithFont:(UIFont *)f constrainedToSize:(CGSize)max lineBreakMode:(NSInteger)m {
  (void)m;
  CGSize one = [self sizeWithFont:f];
  if (max.width <= 0 || one.width <= max.width) {
    return one;
  }
  int lines = (int)(one.width / max.width) + 1;
  CGSize r = {max.width, lines * one.height};
  if (max.height > 0 && r.height > max.height) {
    r.height = max.height;
  }
  return r;
}

- (CGSize)sizeWithAttributes:(id)a {
  id f = [a objectForKey:@"NSFont"];
  return [self sizeWithFont:f ? f : [UIFont systemFontOfSize:12]];
}

@end
