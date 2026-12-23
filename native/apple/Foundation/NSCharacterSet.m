// NSCharacterSet (a bitmap for the BMP)
#include "frameworks.h"

@interface FWCharSet : NSCharacterSet {
@public
  unsigned char *_bits;
  BOOL _inv;
}
@end

@implementation NSCharacterSet

+ (id)fw_withRanges:(const unichar *)r count:(int)n {
  FWCharSet *s = [[objc_lookUpClass("FWCharSet") alloc] init];
  s->_bits = calloc(8192, 1);
  for (int i = 0; i < n; i += 2) {
    for (unsigned c = r[i]; c <= r[i + 1]; c++) {
      s->_bits[c >> 3] |= 1 << (c & 7);
    }
  }
  return [s autorelease];
}

+ (id)characterSetWithCharactersInString:(id)str {
  FWCharSet *s = [[objc_lookUpClass("FWCharSet") alloc] init];
  s->_bits = calloc(8192, 1);
  NSUInteger n = [str length];
  for (NSUInteger i = 0; i < n; i++) {
    unichar c = [str characterAtIndex:i];
    s->_bits[c >> 3] |= 1 << (c & 7);
  }
  return [s autorelease];
}

+ (id)whitespaceCharacterSet {
  static const unichar r[] = {' ', ' ', '\t', '\t', 0xa0, 0xa0, 0x2000, 0x200b, 0x3000, 0x3000};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:10] retain];
  }
  return s;
}

+ (id)whitespaceAndNewlineCharacterSet {
  static const unichar r[] = {' ',  ' ',    '\t',   '\r',   0x85,   0x85,   0xa0,
                              0xa0, 0x2000, 0x200b, 0x2028, 0x2029, 0x3000, 0x3000};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:14] retain];
  }
  return s;
}

+ (id)newlineCharacterSet {
  static const unichar r[] = {'\n', '\r', 0x85, 0x85, 0x2028, 0x2029};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:6] retain];
  }
  return s;
}

+ (id)decimalDigitCharacterSet {
  static const unichar r[] = {'0', '9'};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:2] retain];
  }
  return s;
}

+ (id)alphanumericCharacterSet {
  static const unichar r[] = {'0', '9', 'A', 'Z', 'a', 'z', 0xc0, 0x24f};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:8] retain];
  }
  return s;
}

+ (id)letterCharacterSet {
  static const unichar r[] = {'A', 'Z', 'a', 'z', 0xc0, 0x24f};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:6] retain];
  }
  return s;
}

+ (id)URLQueryAllowedCharacterSet {
  return [self characterSetWithCharactersInString:
                   @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~!$&'()*+,;=:@/?"];
}

+ (id)URLFragmentAllowedCharacterSet {
  return [self URLQueryAllowedCharacterSet];
}

+ (id)URLPathAllowedCharacterSet {
  return [self characterSetWithCharactersInString:
                   @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~!$&'()*+,;=:@/"];
}

+ (id)URLHostAllowedCharacterSet {
  return [self characterSetWithCharactersInString:
                   @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~!$&'()*+,;=:[]"];
}

- (BOOL)characterIsMember:(unichar)c {
  (void)c;
  return NO;
}

- (id)invertedSet {
  FWCharSet *s = [[objc_lookUpClass("FWCharSet") alloc] init];
  s->_bits = calloc(8192, 1);
  for (unsigned c = 0; c < 65536; c++) {
    if (![self characterIsMember:(unichar)c]) {
      s->_bits[c >> 3] |= 1 << (c & 7);
    }
  }
  return [s autorelease];
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [self retain];
}

- (id)mutableCopyWithZone:(void *)z {
  (void)z;
  FWCharSet *s = [[objc_lookUpClass("FWCharSet") alloc] init];
  s->_bits = calloc(8192, 1);
  for (unsigned c = 0; c < 65536; c++) {
    if ([self characterIsMember:(unichar)c]) {
      s->_bits[c >> 3] |= 1 << (c & 7);
    }
  }
  return s;
}

@end

@implementation FWCharSet

- (void)dealloc {
  free(_bits);
  [super dealloc];
}

- (BOOL)characterIsMember:(unichar)c {
  return (_bits[c >> 3] >> (c & 7)) & 1;
}

- (void)addCharactersInString:(id)str {
  NSUInteger n = [str length];
  for (NSUInteger i = 0; i < n; i++) {
    unichar c = [str characterAtIndex:i];
    _bits[c >> 3] |= 1 << (c & 7);
  }
}

- (void)addCharactersInRange:(NSRange)r {
  for (NSUInteger c = r.location; c < r.location + r.length && c < 65536; c++) {
    _bits[c >> 3] |= 1 << (c & 7);
  }
}

- (void)removeCharactersInString:(id)str {
  NSUInteger n = [str length];
  for (NSUInteger i = 0; i < n; i++) {
    unichar c = [str characterAtIndex:i];
    _bits[c >> 3] &= ~(1 << (c & 7));
  }
}

@end

@interface NSMutableCharacterSet : FWCharSet
@end

@implementation NSMutableCharacterSet

+ (id)alloc {
  return [super alloc];
}

- (id)init {
  _bits = calloc(8192, 1);
  return self;
}

@end
