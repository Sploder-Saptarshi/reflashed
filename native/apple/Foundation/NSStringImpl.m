// The two concrete strings: NSStringImpl, UTF-16 as Apple's is, and NSConstantString, a @"" literal.
#include "NSString.h"

// ---- UTF-8 <-> UTF-16
static NSUInteger utf8_to16(const unsigned char *s, NSUInteger n, unichar *out) {
  NSUInteger k = 0;
  for (NSUInteger i = 0; i < n;) {
    uint32_t c = s[i++];
    int extra = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (extra && i + extra <= n) {
      c &= extra == 3 ? 7 : extra == 2 ? 15 : 31;
      for (int e = 0; e < extra; e++) {
        c = (c << 6) | (s[i++] & 63);
      }
    } else if (c >= 0x80) {
      c = 0xfffd;  // stray or truncated byte
    }
    if (c >= 0x10000) {
      c -= 0x10000;
      if (out) {
        out[k] = 0xd800 + (c >> 10);
        out[k + 1] = 0xdc00 + (c & 1023);
      }
      k += 2;
    } else {
      if (out) {
        out[k] = (unichar)c;
      }
      k++;
    }
  }
  return k;
}

NSUInteger fw_utf16_to_utf8(const unichar *c, NSUInteger n, char *out) {
  NSUInteger k = 0;
  for (NSUInteger i = 0; i < n; i++) {
    uint32_t u = c[i];
    if (u >= 0xd800 && u < 0xdc00 && i + 1 < n && c[i + 1] >= 0xdc00 && c[i + 1] < 0xe000) {
      u = 0x10000 + ((u - 0xd800) << 10) + (c[i + 1] - 0xdc00);
      i++;
    }
    if (u < 0x80) {
      if (out) {
        out[k] = (char)u;
      }
      k++;
    } else if (u < 0x800) {
      if (out) {
        out[k] = 0xc0 | (u >> 6);
        out[k + 1] = 0x80 | (u & 63);
      }
      k += 2;
    } else if (u < 0x10000) {
      if (out) {
        out[k] = 0xe0 | (u >> 12);
        out[k + 1] = 0x80 | ((u >> 6) & 63);
        out[k + 2] = 0x80 | (u & 63);
      }
      k += 3;
    } else {
      if (out) {
        out[k] = 0xf0 | (u >> 18);
        out[k + 1] = 0x80 | ((u >> 12) & 63);
        out[k + 2] = 0x80 | ((u >> 6) & 63);
        out[k + 3] = 0x80 | (u & 63);
      }
      k += 4;
    }
  }
  return k;
}

static const unsigned short cp1252[32] = {0x20ac, 0x81,   0x201a, 0x192,  0x201e, 0x2026, 0x2020, 0x2021,
                                          0x2c6,  0x2030, 0x160,  0x2039, 0x152,  0x8d,   0x17d,  0x8f,
                                          0x90,   0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
                                          0x2dc,  0x2122, 0x161,  0x203a, 0x153,  0x9d,   0x17e,  0x178};

// 0x40000000 | code page: any other Windows code page (CFString.m passes them on); 0 for the encodings
// handled here
static unsigned fw_codepage(NSUInteger enc) {
  return (enc >> 28) == 4 ? enc & 0xfffffff : 0;
}

// src/player/host/language/code-pages.ts; units, -1 for an unknown code page
int host_decode(unsigned cp, const void *b, int n, unichar *out, int max);

// bytes in an encoding -> UTF-16 (malloc'ed); returns length, or -1 if the encoding is unknown
static long decode(const void *b, NSUInteger n, NSUInteger enc, unichar **out) {
  const unsigned char *s = b;
  if (enc == NSUTF8StringEncoding) {
    NSUInteger k = utf8_to16(s, n, 0);
    *out = malloc((k + 1) * 2);
    utf8_to16(s, n, *out);
    return k;
  }
  if (enc == NSASCIIStringEncoding || enc == NSISOLatin1StringEncoding ||
      enc == NSWindowsCP1252StringEncoding || enc == NSMacOSRomanStringEncoding) {
    *out = malloc((n + 1) * 2);
    for (NSUInteger i = 0; i < n; i++) {
      (*out)[i] = ((enc == NSWindowsCP1252StringEncoding || enc == NSMacOSRomanStringEncoding) &&
                   s[i] >= 0x80 && s[i] < 0xa0)
                      ? cp1252[s[i] - 0x80]
                      : s[i];
    }
    return n;
  }
  if (fw_codepage(enc)) {  // the browser's TextDecoder
    long k = host_decode(fw_codepage(enc), b, n, 0, 0);
    if (k < 0) {
      return -1;
    }
    *out = malloc((k + 1) * 2);
    return host_decode(fw_codepage(enc), b, n, *out, k);
  }
  if (enc == NSUnicodeStringEncoding || enc == NSUTF16LittleEndianStringEncoding ||
      enc == NSUTF16BigEndianStringEncoding) {
    int be = enc == NSUTF16BigEndianStringEncoding, i0 = 0;
    if (enc == NSUnicodeStringEncoding && n >= 2) {
      if (s[0] == 0xfe && s[1] == 0xff) {
        be = 1;
        i0 = 2;
      } else if (s[0] == 0xff && s[1] == 0xfe) {
        i0 = 2;
      }
    }
    NSUInteger k = (n - i0) / 2;
    *out = malloc((k + 1) * 2);
    for (NSUInteger i = 0; i < k; i++) {
      const unsigned char *p = s + i0 + 2 * i;
      (*out)[i] = be ? (p[0] << 8 | p[1]) : (p[1] << 8 | p[0]);
    }
    return k;
  }
  return -1;
}

