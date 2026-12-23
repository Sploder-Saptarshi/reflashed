// Fonts: a name, and the TrueType tables that the page can give for it.
#include "CoreGraphics.h"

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
