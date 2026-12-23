// NSString / NSMutableString (UTF-16 storage, like Apple's), @"" constant strings, string formatting.
#include "fw.h"

enum {
  NSASCIIStringEncoding = 1,
  NSUTF8StringEncoding = 4,
  NSISOLatin1StringEncoding = 5,
  NSUnicodeStringEncoding = 10,
  NSUTF16LittleEndianStringEncoding = 0x94000100,
  NSUTF16BigEndianStringEncoding = 0x90000100,
  NSWindowsCP1252StringEncoding = 12,
  NSMacOSRomanStringEncoding = 30
};

enum {
  NSCaseInsensitiveSearch = 1,
  NSLiteralSearch = 2,
  NSBackwardsSearch = 4,
  NSAnchoredSearch = 8,
  NSNumericSearch = 64
};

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

static NSUInteger utf16_to8(const unichar *c, NSUInteger n, char *out) {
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

// 0x40000000 | code page: any other Windows code page (CF.m passes them on); 0 for the encodings handled here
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
    NSUInteger k = utf16_to8(_c, _n, 0);
    _utf8 = malloc(k + 1);
    utf16_to8(_c, _n, _utf8);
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
  NSUInteger k = utf16_to8(_p, _n, 0);
  char *b = malloc(k + 1);
  utf16_to8(_p, _n, b);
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

// ---- formatting: printf conversions plus %@ (description) and %C/%S (unichar)
static int is_utf8(const unsigned char *s) {
  while (*s) {
    int c = *s++, x = c < 0x80                ? 0
                      : c >= 0xc2 && c < 0xe0 ? 1
                      : c >= 0xe0 && c < 0xf0 ? 2
                      : c >= 0xf0 && c < 0xf5 ? 3
                                              : -1;
    if (x < 0) {
      return 0;
    }
    while (x--) {
      if ((*s++ & 0xc0) != 0x80) {
        return 0;
      }
    }
  }
  return 1;
}

// %s: UTF-8, or the system code page's bytes (SWF 5 text)
static void put(NSStringImpl *o, const char *u) {
  id t = [[NSStringImpl alloc]
      initWithBytes:u
             length:strlen(u)
           encoding:is_utf8((const unsigned char *)u) ? NSUTF8StringEncoding : NSWindowsCP1252StringEncoding];
  [o appendString:t];
  [t release];
}

static void puts16(NSStringImpl *o, const unichar *c, NSUInteger n) {
  id t = [[NSStringImpl alloc] initWithCharacters:c length:n];
  [o appendString:t];
  [t release];
}

void fw_format(NSStringImpl *o, id fmt, va_list ap) {
  NSUInteger n = fw_strlen(fmt);
  unichar tmp[256];
  const unichar *f = fw_strchars(fmt, tmp, 256);
  NSUInteger lit = 0;
  for (NSUInteger i = 0; i < n; i++) {
    if (f[i] != '%') {
      continue;
    }
    if (i > lit) {
      puts16(o, f + lit, i - lit);
    }
    char spec[32];
    int k = 0;
    spec[k++] = '%';
    NSUInteger j = i + 1;
    while (j < n && k < 24 &&
           (f[j] == '-' || f[j] == '+' || f[j] == ' ' || f[j] == '#' || f[j] == '0' || f[j] == '\'')) {
      spec[k++] = (char)f[j++];
    }
    if (j < n && f[j] == '*') {
      k += snprintf(spec + k, 12, "%d", va_arg(ap, int));
      j++;
    }
    while (j < n && k < 24 && f[j] >= '0' && f[j] <= '9') {
      spec[k++] = (char)f[j++];
    }
    if (j < n && f[j] == '.') {
      spec[k++] = '.';
      j++;
      if (j < n && f[j] == '*') {
        k += snprintf(spec + k, 12, "%d", va_arg(ap, int));
        j++;
      }
      while (j < n && k < 24 && f[j] >= '0' && f[j] <= '9') {
        spec[k++] = (char)f[j++];
      }
    }
    int lng = 0;  // 0 int, 1 long (32-bit), 2 long long, 3 short/char, 4 size_t
    while (j < n && (f[j] == 'l' || f[j] == 'h' || f[j] == 'q' || f[j] == 'z' || f[j] == 't' || f[j] == 'j' ||
                     f[j] == 'L')) {
      if (f[j] == 'l') {
        lng = lng == 1 ? 2 : 1;
      } else if (f[j] == 'q' || f[j] == 'j') {
        lng = 2;
      } else if (f[j] == 'h') {
        lng = 3;
      } else if (f[j] == 'z' || f[j] == 't') {
        lng = 4;
      }
      j++;
    }
    if (j >= n) {
      lit = n;
      break;
    }
    unichar c = f[j];
    char buf[512];
    switch (c) {
    case '@': {
      id v = va_arg(ap, id);
      put(o, v ? fw_utf8([v description]) : "(null)");
      break;
    }
    case '%': put(o, "%"); break;
    case 'd':
    case 'i':
    case 'u':
    case 'x':
    case 'X':
    case 'o':
    case 'c':
      if (lng == 2) {
        spec[k++] = 'l';
        spec[k++] = 'l';
        spec[k++] = (char)c;
        spec[k] = 0;
        snprintf(buf, sizeof buf, spec, va_arg(ap, long long));
      } else {
        spec[k++] = (char)c;
        spec[k] = 0;
        snprintf(buf, sizeof buf, spec, va_arg(ap, int));
      }
      put(o, buf);
      break;
    case 'f':
    case 'F':
    case 'e':
    case 'E':
    case 'g':
    case 'G':
    case 'a':
    case 'A':
      spec[k++] = (char)c;
      spec[k] = 0;
      snprintf(buf, sizeof buf, spec, va_arg(ap, double));
      put(o, buf);
      break;
    case 's': {
      const char *s = va_arg(ap, const char *);
      if (!s) {
        s = "(null)";
      }
      // plain %s: a trace() line of any length
      if (k == 1) {
        put(o, s);
        break;
      }
      spec[k++] = 's';
      spec[k] = 0;
      int m = snprintf(NULL, 0, spec, s);
      char *t = m < (int)sizeof buf ? buf : malloc(m + 1);
      snprintf(t, m + 1, spec, s);
      put(o, t);
      if (t != buf) {
        free(t);
      }
      break;
    }
    case 'p':
      snprintf(buf, sizeof buf, "%p", va_arg(ap, void *));
      put(o, buf);
      break;
    case 'C': {
      unichar u = (unichar)va_arg(ap, int);
      puts16(o, &u, 1);
      break;
    }
    case 'S': {
      const unichar *u = va_arg(ap, const unichar *);
      NSUInteger m = 0;
      if (u) {
        while (u[m]) {
          m++;
        }
      }
      puts16(o, u, m);
      break;
    }
    default: puts16(o, f + i, j - i + 1); break;
    }
    i = j;
    lit = j + 1;
  }
  if (lit < n) {
    puts16(o, f + lit, n - lit);
  }
}
@implementation NSStringImpl (Format)

- (id)initWithFormat:(id)fmt arguments:(va_list)ap {
  fw_format(self, fmt, ap);
  return self;
}

@end

// ---- NSString: the class-cluster front and the methods every string shares
static int lower(unichar c) {
  return (c >= 'A' && c <= 'Z') ? c + 32 : (c >= 0xc0 && c <= 0xde && c != 0xd7) ? c + 32 : c;
}

@implementation NSString

+ (id)alloc {
  return (self == (id)objc_lookUpClass("NSString") || self == (id)objc_lookUpClass("NSMutableString"))
             ? [NSStringImpl alloc]
             : [super alloc];
}

+ (id)string {
  return [[[self alloc] init] autorelease];
}

+ (id)stringWithUTF8String:(const char *)s {
  return [[[self alloc] initWithUTF8String:s] autorelease];
}

+ (id)stringWithCString:(const char *)s encoding:(NSUInteger)e {
  return [[[self alloc] initWithCString:s encoding:e] autorelease];
}

+ (id)stringWithCString:(const char *)s {
  return [[[self alloc] initWithCString:s encoding:NSUTF8StringEncoding] autorelease];
}

+ (id)stringWithCharacters:(const unichar *)c length:(NSUInteger)n {
  return [[[self alloc] initWithCharacters:c length:n] autorelease];
}

+ (id)stringWithString:(id)s {
  return [[[self alloc] initWithString:s] autorelease];
}

+ (id)stringWithCapacity:(NSUInteger)n {
  return [[[self alloc] initWithCapacity:n] autorelease];
}

+ (id)stringWithFormat:(id)fmt, ... {
  va_list ap;
  va_start(ap, fmt);
  id r = [[self alloc] initWithFormat:fmt arguments:ap];
  va_end(ap);
  return [r autorelease];
}

+ (id)stringWithFileSystemRepresentation:(const char *)s length:(NSUInteger)n {
  return [[[self alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding] autorelease];
}

+ (id)stringWithContentsOfFile:(id)path encoding:(NSUInteger)e error:(id *)err {
  id d = [objc_lookUpClass("NSData") dataWithContentsOfFile:path];
  if (!d) {
    if (err) {
      *err = nil;
    }
    return nil;
  }
  return [[[self alloc] initWithData:d encoding:e] autorelease];
}

+ (id)stringWithContentsOfFile:(id)path usedEncoding:(NSUInteger *)e error:(id *)err {
  if (e) {
    *e = NSUTF8StringEncoding;
  }
  return [self stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:err];
}

- (id)description {
  return self;
}

- (NSUInteger)hash {
  NSUInteger n = [self length], h = n;
  unichar t[64];
  const unichar *c = fw_strchars(self, t, 64);
  for (NSUInteger i = 0; i < n; i++) {
    h = h * 31 + c[i];
  }
  return h;
}

- (BOOL)isEqual:(id)o {
  return o == self || ([o isKindOfClass:objc_lookUpClass("NSString")] && [self isEqualToString:o]);
}

- (BOOL)isEqualToString:(id)o {
  if (o == self) {
    return YES;
  }
  if (!o) {
    return NO;
  }
  NSUInteger n = [self length];
  if (n != [o length]) {
    return NO;
  }
  unichar t1[64], t2[64];
  return !memcmp(fw_strchars(self, t1, 64), fw_strchars(o, t2, 64), n * 2);
}

- (NSComparisonResult)compare:(id)o options:(NSUInteger)opt range:(NSRange)r {
  NSUInteger m = fw_strlen(o);
  unichar t1[64], t2[64];
  const unichar *a = fw_strchars(self, t1, 64) + r.location, *b = fw_strchars(o, t2, 64);
  NSUInteger n = r.length;
  for (NSUInteger i = 0; i < n && i < m; i++) {
    if ((opt & NSNumericSearch) && a[i] >= '0' && a[i] <= '9' && b[i] >= '0' && b[i] <= '9') {
      NSUInteger x = i, y = i;
      double va = 0, vb = 0;
      while (x < n && a[x] >= '0' && a[x] <= '9') {
        va = va * 10 + (a[x++] - '0');
      }
      while (y < m && b[y] >= '0' && b[y] <= '9') {
        vb = vb * 10 + (b[y++] - '0');
      }
      if (va != vb) {
        return va < vb ? NSOrderedAscending : NSOrderedDescending;
      }
      if (x != y) {
        return x < y ? NSOrderedAscending : NSOrderedDescending;
      }
      i = x - 1;
      continue;
    }
    int ca = a[i], cb = b[i];
    if (opt & NSCaseInsensitiveSearch) {
      ca = lower(ca);
      cb = lower(cb);
    }
    if (ca != cb) {
      return ca < cb ? NSOrderedAscending : NSOrderedDescending;
    }
  }
  return n == m ? NSOrderedSame : n < m ? NSOrderedAscending : NSOrderedDescending;
}

- (NSComparisonResult)compare:(id)o options:(NSUInteger)opt {
  return [self compare:o options:opt range:(NSRange){0, [self length]}];
}

- (NSComparisonResult)compare:(id)o {
  return [self compare:o options:0];
}

- (NSComparisonResult)caseInsensitiveCompare:(id)o {
  return [self compare:o options:NSCaseInsensitiveSearch];
}

- (NSRange)rangeOfString:(id)s options:(NSUInteger)opt range:(NSRange)r {
  NSUInteger m = fw_strlen(s);
  unichar t1[64], t2[64];
  const unichar *a = fw_strchars(self, t1, 64), *b = fw_strchars(s, t2, 64);
  if (!m || m > r.length) {
    return (NSRange){NSNotFound, 0};
  }
  NSUInteger first = r.location, last = r.location + r.length - m;
  if (opt & NSAnchoredSearch) {
    if (opt & NSBackwardsSearch) {
      first = last;
    } else {
      last = first;
    }
  }
  for (NSUInteger k = 0; k <= last - first; k++) {
    NSUInteger i = (opt & NSBackwardsSearch) ? last - k : first + k, j = 0;
    for (; j < m; j++) {
      int x = a[i + j], y = b[j];
      if (opt & NSCaseInsensitiveSearch) {
        x = lower(x);
        y = lower(y);
      }
      if (x != y) {
        break;
      }
    }
    if (j == m) {
      return (NSRange){i, m};
    }
  }
  return (NSRange){NSNotFound, 0};
}

- (NSRange)rangeOfString:(id)s options:(NSUInteger)opt {
  return [self rangeOfString:s options:opt range:(NSRange){0, [self length]}];
}

- (NSRange)rangeOfString:(id)s {
  return [self rangeOfString:s options:0];
}

- (NSRange)rangeOfCharacterFromSet:(id)set options:(NSUInteger)opt range:(NSRange)r {
  unichar t[64];
  const unichar *a = fw_strchars(self, t, 64);
  for (NSUInteger k = 0; k < r.length; k++) {
    NSUInteger i = (opt & NSBackwardsSearch) ? r.location + r.length - 1 - k : r.location + k;
    if ([set characterIsMember:a[i]]) {
      return (NSRange){i, 1};
    }
  }
  return (NSRange){NSNotFound, 0};
}

- (NSRange)rangeOfCharacterFromSet:(id)set options:(NSUInteger)o {
  return [self rangeOfCharacterFromSet:set options:o range:(NSRange){0, [self length]}];
}

- (NSRange)rangeOfCharacterFromSet:(id)set {
  return [self rangeOfCharacterFromSet:set options:0];
}

- (BOOL)hasPrefix:(id)p {
  NSUInteger m = fw_strlen(p);
  return m && m <= [self length] && [self rangeOfString:p options:NSAnchoredSearch].location == 0;
}

- (BOOL)hasSuffix:(id)p {
  NSUInteger m = fw_strlen(p), n = [self length];
  return m && m <= n && [self rangeOfString:p options:NSAnchoredSearch | NSBackwardsSearch].location == n - m;
}

- (id)substringWithRange:(NSRange)r {
  unichar t[64];
  return fw_strn(fw_strchars(self, t, 64) + r.location, r.length);
}

- (id)substringFromIndex:(NSUInteger)i {
  return [self substringWithRange:(NSRange){i, [self length] - i}];
}

- (id)substringToIndex:(NSUInteger)i {
  return [self substringWithRange:(NSRange){0, i}];
}

- (id)stringByAppendingString:(id)s {
  NSStringImpl *r = [[NSStringImpl alloc] initWithString:self];
  [r appendString:s];
  return [r autorelease];
}

- (id)stringByAppendingFormat:(id)fmt, ... {
  va_list ap;
  va_start(ap, fmt);
  id s = [[NSStringImpl alloc] initWithFormat:fmt arguments:ap];
  va_end(ap);
  id r = [self stringByAppendingString:s];
  [s release];
  return r;
}

- (id)stringByReplacingOccurrencesOfString:(id)a withString:(id)b {
  NSStringImpl *r = [[NSStringImpl alloc] initWithString:self];
  NSUInteger from = 0, la = fw_strlen(a), lb = fw_strlen(b);
  if (!la) {
    return [r autorelease];
  }
  for (;;) {
    NSRange f = [r rangeOfString:a options:0 range:(NSRange){from, [r length] - from}];
    if (f.location == NSNotFound) {
      break;
    }
    [r replaceCharactersInRange:f withString:b];
    from = f.location + lb;
  }
  return [r autorelease];
}

- (id)lowercaseString {
  NSUInteger n = [self length];
  unichar *b = malloc(n * 2 + 2);
  [self getCharacters:b range:(NSRange){0, n}];
  for (NSUInteger i = 0; i < n; i++) {
    b[i] = lower(b[i]);
  }
  id r = fw_strn(b, n);
  free(b);
  return r;
}

- (id)uppercaseString {
  NSUInteger n = [self length];
  unichar *b = malloc(n * 2 + 2);
  [self getCharacters:b range:(NSRange){0, n}];
  for (NSUInteger i = 0; i < n; i++) {
    unichar c = b[i];
    if ((c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7)) {
      b[i] = c - 32;
    }
  }
  id r = fw_strn(b, n);
  free(b);
  return r;
}

- (id)precomposedStringWithCanonicalMapping {
  return [[self copy] autorelease];
}

- (id)componentsSeparatedByString:(id)sep {
  id arr = [objc_lookUpClass("NSMutableArray") array];
  NSUInteger from = 0, n = [self length], m = fw_strlen(sep);
  for (;;) {
    NSRange f = m ? [self rangeOfString:sep options:0 range:(NSRange){from, n - from}]
                  : (NSRange){NSNotFound, 0};
    if (f.location == NSNotFound) {
      [arr addObject:[self substringFromIndex:from]];
      break;
    }
    [arr addObject:[self substringWithRange:(NSRange){from, f.location - from}]];
    from = f.location + m;
  }
  return arr;
}

- (id)stringByTrimmingCharactersInSet:(id)set {
  NSUInteger n = [self length], a = 0, b = n;
  unichar t[64];
  const unichar *c = fw_strchars(self, t, 64);
  while (a < b && [set characterIsMember:c[a]]) {
    a++;
  }
  while (b > a && [set characterIsMember:c[b - 1]]) {
    b--;
  }
  return [self substringWithRange:(NSRange){a, b - a}];
}

- (int)intValue {
  return (int)strtol(fw_utf8(self), 0, 10);
}

- (NSInteger)integerValue {
  return [self intValue];
}

- (long long)longLongValue {
  const char *s = fw_utf8(self);
  while (*s == ' ' || *s == '\t' || *s == '\n') {
    s++;
  }
  int neg = *s == '-';
  if (*s == '-' || *s == '+') {
    s++;
  }
  long long v = 0;
  while (*s >= '0' && *s <= '9') {
    v = v * 10 + (*s++ - '0');
  }
  return neg ? -v : v;
}

- (double)doubleValue {
  return strtod(fw_utf8(self), 0);
}

- (float)floatValue {
  return (float)[self doubleValue];
}

- (BOOL)boolValue {
  const char *s = fw_utf8(self);
  while (*s == ' ') {
    s++;
  }
  return *s == 'Y' || *s == 'y' || *s == 'T' || *s == 't' || (*s >= '1' && *s <= '9');
}

- (const char *)cStringUsingEncoding:(NSUInteger)e {
  if (e == NSUTF8StringEncoding) {
    return [self UTF8String];
  }
  NSUInteger n = [self length];
  char *b = malloc(n + 1);
  unichar t[64];
  const unichar *c = fw_strchars(self, t, 64);
  for (NSUInteger i = 0; i < n; i++) {
    if (c[i] > 0xff && e != NSUTF8StringEncoding) {
      free(b);
      return 0;
    }
    b[i] = (char)c[i];
  }
  b[n] = 0;
  [[[NSData alloc] initWithBytesNoCopy:b length:n + 1 freeWhenDone:YES] autorelease];
  return b;
}

- (const char *)cString {
  return [self UTF8String];
}

- (BOOL)getCString:(char *)buf maxLength:(NSUInteger)max encoding:(NSUInteger)e {
  const char *s = [self cStringUsingEncoding:e];
  if (!s) {
    return NO;
  }
  NSUInteger n = strlen(s);
  if (n + 1 > max) {
    return NO;
  }
  memcpy(buf, s, n + 1);
  return YES;
}

- (BOOL)canBeConvertedToEncoding:(NSUInteger)e {
  return e == NSUTF8StringEncoding || e == NSUnicodeStringEncoding || [self cStringUsingEncoding:e] != 0;
}

- (NSUInteger)lengthOfBytesUsingEncoding:(NSUInteger)e {
  if (e == NSUTF8StringEncoding) {
    unichar t[64];
    return utf16_to8(fw_strchars(self, t, 64), [self length], 0);
  }
  if (e == NSUnicodeStringEncoding || e == NSUTF16LittleEndianStringEncoding ||
      e == NSUTF16BigEndianStringEncoding) {
    return [self length] * 2;
  }
  return [self length];
}

- (id)dataUsingEncoding:(NSUInteger)e allowLossyConversion:(BOOL)l {
  (void)l;
  Class D = objc_lookUpClass("NSData");
  if (e == NSUnicodeStringEncoding || e == NSUTF16LittleEndianStringEncoding) {
    unichar t[64];
    return [D dataWithBytes:fw_strchars(self, t, 64) length:[self length] * 2];
  }
  const char *s = e == NSUTF8StringEncoding ? [self UTF8String] : [self cStringUsingEncoding:e];
  return s ? [D dataWithBytes:s length:strlen(s)] : nil;
}

- (id)dataUsingEncoding:(NSUInteger)e {
  return [self dataUsingEncoding:e allowLossyConversion:NO];
}

- (const char *)fileSystemRepresentation {
  return [self UTF8String];
}

- (BOOL)getFileSystemRepresentation:(char *)b maxLength:(NSUInteger)m {
  return [self getCString:b maxLength:m encoding:NSUTF8StringEncoding];
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [[NSStringImpl alloc] initWithString:self];
}

- (id)mutableCopyWithZone:(void *)z {
  (void)z;
  return [[NSStringImpl alloc] initWithString:self];
}

- (id)stringValue {
  return self;
}

// paths
- (id)pathComponents {
  id arr = [objc_lookUpClass("NSMutableArray") array];
  if ([self hasPrefix:@"/"]) {
    [arr addObject:@"/"];
  }
  for (id c in [self componentsSeparatedByString:@"/"]) {
    if ([c length]) {
      [arr addObject:c];
    }
  }
  return arr;
}

- (id)lastPathComponent {
  NSUInteger n = [self length];
  while (n > 1 && [self characterAtIndex:n - 1] == '/') {
    n--;
  }
  id s = [self substringToIndex:n];
  NSRange r = [s rangeOfString:@"/" options:NSBackwardsSearch];
  return (r.location == NSNotFound || n == 1) ? s : [s substringFromIndex:r.location + 1];
}

- (id)stringByDeletingLastPathComponent {
  NSUInteger n = [self length];
  while (n > 1 && [self characterAtIndex:n - 1] == '/') {
    n--;
  }
  id s = [self substringToIndex:n];
  NSRange r = [s rangeOfString:@"/" options:NSBackwardsSearch];
  if (r.location == NSNotFound) {
    return @"";
  }
  if (r.location == 0) {
    return @"/";
  }
  return [s substringToIndex:r.location];
}

- (id)stringByAppendingPathComponent:(id)c {
  NSUInteger n = [self length];
  if (!n) {
    return [[c copy] autorelease];
  }
  if ([self characterAtIndex:n - 1] == '/') {
    return [self stringByAppendingString:[c hasPrefix:@"/"] ? [c substringFromIndex:1] : c];
  }
  return [self stringByAppendingString:[c hasPrefix:@"/"] ? c : [@"/" stringByAppendingString:c]];
}

- (id)pathExtension {
  id l = [self lastPathComponent];
  NSRange r = [l rangeOfString:@"." options:NSBackwardsSearch];
  return (r.location == NSNotFound || r.location == 0) ? @"" : [l substringFromIndex:r.location + 1];
}

- (id)stringByDeletingPathExtension {
  id l = [self lastPathComponent];
  NSRange r = [l rangeOfString:@"." options:NSBackwardsSearch];
  if (r.location == NSNotFound || r.location == 0) {
    return self;
  }
  return [self substringToIndex:[self length] - ([l length] - r.location)];
}

- (id)stringByAppendingPathExtension:(id)e {
  return [[self stringByAppendingString:@"."] stringByAppendingString:e];
}

- (BOOL)isAbsolutePath {
  return [self hasPrefix:@"/"] || [self hasPrefix:@"~"];
}

- (id)stringByExpandingTildeInPath {
  return [self hasPrefix:@"~"] ? [@"/home" stringByAppendingString:[self substringFromIndex:1]] : self;
}

- (id)stringByStandardizingPath {
  id comps = [self pathComponents];
  id out = [objc_lookUpClass("NSMutableArray") array];
  for (id c in comps) {
    if ([c isEqualToString:@"."]) {
      continue;
    }
    if ([c isEqualToString:@".."] && [out count] && ![[out lastObject] isEqualToString:@"/"]) {
      [out removeLastObject];
      continue;
    }
    [out addObject:c];
  }
  NSStringImpl *r = [[NSStringImpl alloc] init];
  for (NSUInteger i = 0; i < [out count]; i++) {
    id c = [out objectAtIndex:i];
    if (i && !(i == 1 && [[out objectAtIndex:0] isEqualToString:@"/"])) {
      [r appendString:@"/"];
    }
    [r appendString:c];
  }
  return [r autorelease];
}

- (id)stringByResolvingSymlinksInPath {
  return [self stringByStandardizingPath];
}

// percent encoding
static int strchr_(const char *s, int c) {
  for (; *s; s++) {
    if (*s == c) {
      return 1;
    }
  }
  return 0;
}

static int unreserved(unichar c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
         c == '.' || c == '~';
}

static id percentEncode(id self, id allowed) {
  const char *u = [self UTF8String];
  NSStringImpl *r = [[NSStringImpl alloc] init];
  char b[4];
  for (const unsigned char *p = (const unsigned char *)u; *p; p++) {
    BOOL ok = *p < 0x80 && (allowed ? [allowed characterIsMember:*p]
                                    : (unreserved(*p) || strchr_(":/?#[]@!$&'()*+,;=%", *p)));
    if (ok) {
      unichar c = *p;
      puts16(r, &c, 1);
    } else {
      snprintf(b, 4, "%%%02X", *p);
      put(r, b);
    }
  }
  return [r autorelease];
}

- (id)stringByAddingPercentEncodingWithAllowedCharacters:(id)set {
  return percentEncode(self, set);
}

- (id)stringByAddingPercentEscapesUsingEncoding:(NSUInteger)e {
  (void)e;
  return percentEncode(self, nil);
}

- (id)stringByRemovingPercentEncoding {
  const char *u = [self UTF8String];
  size_t n = strlen(u);
  char *o = malloc(n + 1);
  size_t k = 0;
  for (size_t i = 0; i < n; i++) {
    if (u[i] == '%' && i + 2 < n) {
      int h = 0, ok = 1;
      for (int d = 1; d <= 2; d++) {
        char c = u[i + d];
        h <<= 4;
        if (c >= '0' && c <= '9') {
          h |= c - '0';
        } else if ((c | 32) >= 'a' && (c | 32) <= 'f') {
          h |= (c | 32) - 'a' + 10;
        } else {
          ok = 0;
        }
      }
      if (ok) {
        o[k++] = (char)h;
        i += 2;
        continue;
      }
    }
    o[k++] = u[i];
  }
  o[k] = 0;
  id r = fw_str(o);
  free(o);
  return r;
}

- (id)stringByReplacingPercentEscapesUsingEncoding:(NSUInteger)e {
  (void)e;
  return [self stringByRemovingPercentEncoding];
}

- (id)propertyListFromStringsFileFormat {
  UNIMPL("propertyListFromStringsFileFormat");
  return nil;
}

- (void)getCharacters:(unichar *)b {
  [self getCharacters:b range:(NSRange){0, [self length]}];
}

- (BOOL)writeToFile:(id)path atomically:(BOOL)a encoding:(NSUInteger)e error:(id *)err {
  (void)a;
  if (err) {
    *err = nil;
  }
  return [[self dataUsingEncoding:e] writeToFile:path atomically:YES];
}

- (NSUInteger)countByEnumeratingWithState:(void *)s objects:(id *)o count:(NSUInteger)n {
  (void)s;
  (void)o;
  (void)n;
  return 0;
}

@end

@implementation NSMutableString

+ (id)alloc {
  return self == (id)objc_lookUpClass("NSMutableString") ? [NSStringImpl alloc] : [super alloc];
}

@end