static Class implClass(void) {
  static Class c;
  if (!c) {
    c = objc_lookUpClass("NSStringImpl");
  }
  return c;
}

// ---- the concrete string
@implementation NSStringImpl

static void reserve(NSStringImpl *s, NSUInteger n) {
  if (n <= s->_cap) {
    return;
  }
  NSUInteger c = s->_cap ? s->_cap * 2 : 16;
  while (c < n) {
    c *= 2;
  }
  s->_c = realloc(s->_c, c * 2);
  s->_cap = c;
}

static void dirty(NSStringImpl *s) {
  if (s->_utf8) {
    free(s->_utf8);
    s->_utf8 = 0;
  }
}

- (id)init {
  return self;
}

- (id)initWithCharacters:(const unichar *)c length:(NSUInteger)n {
  reserve(self, n);
  if (n) {
    memcpy(_c, c, n * 2);
  }
  _n = n;
  return self;
}

- (id)initWithCharactersNoCopy:(unichar *)c length:(NSUInteger)n freeWhenDone:(BOOL)f {
  [self initWithCharacters:c length:n];
  if (f) {
    free(c);
  }
  return self;
}

- (id)initWithUTF8String:(const char *)s {
  if (!s) {
    [self release];
    return nil;
  }
  NSUInteger n = strlen(s), k = utf8_to16((const unsigned char *)s, n, 0);
  reserve(self, k);
  utf8_to16((const unsigned char *)s, n, _c);
  _n = k;
  return self;
}

- (id)initWithBytes:(const void *)b length:(NSUInteger)n encoding:(NSUInteger)e {
  unichar *u;
  long k = decode(b, n, e, &u);
  if (k < 0) {
    [self release];
    return nil;
  }
  [self initWithCharacters:u length:k];
  free(u);
  return self;
}

- (id)initWithBytesNoCopy:(void *)b length:(NSUInteger)n encoding:(NSUInteger)e freeWhenDone:(BOOL)f {
  id r = [self initWithBytes:b length:n encoding:e];
  if (f) {
    free(b);
  }
  return r;
}

- (id)initWithCString:(const char *)s encoding:(NSUInteger)e {
  return s ? [self initWithBytes:s length:strlen(s) encoding:e] : ([self release], nil);
}

- (id)initWithString:(id)o {
  NSUInteger n = fw_strlen(o);
  reserve(self, n);
  [o getCharacters:_c range:(NSRange){0, n}];
  _n = n;
  return self;
}

- (id)initWithData:(id)d encoding:(NSUInteger)e {
  return [self initWithBytes:[d bytes] length:[d length] encoding:e];
}

- (id)initWithCapacity:(NSUInteger)n {
  reserve(self, n);
  return self;
}

- (id)initWithFormat:(id)fmt, ... {
  va_list ap;
  va_start(ap, fmt);
  id r = [self initWithFormat:fmt arguments:ap];
  va_end(ap);
  return r;
}

- (void)dealloc {
  free(_c);
  free(_utf8);
  [super dealloc];
}

- (NSUInteger)length {
  return _n;
}

- (unichar)characterAtIndex:(NSUInteger)i {
  return i < _n ? _c[i] : 0;
}

- (void)getCharacters:(unichar *)b range:(NSRange)r {
  memcpy(b, _c + r.location, r.length * 2);
}

- (const char *)UTF8String {
  if (!_utf8) {
    NSUInteger k = fw_utf16_to_utf8(_c, _n, 0);
    _utf8 = malloc(k + 1);
    fw_utf16_to_utf8(_c, _n, _utf8);
    _utf8[k] = 0;
  }
  return _utf8;
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [[NSStringImpl alloc] initWithCharacters:_c length:_n];
}

