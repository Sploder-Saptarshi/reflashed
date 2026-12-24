// The two concrete strings: NSStringImpl, UTF-16 as Apple's is, and NSConstantString, a @"" literal.
#include "NSString.h"

// ---- UTF-8 <-> UTF-16
// Both converters only count if `out` is NULL, and return the number of units.

enum {
  REPLACEMENT_CHARACTER = 0xfffd,
  HIGH_SURROGATE = 0xd800,
  LOW_SURROGATE = 0xdc00,
  SURROGATES_END = 0xe000,
  FIRST_PAIRED = 0x10000,  // the first code point that takes two UTF-16 units
};

// No validation of the continuation bytes; a stray or truncated sequence gives U+FFFD
static NSUInteger utf8_to16(const unsigned char *bytes, NSUInteger length, unichar *out) {
  NSUInteger count = 0;
  for (NSUInteger i = 0; i < length;) {
    uint32_t code = bytes[i++];
    int continuations = code >= 0xf0 ? 3 : code >= 0xe0 ? 2 : code >= 0xc0 ? 1 : 0;
    if (continuations && i + continuations <= length) {
      code &= 0x3f >> continuations;
      for (int k = 0; k < continuations; k++) {
        code = (code << 6) | (bytes[i++] & 0x3f);
      }
    } else if (code >= 0x80) {
      code = REPLACEMENT_CHARACTER;
    }
    if (code >= FIRST_PAIRED) {
      code -= FIRST_PAIRED;
      if (out) {
        out[count] = HIGH_SURROGATE + (code >> 10);
        out[count + 1] = LOW_SURROGATE + (code & 0x3ff);
      }
      count += 2;
    } else {
      if (out) {
        out[count] = (unichar)code;
      }
      count++;
    }
  }
  return count;
}

// Returns how many bytes the code point takes
static int put_utf8(uint32_t code, char *out) {
  int size = code < 0x80 ? 1 : code < 0x800 ? 2 : code < FIRST_PAIRED ? 3 : 4;
  if (out) {
    static const unsigned char lead[5] = {0, 0, 0xc0, 0xe0, 0xf0};
    for (int k = size - 1; k > 0; k--) {
      out[k] = 0x80 | (code & 0x3f);
      code >>= 6;
    }
    out[0] = lead[size] | code;
  }
  return size;
}

// A surrogate without its partner is written as it is
NSUInteger fw_utf16_to_utf8(const unichar *units, NSUInteger length, char *out) {
  NSUInteger count = 0;
  for (NSUInteger i = 0; i < length; i++) {
    uint32_t code = units[i];
    if (code >= HIGH_SURROGATE && code < LOW_SURROGATE && i + 1 < length && units[i + 1] >= LOW_SURROGATE &&
        units[i + 1] < SURROGATES_END) {
      code = FIRST_PAIRED + ((code - HIGH_SURROGATE) << 10) + (units[i + 1] - LOW_SURROGATE);
      i++;
    }
    count += put_utf8(code, out ? out + count : 0);
  }
  return count;
}

// ---- Decoding

static const unsigned short cp1252[32] = {0x20ac, 0x81,   0x201a, 0x192,  0x201e, 0x2026, 0x2020, 0x2021,
                                          0x2c6,  0x2030, 0x160,  0x2039, 0x152,  0x8d,   0x17d,  0x8f,
                                          0x90,   0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
                                          0x2dc,  0x2122, 0x161,  0x203a, 0x153,  0x9d,   0x17e,  0x178};

// 0x40000000 | code page: any other Windows code page (CFString.m passes them on); 0 for the encodings
// handled here
static unsigned windows_code_page(NSUInteger encoding) {
  return (encoding >> 28) == 4 ? encoding & 0xfffffff : 0;
}

// src/player/host/language/code-pages.ts; units, -1 for an unknown code page
int host_decode(unsigned cp, const void *b, int n, unichar *out, int max);

// The single-byte encodings. Windows-1252 and (as AIR's use of it needs) Mac OS Roman differ from Latin-1
// only in 0x80 to 0x9f
static long decode_bytes(const unsigned char *bytes, NSUInteger length, BOOL is_1252, unichar **out) {
  *out = malloc((length + 1) * 2);
  for (NSUInteger i = 0; i < length; i++) {
    unsigned char byte = bytes[i];
    (*out)[i] = is_1252 && byte >= 0x80 && byte < 0xa0 ? cp1252[byte - 0x80] : byte;
  }
  return length;
}

// NSUnicodeStringEncoding takes its byte order from a byte order mark, little endian without one
static long decode_utf16(const unsigned char *bytes, NSUInteger length, NSUInteger encoding, unichar **out) {
  BOOL is_big_endian = encoding == NSUTF16BigEndianStringEncoding;
  NSUInteger start = 0;
  if (encoding == NSUnicodeStringEncoding && length >= 2) {
    if (bytes[0] == 0xfe && bytes[1] == 0xff) {
      is_big_endian = YES;
      start = 2;
    } else if (bytes[0] == 0xff && bytes[1] == 0xfe) {
      start = 2;
    }
  }
  NSUInteger count = (length - start) / 2;
  *out = malloc((count + 1) * 2);
  for (NSUInteger i = 0; i < count; i++) {
    const unsigned char *pair = bytes + start + 2 * i;
    (*out)[i] = is_big_endian ? (pair[0] << 8 | pair[1]) : (pair[1] << 8 | pair[0]);
  }
  return count;
}

// Bytes in an encoding -> UTF-16 (malloc'ed). Returns the length, or -1 if the encoding is unknown
static long decode(const void *bytes, NSUInteger length, NSUInteger encoding, unichar **out) {
  if (encoding == NSUTF8StringEncoding) {
    NSUInteger count = utf8_to16(bytes, length, 0);
    *out = malloc((count + 1) * 2);
    utf8_to16(bytes, length, *out);
    return count;
  }
  if (encoding == NSASCIIStringEncoding || encoding == NSISOLatin1StringEncoding) {
    return decode_bytes(bytes, length, NO, out);
  }
  if (encoding == NSWindowsCP1252StringEncoding || encoding == NSMacOSRomanStringEncoding) {
    return decode_bytes(bytes, length, YES, out);
  }
  if (windows_code_page(encoding)) {  // the browser's TextDecoder
    long count = host_decode(windows_code_page(encoding), bytes, length, 0, 0);
    if (count < 0) {
      return -1;
    }
    *out = malloc((count + 1) * 2);
    return host_decode(windows_code_page(encoding), bytes, length, *out, count);
  }
  if (encoding == NSUnicodeStringEncoding || encoding == NSUTF16LittleEndianStringEncoding ||
      encoding == NSUTF16BigEndianStringEncoding) {
    return decode_utf16(bytes, length, encoding, out);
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
