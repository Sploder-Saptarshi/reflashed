// UIImage (pixel data kept as RGBA; decoding goes through CGImage)
#include "frameworks.h"

@interface UIImage : NSObject {
@public
  void *_cg;
  CGFloat _scale;
  NSInteger _orient;
}
@end

@implementation UIImage

+ (id)imageNamed:(id)n {
  id bundle = [objc_lookUpClass("NSBundle") performSelector:@selector(mainBundle)];
  id path = [bundle pathForResource:n ofType:[[n pathExtension] length] ? nil : @"png"];
  return path ? [self imageWithContentsOfFile:path] : nil;
}

+ (id)imageWithContentsOfFile:(id)p {
  return [[[self alloc] initWithContentsOfFile:p] autorelease];
}

+ (id)imageWithData:(id)d {
  return [[[self alloc] initWithData:d] autorelease];
}

+ (id)imageWithCGImage:(void *)cg {
  return [[[self alloc] initWithCGImage:cg] autorelease];
}

+ (id)imageWithCGImage:(void *)cg scale:(CGFloat)s orientation:(NSInteger)o {
  UIImage *i = [self imageWithCGImage:cg];
  i->_scale = s;
  i->_orient = o;
  return i;
}

- (id)initWithData:(id)d {
  extern void *fw_cgimage_decode(const void *, unsigned);
  _cg = fw_cgimage_decode([d bytes], [d length]);
  _scale = 1;
  if (!_cg) {
    [self release];
    return nil;
  }
  return self;
}

- (id)initWithContentsOfFile:(id)p {
  id d = [NSData dataWithContentsOfFile:p];
  return d ? [self initWithData:d] : ([self release], nil);
}

- (id)initWithCGImage:(void *)cg {
  extern void *CGImageRetain(void *);
  _cg = CGImageRetain(cg);
  _scale = 1;
  return self;
}

- (void)dealloc {
  extern void CGImageRelease(void *);
  CGImageRelease(_cg);
  [super dealloc];
}

- (void *)CGImage {
  return _cg;
}

- (CGSize)size {
  extern size_t CGImageGetWidth(void *), CGImageGetHeight(void *);
  CGSize s = {_cg ? CGImageGetWidth(_cg) / _scale : 0, _cg ? CGImageGetHeight(_cg) / _scale : 0};
  return s;
}

- (CGFloat)scale {
  return _scale;
}

- (NSInteger)imageOrientation {
  return _orient;
}

@end

id UIImagePNGRepresentation(UIImage *i) {
  extern id fw_cgimage_png(void *);
  return i ? fw_cgimage_png(i->_cg) : nil;
}

id UIImageJPEGRepresentation(UIImage *i, CGFloat q) {
  (void)q;
  return UIImagePNGRepresentation(i);
}