- (id)mutableCopyWithZone:(void *)z {
  (void)z;
  return [[NSStringImpl alloc] initWithCharacters:_c length:_n];
}

// mutation
- (void)replaceCharactersInRange:(NSRange)r withString:(id)s {
  NSUInteger m = fw_strlen(s);
  unichar tmp[64];
  const unichar *sc = fw_strchars(s, tmp, 64);
  // s may be self
  unichar *copy = malloc((m + 1) * 2);
  memcpy(copy, sc, m * 2);
  NSUInteger n = _n - r.length + m;
  reserve(self, n);
  memmove(_c + r.location + m, _c + r.location + r.length, (_n - r.location - r.length) * 2);
  memcpy(_c + r.location, copy, m * 2);
  free(copy);
  _n = n;
  dirty(self);
}

- (void)appendString:(id)s {
  [self replaceCharactersInRange:(NSRange){_n, 0} withString:s];
}

- (void)appendFormat:(id)fmt, ... {
  va_list ap;
  va_start(ap, fmt);
  id s = [[NSStringImpl alloc] initWithFormat:fmt arguments:ap];
  va_end(ap);
  [self appendString:s];
  [s release];
}

- (void)insertString:(id)s atIndex:(NSUInteger)i {
  [self replaceCharactersInRange:(NSRange){i, 0} withString:s];
}

- (void)deleteCharactersInRange:(NSRange)r {
  [self replaceCharactersInRange:r withString:@""];
}

- (void)setString:(id)s {
  [self replaceCharactersInRange:(NSRange){0, _n} withString:s];
}

@end

// ---- @"..." literals: { isa, flags, ptr, length } (flags & 0x10: UTF-16 data, else 8-bit)
@implementation NSConstantString

- (NSUInteger)length {
  return _n;
}

- (unichar)characterAtIndex:(NSUInteger)i {
  return (_flags & 0x10) ? ((const unichar *)_p)[i] : ((const unsigned char *)_p)[i];
}

- (void)getCharacters:(unichar *)b range:(NSRange)r {
  if (_flags & 0x10) {
    memcpy(b, (const unichar *)_p + r.location, r.length * 2);
  } else {
    for (NSUInteger i = 0; i < r.length; i++) {
      b[i] = ((const unsigned char *)_p)[r.location + i];
    }
  }
}

- (const char *)UTF8String {
  if (!(_flags & 0x10)) {
    return _p;  // 8-bit literals are ASCII (clang uses UTF-16 for anything else)
  }
  NSUInteger k = fw_utf16_to_utf8(_p, _n, 0);
  char *b = malloc(k + 1);
  fw_utf16_to_utf8(_p, _n, b);
  b[k] = 0;
  id d = [[NSData alloc] initWithBytesNoCopy:b length:k + 1 freeWhenDone:YES];
  [d autorelease];
  return b;
}

- (id)retain {
  return self;
}

- (oneway void)release {
}

- (id)autorelease {
  return self;
}

- (NSUInteger)retainCount {
  return 0x7fffffff;
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return self;
}

- (void)dealloc {
}

@end

// The isa of every @"" literal. A copy of NSConstantString's class structure, made before any literal is
// used.
extern char OBJC_CLASS_$_NSConstantString[];
char __CFConstantStringClassReference[20] __attribute__((aligned(4)));

__attribute__((constructor(102))) static void const_str_class(void) {
  memcpy(__CFConstantStringClassReference, OBJC_CLASS_$_NSConstantString, 20);
}

// ---- helpers used across the framework
id fw_str(const char *u) {
  return [[[NSStringImpl alloc] initWithUTF8String:u ? u : ""] autorelease];
}

id fw_strn(const unichar *c, NSUInteger n) {
  return [[[NSStringImpl alloc] initWithCharacters:c length:n] autorelease];
}

NSUInteger fw_strlen(id s) {
  return s ? [s length] : 0;
}

const unichar *fw_strchars(id s, unichar *tmp, NSUInteger tmpn) {
  if (!s) {
    return tmp;
  }
  if (object_getClass(s) == implClass()) {
    return ((NSStringImpl *)s)->_c ? ((NSStringImpl *)s)->_c : tmp;
  }
  if ([s isKindOfClass:objc_lookUpClass("NSConstantString")] && (((NSConstantString *)s)->_flags & 0x10)) {
    return ((NSConstantString *)s)->_p;
  }
  NSUInteger n = [s length];
  unichar *b = n <= tmpn ? tmp : malloc(n * 2);
  [s getCharacters:b range:(NSRange){0, n}];
  if (b != tmp) {
    [[[NSData alloc] initWithBytesNoCopy:b length:n * 2 freeWhenDone:YES] autorelease];
  }
  return b;
}

const char *fw_utf8(id s) {
  return s ? [s UTF8String] : "";
}
