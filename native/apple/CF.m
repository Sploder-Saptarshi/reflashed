// CoreFoundation over the Foundation classes (toll-free: a CFStringRef is an NSString, and so on).
#include "fw.h"

typedef const void *CFTypeRef;
typedef id CFStringRef, CFMutableStringRef, CFArrayRef, CFDictionaryRef, CFDataRef, CFNumberRef, CFLocaleRef,
    CFURLRef, CFTimeZoneRef;
typedef int CFIndex;
typedef unsigned CFStringEncoding;
typedef double CFAbsoluteTime;

typedef struct {
  CFIndex location, length;
} CFRange;

enum {
  kCFStringEncodingMacRoman = 0,
  kCFStringEncodingWindowsLatin1 = 0x0500,
  kCFStringEncodingISOLatin1 = 0x0201,
  kCFStringEncodingASCII = 0x0600,
  kCFStringEncodingUTF8 = 0x08000100,
  kCFStringEncodingUnicode = 0x0100,
  kCFStringEncodingUTF16LE = 0x14000100,
  kCFStringEncodingUTF16BE = 0x10000100,
  kCFStringEncodingShiftJIS = 0x0A01,
  kCFStringEncodingGB_18030_2000 = 0x0632,
  kCFStringEncodingBig5 = 0x0A03,
  kCFStringEncodingEUC_KR = 0x0940,
  kCFStringEncodingDOSJapanese = 0x0420,
  kCFStringEncodingWindowsLatin2 = 0x0501,
  kCFStringEncodingNonLossyASCII = 0x0BFF
};
@interface NSObject (CFUse)
- (id)initWithBytes:(const void *)b length:(NSUInteger)n encoding:(NSUInteger)e;
- (void)replaceCharactersInRange:(NSRange)r withString:(id)s;
- (id)lowercaseString;
- (id)uppercaseString;
- (id)localeIdentifier;
+ (id)currentLocale;
+ (id)localeWithLocaleIdentifier:(id)i;
+ (id)numberWithLongLong:(long long)v;
+ (id)numberWithDouble:(double)v;
+ (id)numberWithBool:(BOOL)v;
- (id)initWithCharacters:(const unichar *)c length:(NSUInteger)n;
+ (id)URLWithString:(id)s;
+ (id)fileURLWithPath:(id)p;
+ (id)URLWithString:(id)s relativeToURL:(id)b;
- (id)host;
- (id)port;
- (id)stringByAddingPercentEncodingWithAllowedCharacters:(id)set;
+ (id)characterSetWithCharactersInString:(id)s;
- (id)invertedSet;
- (const char *)objCType;
- (id)initWithUTF8String:(const char *)s;
@end

// ---- memory and types
id CFRetain(id o) {
  return [o retain];
}

void CFRelease(id o) {
  [o release];
}

id CFAutorelease(id o) {
  return [o autorelease];
}

CFIndex CFGetRetainCount(id o) {
  return (CFIndex)[o retainCount];
}

void *CFAllocatorGetDefault(void) {
  return 0;
}

void *kCFAllocatorDefault = 0, *kCFAllocatorNull = 0, *kCFAllocatorSystemDefault = 0, *kCFAllocatorMalloc = 0;
id kCFBooleanTrue, kCFBooleanFalse, kCFNull;
const double kCFAbsoluteTimeIntervalSince1970 = 978307200.0;

__attribute__((constructor(103))) static void cf_init(void) {
  kCFBooleanTrue = [[NSNumber numberWithBool:YES] retain];
  kCFBooleanFalse = [[NSNumber numberWithBool:NO] retain];
  kCFNull = [objc_lookUpClass("NSNull") performSelector:@selector(null)];
}

enum {
  T_STRING = 7,
  T_DICT = 18,
  T_ARRAY = 19,
  T_DATA = 20,
  T_BOOL = 21,
  T_NUMBER = 22,
  T_DATE = 42,
  T_URL = 29,
  T_LOCALE = 41,
  T_TZ = 43,
  T_HTTP = 51,
  T_OTHER = 1
};

unsigned long CFStringGetTypeID(void) {
  return T_STRING;
}

unsigned long CFDictionaryGetTypeID(void) {
  return T_DICT;
}

unsigned long CFArrayGetTypeID(void) {
  return T_ARRAY;
}

unsigned long CFDataGetTypeID(void) {
  return T_DATA;
}

unsigned long CFBooleanGetTypeID(void) {
  return T_BOOL;
}

unsigned long CFNumberGetTypeID(void) {
  return T_NUMBER;
}

unsigned long CFDateGetTypeID(void) {
  return T_DATE;
}

unsigned long CFURLGetTypeID(void) {
  return T_URL;
}

unsigned long CFHTTPMessageGetTypeID(void) {
  return T_HTTP;
}

unsigned long CFGetTypeID(id o) {
  if ([o isKindOfClass:objc_lookUpClass("NSString")]) {
    return T_STRING;
  }
  if ([o isKindOfClass:objc_lookUpClass("NSNumber")]) {
    return (o == kCFBooleanTrue || o == kCFBooleanFalse || !strcmp([o objCType], "c")) ? T_BOOL : T_NUMBER;
  }
  if ([o isKindOfClass:objc_lookUpClass("NSDictionary")]) {
    return T_DICT;
  }
  if ([o isKindOfClass:objc_lookUpClass("NSArray")]) {
    return T_ARRAY;
  }
  if ([o isKindOfClass:objc_lookUpClass("NSData")]) {
    return T_DATA;
  }
  if ([o isKindOfClass:objc_lookUpClass("NSDate")]) {
    return T_DATE;
  }
  if ([o isKindOfClass:objc_lookUpClass("NSURL")]) {
    return T_URL;
  }
  if ([o isKindOfClass:objc_lookUpClass("NSLocale")]) {
    return T_LOCALE;
  }
  if ([o isKindOfClass:objc_lookUpClass("FWHTTPMessage")]) {
    return T_HTTP;
  }
  return T_OTHER;
}

BOOL CFEqual(id a, id b) {
  return a == b || [a isEqual:b];
}

CFIndex CFHash(id a) {
  return (CFIndex)[a hash];
}

id CFCopyDescription(id a) {
  return [[a description] retain];
}

// ---- strings
// code pages Core Foundation has names for here; every other one the browser knows is 0x40000000 | code page
static const struct {
  CFStringEncoding e;
  unsigned cp;
} kPages[] = {{kCFStringEncodingDOSJapanese, 932},     {kCFStringEncodingShiftJIS, 932},
              {kCFStringEncodingGB_18030_2000, 54936}, {kCFStringEncodingBig5, 950},
              {kCFStringEncodingEUC_KR, 949},          {kCFStringEncodingWindowsLatin2, 1250}};

static unsigned codepage(CFStringEncoding e) {
  for (unsigned i = 0; i < sizeof kPages / sizeof *kPages; i++) {
    if (kPages[i].e == e) {
      return kPages[i].cp;
    }
  }
  return (e >> 28) == 4 ? e & 0xfffffff : 0;
}

// src/player/host/language/code-pages.ts
int host_decode(unsigned cp, const void *b, int n, unichar *out, int max);
int host_encode(unsigned cp, const unichar *c, int n, int loss, unsigned char *out, int max);

static NSUInteger nsenc(CFStringEncoding e) {
  switch (e) {
  case kCFStringEncodingUTF8: return 4;
  case kCFStringEncodingASCII: return 1;
  case kCFStringEncodingISOLatin1: return 5;
  case kCFStringEncodingWindowsLatin1: return 12;
  case kCFStringEncodingMacRoman: return 30;
  case kCFStringEncodingUnicode: return 10;
  case kCFStringEncodingUTF16LE: return 0x94000100;
  case kCFStringEncodingUTF16BE: return 0x90000100;
  }
  return codepage(e) ? 0x40000000 | codepage(e) : 0;
}

CFStringRef CFStringCreateWithCString(void *al, const char *s, CFStringEncoding e) {
  (void)al;
  NSUInteger n = nsenc(e);
  return s ? [[NSString alloc] initWithBytes:s length:strlen(s) encoding:n ? n : 4] : nil;
}

CFStringRef CFStringCreateWithBytes(void *al, const void *b, CFIndex n, CFStringEncoding e, BOOL bom) {
  (void)al;
  (void)bom;
  NSUInteger k = nsenc(e);
  return [[NSString alloc] initWithBytes:b length:n encoding:k ? k : 4];
}

CFStringRef CFStringCreateWithCharacters(void *al, const unichar *c, CFIndex n) {
  (void)al;
  return [[NSString alloc] initWithCharacters:c length:n];
}

CFStringRef CFStringCreateCopy(void *al, CFStringRef s) {
  (void)al;
  return [s copy];
}

CFMutableStringRef CFStringCreateMutable(void *al, CFIndex max) {
  (void)al;
  (void)max;
  return [[NSMutableString alloc] init];
}

CFMutableStringRef CFStringCreateMutableCopy(void *al, CFIndex max, CFStringRef s) {
  (void)al;
  (void)max;
  return [s mutableCopy];
}

CFIndex CFStringGetLength(CFStringRef s) {
  return (CFIndex)[s length];
}

unichar CFStringGetCharacterAtIndex(CFStringRef s, CFIndex i) {
  return [s characterAtIndex:i];
}

void CFStringGetCharacters(CFStringRef s, CFRange r, unichar *b) {
  [s getCharacters:b range:(NSRange){r.location, r.length}];
}

// allowed by the API: callers fall back
const char *CFStringGetCStringPtr(CFStringRef s, CFStringEncoding e) {
  (void)s;
  (void)e;
  return 0;
}

const unichar *CFStringGetCharactersPtr(CFStringRef s) {
  (void)s;
  return 0;
}

// as on Windows
CFStringEncoding CFStringGetSystemEncoding(void) {
  return kCFStringEncodingWindowsLatin1;
}

CFIndex CFStringGetMaximumSizeForEncoding(CFIndex n, CFStringEncoding e) {
  return e == kCFStringEncodingUTF8 ? n * 3
         : (e == kCFStringEncodingUnicode || e == kCFStringEncodingUTF16LE || e == kCFStringEncodingUTF16BE)
             ? n * 2
             : n;
}

BOOL CFStringGetCString(CFStringRef s, char *buf, CFIndex size, CFStringEncoding e) {
  if (!s || size <= 0) {
    return NO;
  }
  NSUInteger k = nsenc(e);
  const char *c = [s cStringUsingEncoding:k ? k : 4];
  if (!c) {
    return NO;
  }
  size_t n = strlen(c);
  if ((CFIndex)n + 1 > size) {
    return NO;
  }
  memcpy(buf, c, n + 1);
  return YES;
}

// encode a range into buf; returns characters converted, *used bytes
CFIndex CFStringGetBytes(CFStringRef s, CFRange r, CFStringEncoding e, unsigned char lossByte, BOOL extRep,
                         unsigned char *buf, CFIndex max, CFIndex *used) {
  (void)extRep;
  unichar tmp[64];
  const unichar *c = fw_strchars(s, tmp, 64) + r.location;
  CFIndex k = 0, i = 0;
  // MacRoman: the player's "system code page"
  unsigned cp = e == kCFStringEncodingWindowsLatin1 || e == kCFStringEncodingMacRoman ? 1252 : codepage(e);
  if (cp) {
    while (i < r.length && c[i] < 0x80) {
      i++;
    }
    if (i < r.length || (cp >= 50000 && cp < 52000)) {
      int n = host_encode(cp, c, r.length, lossByte, buf, buf ? max : 0);
      if (n >= 0) {
        if (used) {
          *used = n;
        }
        return r.length;
      }
    }
    i = 0;
  }
  for (; i < r.length; i++) {
    unsigned u = c[i];
    unsigned char o[4];
    int n = 0;
    if (e == kCFStringEncodingUTF8) {
      if (u >= 0xd800 && u < 0xdc00 && i + 1 < r.length) {
        u = 0x10000 + ((u - 0xd800) << 10) + (c[i + 1] - 0xdc00);
      }
      if (u < 0x80) {
        o[n++] = u;
      } else if (u < 0x800) {
        o[n++] = 0xc0 | (u >> 6);
        o[n++] = 0x80 | (u & 63);
      } else if (u < 0x10000) {
        o[n++] = 0xe0 | (u >> 12);
        o[n++] = 0x80 | ((u >> 6) & 63);
        o[n++] = 0x80 | (u & 63);
      } else {
        o[n++] = 0xf0 | (u >> 18);
        o[n++] = 0x80 | ((u >> 12) & 63);
        o[n++] = 0x80 | ((u >> 6) & 63);
        o[n++] = 0x80 | (u & 63);
      }
    } else if (e == kCFStringEncodingUnicode || e == kCFStringEncodingUTF16LE) {
      o[n++] = u & 255;
      o[n++] = u >> 8;
    } else if (e == kCFStringEncodingUTF16BE) {
      o[n++] = u >> 8;
      o[n++] = u & 255;
    } else {
      unsigned lim = e == kCFStringEncodingASCII ? 0x80 : 0x100;
      if (u < lim) {
        o[n++] = u;
      } else if (lossByte) {
        o[n++] = lossByte;
      } else {
        break;
      }
    }
    if (buf && k + n > max) {
      break;
    }
    if (buf) {
      memcpy(buf + k, o, n);
    }
    k += n;
    if (u >= 0x10000) {
      i++;
    }
  }
  if (used) {
    *used = k;
  }
  return i;
}

void CFStringAppend(CFMutableStringRef s, CFStringRef a) {
  [s appendString:a];
}

void CFStringAppendCString(CFMutableStringRef s, const char *c, CFStringEncoding e) {
  id t = CFStringCreateWithCString(0, c, e);
  [s appendString:t];
  [t release];
}

void CFStringAppendCharacters(CFMutableStringRef s, const unichar *c, CFIndex n) {
  id t = [[NSString alloc] initWithCharacters:c length:n];
  [s appendString:t];
  [t release];
}

void CFStringLowercase(CFMutableStringRef s, CFLocaleRef l) {
  (void)l;
  [s setString:[s lowercaseString]];
}

void CFStringUppercase(CFMutableStringRef s, CFLocaleRef l) {
  (void)l;
  [s setString:[s uppercaseString]];
}

// strings are kept as given: composed input stays composed
void CFStringNormalize(CFMutableStringRef s, int form) {
  (void)s;
  (void)form;
}

int CFStringCompare(CFStringRef a, CFStringRef b, unsigned opts) {
  return [a compare:b options:(opts & 1) | ((opts & 64) ? 64 : 0)];
}

// src/player/host/language/locale.ts: Intl.Collator
int host_collate(const unichar *a, int an, const unichar *b, int bn, unsigned opts, const char *locale);
CFStringRef CFLocaleGetIdentifier(CFLocaleRef l);

int CFStringCompareWithOptionsAndLocale(CFStringRef a, CFStringRef b, CFRange r, unsigned opts,
                                        CFLocaleRef l) {
  // 32: kCFCompareLocalized
  if (!(opts & 32)) {
    return [a compare:b options:(opts & 1) | ((opts & 64) ? 64 : 0) range:(NSRange){r.location, r.length}];
  }
  unichar t1[64], t2[64];
  return host_collate(fw_strchars(a, t1, 64) + r.location, r.length, fw_strchars(b, t2, 64), fw_strlen(b),
                      opts, l ? [CFLocaleGetIdentifier(l) UTF8String] : "en-US");
}

BOOL CFStringHasPrefix(CFStringRef s, CFStringRef p) {
  return [s hasPrefix:p];
}

unsigned CFStringConvertEncodingToWindowsCodepage(CFStringEncoding e) {
  switch (e) {
  case kCFStringEncodingUTF8: return 65001;
  case kCFStringEncodingWindowsLatin1: return 1252;
  case kCFStringEncodingISOLatin1: return 28591;
  case kCFStringEncodingASCII: return 20127;
  case kCFStringEncodingMacRoman: return 10000;
  }
  return codepage(e) ? codepage(e) : 65001;
}

CFStringEncoding CFStringConvertWindowsCodepageToEncoding(unsigned cp) {
  switch (cp) {
  case 65001: return kCFStringEncodingUTF8;
  case 1252: return kCFStringEncodingWindowsLatin1;
  case 28591: return kCFStringEncodingISOLatin1;
  case 20127: return kCFStringEncodingASCII;
  }
  for (unsigned i = 0; i < sizeof kPages / sizeof *kPages; i++) {
    if (kPages[i].cp == cp) {
      return kPages[i].e;
    }
  }
  // kCFStringEncodingInvalidId
  return host_decode(cp, "", 0, 0, 0) == 0 ? 0x40000000 | cp : 0xffffffffu;
}

CFStringRef __CFStringMakeConstantString(const char *s) {
  return [[NSString alloc] initWithUTF8String:s];
}

// ---- data, numbers, booleans
CFDataRef CFDataCreate(void *al, const unsigned char *b, CFIndex n) {
  (void)al;
  return [[NSData alloc] initWithBytes:b length:n];
}

CFDataRef CFDataCreateCopy(void *al, CFDataRef d) {
  (void)al;
  return [d copy];
}

const unsigned char *CFDataGetBytePtr(CFDataRef d) {
  return [d bytes];
}

CFIndex CFDataGetLength(CFDataRef d) {
  return (CFIndex)[d length];
}

BOOL CFBooleanGetValue(id b) {
  return [b boolValue];
}

CFNumberRef CFNumberCreate(void *al, int type, const void *v) {
  (void)al;
  switch (type) {
  case 1:
  case 7: return [[NSNumber numberWithLongLong:*(const signed char *)v] retain];
  case 2:
  case 8: return [[NSNumber numberWithLongLong:*(const short *)v] retain];
  case 3:
  case 9:
  case 10:
  case 14:
  case 15: return [[NSNumber numberWithLongLong:*(const int *)v] retain];
  case 4:
  case 11: return [[NSNumber numberWithLongLong:*(const long long *)v] retain];
  case 5:
  case 12:
  case 16: return [[NSNumber numberWithDouble:*(const float *)v] retain];
  case 6:
  case 13: return [[NSNumber numberWithDouble:*(const double *)v] retain];
  }
  return nil;
}

BOOL CFNumberGetValue(CFNumberRef n, int type, void *out) {
  switch (type) {
  case 1:
  case 7: *(signed char *)out = (signed char)[n longLongValue]; break;
  case 2:
  case 8: *(short *)out = (short)[n longLongValue]; break;
  case 3:
  case 9:
  case 10:
  case 14:
  case 15: *(int *)out = (int)[n longLongValue]; break;
  case 4:
  case 11: *(long long *)out = [n longLongValue]; break;
  case 5:
  case 12:
  case 16: *(float *)out = (float)[n doubleValue]; break;
  case 6:
  case 13: *(double *)out = [n doubleValue]; break;
  default: return NO;
  }
  return YES;
}

BOOL CFNumberIsFloatType(CFNumberRef n) {
  const char *t = [n objCType];
  return t[0] == 'd' || t[0] == 'f';
}

// ---- arrays and dictionaries
CFIndex CFArrayGetCount(CFArrayRef a) {
  return (CFIndex)[a count];
}

const void *CFArrayGetValueAtIndex(CFArrayRef a, CFIndex i) {
  return [a objectAtIndex:i];
}

CFArrayRef CFArrayCreate(void *al, const void **v, CFIndex n, const void *cb) {
  (void)al;
  (void)cb;
  return [[NSArray alloc] initWithObjects:(const id *)v count:n];
}

id CFArrayCreateMutable(void *al, CFIndex n, const void *cb) {
  (void)al;
  (void)n;
  (void)cb;
  return [[NSMutableArray alloc] init];
}

void CFArrayAppendValue(id a, const void *v) {
  [a addObject:(id)v];
}

const void *CFDictionaryGetValue(CFDictionaryRef d, const void *k) {
  return [d objectForKey:(id)k];
}

BOOL CFDictionaryGetValueIfPresent(CFDictionaryRef d, const void *k, const void **v) {
  id o = [d objectForKey:(id)k];
  if (v) {
    *v = o;
  }
  return o != nil;
}

CFIndex CFDictionaryGetCount(CFDictionaryRef d) {
  return (CFIndex)[d count];
}

CFIndex CFDictionaryGetCountOfKey(CFDictionaryRef d, const void *k) {
  return [d objectForKey:(id)k] ? 1 : 0;
}

void CFDictionaryApplyFunction(CFDictionaryRef d, void (*fn)(const void *, const void *, void *), void *ctx) {
  for (id k in [d allKeys]) {
    fn(k, [d objectForKey:k], ctx);
  }
}

id CFDictionaryCreateMutable(void *al, CFIndex n, const void *kcb, const void *vcb) {
  (void)al;
  (void)n;
  (void)kcb;
  (void)vcb;
  return [[NSMutableDictionary alloc] init];
}

CFDictionaryRef CFDictionaryCreate(void *al, const void **k, const void **v, CFIndex n, const void *kcb,
                                   const void *vcb) {
  (void)al;
  (void)kcb;
  (void)vcb;
  return [[NSDictionary alloc] initWithObjects:(const id *)v forKeys:(const id *)k count:n];
}

void CFDictionarySetValue(id d, const void *k, const void *v) {
  [d setObject:(id)v forKey:(id)k];
}

void CFDictionaryRemoveValue(id d, const void *k) {
  [d removeObjectForKey:(id)k];
}

char kCFTypeDictionaryKeyCallBacks[24], kCFTypeDictionaryValueCallBacks[20], kCFTypeArrayCallBacks[20],
    kCFCopyStringDictionaryKeyCallBacks[24];

// ---- time, time zones, calendars, locales
CFAbsoluteTime CFAbsoluteTimeGetCurrent(void) {
  return host_date() / 1000.0 - kCFAbsoluteTimeIntervalSince1970;
}

double host_tz_offset(double ms);  // seconds east of GMT at that time (host's time zone)
int host_tz_dst(double ms);
@interface FWTimeZone : NSObject {
@public
  double _fixed;
  BOOL _isFixed;
}
@end
@implementation FWTimeZone

- (id)copyWithZone:(void *)z {
  (void)z;
  return [self retain];
}

@end

CFTimeZoneRef CFTimeZoneCopyDefault(void) {
  return [[FWTimeZone alloc] init];
}

CFTimeZoneRef CFTimeZoneCopySystem(void) {
  return [[FWTimeZone alloc] init];
}

CFTimeZoneRef CFTimeZoneCreateWithTimeIntervalFromGMT(void *al, double secs) {
  (void)al;
  FWTimeZone *z = [[FWTimeZone alloc] init];
  z->_fixed = secs;
  z->_isFixed = YES;
  return z;
}

double CFTimeZoneGetSecondsFromGMT(CFTimeZoneRef z, CFAbsoluteTime t) {
  FWTimeZone *tz = (FWTimeZone *)z;
  return tz && tz->_isFixed ? tz->_fixed : host_tz_offset((t + kCFAbsoluteTimeIntervalSince1970) * 1000);
}

BOOL CFTimeZoneIsDaylightSavingTime(CFTimeZoneRef z, CFAbsoluteTime t) {
  FWTimeZone *tz = (FWTimeZone *)z;
  return tz && tz->_isFixed ? NO : host_tz_dst((t + kCFAbsoluteTimeIntervalSince1970) * 1000);
}

@interface FWCalendar : NSObject {
@public
  id _tz;
}
@end
@implementation FWCalendar

- (void)dealloc {
  [_tz release];
  [super dealloc];
}

@end
id kCFGregorianCalendar = @"gregorian";

id CFCalendarCreateWithIdentifier(void *al, id ident) {
  (void)al;
  (void)ident;
  return [[FWCalendar alloc] init];
}

void CFCalendarSetTimeZone(id c, id tz) {
  [tz retain];
  [((FWCalendar *)c)->_tz release];
  ((FWCalendar *)c)->_tz = tz;
}

CFIndex CFCalendarGetFirstWeekday(id c) {
  (void)c;
  return 1;
}

static long days_from_civil(long y, unsigned m, unsigned d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (long)doe - 719468;
}

// components string like "yMdHms"; varargs are ints
BOOL CFCalendarComposeAbsoluteTime(id cal, CFAbsoluteTime *at, const char *desc, ...) {
  va_list ap;
  va_start(ap, desc);
  int y = 2001, mo = 1, d = 1, h = 0, mi = 0, s = 0;
  for (const char *p = desc; *p; p++) {
    int v = va_arg(ap, int);
    switch (*p) {
    case 'y': y = v; break;
    case 'M': mo = v; break;
    case 'd': d = v; break;
    case 'H': h = v; break;
    case 'm': mi = v; break;
    case 's': s = v; break;
    }
  }
  va_end(ap);
  double secs = days_from_civil(y, mo, d) * 86400.0 + h * 3600 + mi * 60 + s -
                kCFAbsoluteTimeIntervalSince1970;
  id tz = ((FWCalendar *)cal)->_tz;
  secs -= CFTimeZoneGetSecondsFromGMT(tz, secs);
  *at = secs;
  return YES;
}

CFLocaleRef CFLocaleCopyCurrent(void) {
  return [[objc_lookUpClass("NSLocale") currentLocale] retain];
}

CFLocaleRef CFLocaleCreate(void *al, CFStringRef ident) {
  (void)al;
  return [[objc_lookUpClass("NSLocale") localeWithLocaleIdentifier:ident] retain];
}

CFLocaleRef CFLocaleCreateCopy(void *al, CFLocaleRef l) {
  (void)al;
  return [l retain];
}

CFStringRef CFLocaleGetIdentifier(CFLocaleRef l) {
  return [l localeIdentifier];
}

CFArrayRef CFLocaleCopyAvailableLocaleIdentifiers(void) {
  return [[NSArray arrayWithObjects:@"en_US", @"en_GB", @"fr_FR", @"de_DE", @"es_ES", @"it_IT", @"ja_JP",
                                    @"ko_KR", @"zh_CN", @"zh_TW", @"pt_BR", @"ru_RU", @"nl_NL", @"sv_SE",
                                    @"pl_PL", @"tr_TR", @"cs_CZ", @"da_DK", @"fi_FI", @"nb_NO", nil] retain];
}

CFStringRef CFLocaleCreateCanonicalLocaleIdentifierFromString(void *al, CFStringRef s) {
  (void)al;
  return [[s stringByReplacingOccurrencesOfString:@"-" withString:@"_"] retain];
}

// ---- date and number formatters (the properties AIR's globalization code reads). They answer with what
// Windows' regional settings hold, as Flash Player's do there (long and medium dates are the long date, two
// decimals, trailing zeros kept) src/player/host/language/locale.ts localeInfo(): the browser's Intl
void host_locale_info(const char *locale, char *buf, int n);

enum {
  LI_DEC,
  LI_GROUP,
  LI_CUR,
  LI_SYM,
  LI_PRE,
  LI_SUF,
  LI_NPRE,
  LI_NSUF,
  LI_LONGDATE,
  LI_SHORTDATE,
  LI_LONGTIME,
  LI_SHORTTIME,
  LI_AM,
  LI_PM,
  LI_FIRSTDAY,
  LI_CURDIGITS,
  LI_MONTHS,
  LI_SMONTHS,
  LI_DAYS,
  LI_SDAYS,
  LI_NDAYS
};

static id locale_info(id locale) {
  char b[4096];
  host_locale_info(locale ? [[locale localeIdentifier] UTF8String] : "en-US", b, sizeof b);
  return [[fw_str(b) componentsSeparatedByString:@"\x01"] retain];
}

#define INFO(f, i) [((FWFormatter *)(f))->_info objectAtIndex:(i)]
@interface FWFormatter : NSObject {
@public
  id _locale, _props, _format, _info;
  int _style;
}
@end
@implementation FWFormatter

- (void)dealloc {
  [_locale release];
  [_info release];
  [_props release];
  [_format release];
  [super dealloc];
}

@end
id kCFDateFormatterCalendar = @"kCFDateFormatterCalendar",
   kCFDateFormatterTimeZone = @"kCFDateFormatterTimeZone";
id kCFDateFormatterMonthSymbols = @"kCFDateFormatterMonthSymbols",
   kCFDateFormatterShortMonthSymbols = @"kCFDateFormatterShortMonthSymbols";
id kCFDateFormatterWeekdaySymbols = @"kCFDateFormatterWeekdaySymbols",
   kCFDateFormatterShortWeekdaySymbols = @"kCFDateFormatterShortWeekdaySymbols";
id kCFDateFormatterStandaloneMonthSymbols = @"kCFDateFormatterStandaloneMonthSymbols",
   kCFDateFormatterVeryShortStandaloneWeekdaySymbols = @"kCFDateFormatterVeryShortStandaloneWeekdaySymbols";

id CFDateFormatterCreate(void *al, id locale, int dateStyle, int timeStyle) {
  (void)al;
  FWFormatter *f = [[FWFormatter alloc] init];
  f->_locale = [locale retain];
  f->_props = [[NSMutableDictionary alloc] init];
  f->_style = dateStyle * 8 + timeStyle;
  f->_info = locale_info(locale);
  id d = !dateStyle ? @"" : INFO(f, dateStyle == 1 ? LI_SHORTDATE : LI_LONGDATE),
     t = !timeStyle ? @"" : INFO(f, timeStyle == 1 ? LI_SHORTTIME : LI_LONGTIME);
  f->_format = [[NSString stringWithFormat:@"%@%@%@", d, dateStyle && timeStyle ? @" " : @"", t] retain];
  return f;
}

void CFDateFormatterSetFormat(id f, id fmt) {
  [fmt retain];
  [((FWFormatter *)f)->_format release];
  ((FWFormatter *)f)->_format = fmt;
}

id CFDateFormatterGetFormat(id f) {
  return ((FWFormatter *)f)->_format;
}

void CFDateFormatterSetProperty(id f, id k, id v) {
  if (v) {
    [((FWFormatter *)f)->_props setObject:v forKey:k];
  }
}

id CFDateFormatterCopyProperty(id f, id k) {
  id v = [((FWFormatter *)f)->_props objectForKey:k];
  if (v) {
    return [v retain];
  }
  if ([k isEqual:kCFDateFormatterMonthSymbols] || [k isEqual:kCFDateFormatterStandaloneMonthSymbols]) {
    return [[INFO(f, LI_MONTHS) componentsSeparatedByString:@"|"] retain];
  }
  if ([k isEqual:kCFDateFormatterShortMonthSymbols]) {
    return [[INFO(f, LI_SMONTHS) componentsSeparatedByString:@"|"] retain];
  }
  if ([k isEqual:kCFDateFormatterWeekdaySymbols]) {
    return [[INFO(f, LI_DAYS) componentsSeparatedByString:@"|"] retain];
  }
  if ([k isEqual:kCFDateFormatterShortWeekdaySymbols]) {
    return [[INFO(f, LI_SDAYS) componentsSeparatedByString:@"|"] retain];
  }
  if ([k isEqual:kCFDateFormatterVeryShortStandaloneWeekdaySymbols]) {
    return [[INFO(f, LI_NDAYS) componentsSeparatedByString:@"|"] retain];
  }
  if ([k isEqual:kCFDateFormatterTimeZone]) {
    return CFTimeZoneCopyDefault();
  }
  if ([k isEqual:kCFDateFormatterCalendar]) {
    return CFCalendarCreateWithIdentifier(0, kCFGregorianCalendar);
  }
  return nil;
}

static int abs_(int v) {
  return v < 0 ? -v : v;
}

// formats with the ICU-style pattern subset AIR's DateTimeFormatter emits
id CFDateFormatterCreateStringWithAbsoluteTime(void *al, id f, CFAbsoluteTime t) {
  (void)al;
  FWFormatter *fm = (FWFormatter *)f;
  id tz = [fm->_props objectForKey:kCFDateFormatterTimeZone];
  double local = t + kCFAbsoluteTimeIntervalSince1970 + CFTimeZoneGetSecondsFromGMT(tz, t);
  long days = (long)(local >= 0 ? local / 86400 : (local - 86399) / 86400);
  double sod = local - days * 86400.0;
  long z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
  unsigned doe = (unsigned)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  long y = (long)yoe + era * 400;
  unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153,
           d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
  if (m <= 2) {
    y++;
  }
  int H = (int)(sod / 3600), M = (int)(sod / 60) % 60, S = (int)sod % 60, wd = (int)((days % 7 + 11) % 7);
  id months = [CFDateFormatterCopyProperty(f, kCFDateFormatterMonthSymbols) autorelease],
     smonths = [CFDateFormatterCopyProperty(f, kCFDateFormatterShortMonthSymbols) autorelease];
  id wds = [CFDateFormatterCopyProperty(f, kCFDateFormatterWeekdaySymbols) autorelease],
     swds = [CFDateFormatterCopyProperty(f, kCFDateFormatterShortWeekdaySymbols) autorelease];
  id out = [NSMutableString string];
  id fmt = fm->_format;
  NSUInteger n = [fmt length];
  for (NSUInteger i = 0; i < n;) {
    unichar c = [fmt characterAtIndex:i];
    NSUInteger j = i;
    while (j < n && [fmt characterAtIndex:j] == c) {
      j++;
    }
    NSUInteger cnt = j - i;
    if (c == '\'') {
      NSUInteger k = i + 1;
      while (k < n && [fmt characterAtIndex:k] != '\'') {
        k++;
      }
      [out appendString:[fmt substringWithRange:(NSRange){i + 1, k - i - 1}]];
      i = k + 1;
      continue;
    }
    switch (c) {
    case 'y':
      if (cnt == 2) {
        [out appendFormat:@"%02ld", y % 100];
      } else {
        [out appendFormat:@"%ld", y];
      }
      break;
    case 'M':
    case 'L':
      if (cnt >= 4) {
        [out appendString:[months objectAtIndex:m - 1]];
      } else if (cnt == 3) {
        [out appendString:[smonths objectAtIndex:m - 1]];
      } else {
        [out appendFormat:cnt == 2 ? @"%02u" : @"%u", m];
      }
      break;
    case 'd': [out appendFormat:cnt == 2 ? @"%02u" : @"%u", d]; break;
    case 'E':
    case 'c': [out appendString:cnt >= 4 ? [wds objectAtIndex:wd] : [swds objectAtIndex:wd]]; break;
    case 'H': [out appendFormat:cnt == 2 ? @"%02d" : @"%d", H]; break;
    case 'h': {
      int hh = H % 12 ? H % 12 : 12;
      [out appendFormat:cnt == 2 ? @"%02d" : @"%d", hh];
      break;
    }
    case 'm': [out appendFormat:cnt == 2 ? @"%02d" : @"%d", M]; break;
    case 's': [out appendFormat:cnt == 2 ? @"%02d" : @"%d", S]; break;
    case 'a': [out appendString:INFO(f, H < 12 ? LI_AM : LI_PM)]; break;
    case 'z':
    case 'Z': {
      int off = (int)CFTimeZoneGetSecondsFromGMT(tz, t) / 60;
      [out appendFormat:@"GMT%c%02d:%02d", off < 0 ? '-' : '+', abs_(off) / 60, abs_(off) % 60];
      break;
    }
    default: [out appendString:[fmt substringWithRange:(NSRange){i, cnt}]]; break;
    }
    i = j;
  }
  return [out retain];
}

id kCFNumberFormatterCurrencyCode = @"kCFNumberFormatterCurrencyCode",
   kCFNumberFormatterCurrencyDecimalSeparator = @"kCFNumberFormatterCurrencyDecimalSeparator",
   kCFNumberFormatterCurrencyGroupingSeparator = @"kCFNumberFormatterCurrencyGroupingSeparator",
   kCFNumberFormatterCurrencySymbol = @"kCFNumberFormatterCurrencySymbol",
   kCFNumberFormatterDecimalSeparator = @"kCFNumberFormatterDecimalSeparator",
   kCFNumberFormatterGroupingSeparator = @"kCFNumberFormatterGroupingSeparator",
   kCFNumberFormatterGroupingSize = @"kCFNumberFormatterGroupingSize",
   kCFNumberFormatterMaxFractionDigits = @"kCFNumberFormatterMaxFractionDigits",
   kCFNumberFormatterMinFractionDigits = @"kCFNumberFormatterMinFractionDigits",
   kCFNumberFormatterMinIntegerDigits = @"kCFNumberFormatterMinIntegerDigits",
   kCFNumberFormatterMinusSign = @"kCFNumberFormatterMinusSign",
   kCFNumberFormatterNegativePrefix = @"kCFNumberFormatterNegativePrefix",
   kCFNumberFormatterNegativeSuffix = @"kCFNumberFormatterNegativeSuffix",
   kCFNumberFormatterPositivePrefix = @"kCFNumberFormatterPositivePrefix",
   kCFNumberFormatterPositiveSuffix = @"kCFNumberFormatterPositiveSuffix",
   kCFNumberFormatterRoundingIncrement = @"kCFNumberFormatterRoundingIncrement",
   kCFNumberFormatterSecondaryGroupingSize = @"kCFNumberFormatterSecondaryGroupingSize",
   kCFNumberFormatterUseGroupingSeparator = @"kCFNumberFormatterUseGroupingSeparator",
   kCFNumberFormatterZeroSymbol = @"kCFNumberFormatterZeroSymbol";

id CFNumberFormatterCreate(void *al, id locale, int style) {
  (void)al;
  FWFormatter *f = [[FWFormatter alloc] init];
  f->_locale = [locale retain];
  f->_props = [[NSMutableDictionary alloc] init];
  f->_style = style;
  f->_info = locale_info(locale);
  return f;
}

void CFNumberFormatterSetProperty(id f, id k, id v) {
  if (v) {
    [((FWFormatter *)f)->_props setObject:v forKey:k];
  }
}

// a currency affix of the locale, with the symbol the formatter was given ("USD", for one)
static id affix(id f, int i) {
  id a = INFO(f, i), s = [((FWFormatter *)f)->_props objectForKey:kCFNumberFormatterCurrencySymbol],
     l = INFO(f, LI_SYM);
  return [(s && [l length] ? [a stringByReplacingOccurrencesOfString:l withString:s] : a) retain];
}

id CFNumberFormatterCopyProperty(id f, id k) {
  FWFormatter *fm = (FWFormatter *)f;
  id v = [fm->_props objectForKey:k];
  if (v) {
    return [v retain];
  }
  BOOL cur = fm->_style == 2, pct = fm->_style == 3;
  if ([k isEqual:kCFNumberFormatterDecimalSeparator] ||
      [k isEqual:kCFNumberFormatterCurrencyDecimalSeparator]) {
    return [INFO(f, LI_DEC) retain];
  }
  if ([k isEqual:kCFNumberFormatterGroupingSeparator] ||
      [k isEqual:kCFNumberFormatterCurrencyGroupingSeparator]) {
    return [INFO(f, LI_GROUP) retain];
  }
  if ([k isEqual:kCFNumberFormatterGroupingSize]) {
    return [[NSNumber numberWithLongLong:3] retain];
  }
  if ([k isEqual:kCFNumberFormatterSecondaryGroupingSize]) {
    return [[NSNumber numberWithLongLong:0] retain];
  }
  if ([k isEqual:kCFNumberFormatterMaxFractionDigits]) {
    return [[NSNumber numberWithLongLong:cur ? [INFO(f, LI_CURDIGITS) intValue] : pct ? 0 : 2] retain];
  }
  if ([k isEqual:kCFNumberFormatterMinFractionDigits]) {
    return [[NSNumber numberWithLongLong:cur ? [INFO(f, LI_CURDIGITS) intValue] : pct ? 0 : 2] retain];
  }
  if ([k isEqual:kCFNumberFormatterMinIntegerDigits]) {
    return [[NSNumber numberWithLongLong:1] retain];
  }
  if ([k isEqual:kCFNumberFormatterMinusSign]) {
    return @"-";
  }
  if ([k isEqual:kCFNumberFormatterNegativePrefix]) {
    return cur ? affix(f, LI_NPRE) : @"-";
  }
  if ([k isEqual:kCFNumberFormatterPositivePrefix]) {
    return cur ? affix(f, LI_PRE) : @"";
  }
  if (cur && [k isEqual:kCFNumberFormatterNegativeSuffix]) {
    return affix(f, LI_NSUF);
  }
  if (cur && [k isEqual:kCFNumberFormatterPositiveSuffix]) {
    return affix(f, LI_SUF);
  }
  if ([k isEqual:kCFNumberFormatterNegativeSuffix] || [k isEqual:kCFNumberFormatterPositiveSuffix]) {
    return pct ? @"%" : @"";
  }
  if ([k isEqual:kCFNumberFormatterCurrencyCode]) {
    return [INFO(f, LI_CUR) retain];
  }
  if ([k isEqual:kCFNumberFormatterCurrencySymbol]) {
    return [INFO(f, LI_SYM) retain];
  }
  if ([k isEqual:kCFNumberFormatterZeroSymbol]) {
    return nil;
  }
  if ([k isEqual:kCFNumberFormatterUseGroupingSeparator]) {
    return [kCFBooleanTrue retain];
  }
  if ([k isEqual:kCFNumberFormatterRoundingIncrement]) {
    return [[NSNumber numberWithDouble:0] retain];
  }
  return nil;
}

id CFNumberFormatterCreateStringWithValue(void *al, id f, int type, const void *v) {
  (void)al;
  double d = 0;
  id n = CFNumberCreate(0, type, v);
  d = [n doubleValue];
  [n release];
  FWFormatter *fm = (FWFormatter *)f;
  int maxf = [[[CFNumberFormatterCopyProperty(f, kCFNumberFormatterMaxFractionDigits) autorelease]
      description] intValue];
  int minf = [[[CFNumberFormatterCopyProperty(f, kCFNumberFormatterMinFractionDigits) autorelease]
      description] intValue];
  if (fm->_style == 3) {
    d *= 100;
  }
  // the style's own pattern, #,##0.###: no fraction for an integer
  if (type == 9 && ![fm->_props objectForKey:kCFNumberFormatterMaxFractionDigits]) {
    maxf = minf = 0;
  }
  char b[400];
  snprintf(b, sizeof b, "%.*f", maxf, d < 0 ? -d : d);
  // drop trailing zeros beyond minf
  char *dot = 0;
  for (char *p = b; *p; p++) {
    if (*p == '.') {
      dot = p;
    }
  }
  if (dot) {
    char *e = b + strlen(b) - 1;
    while (e > dot + minf && *e == '0') {
      *e-- = 0;
    }
    if (e == dot) {
      *e = 0;
    }
  }
  // grouping
  id ip = fw_str(b);
  NSRange r = [ip rangeOfString:@"."];
  id intPart = r.location == NSNotFound ? ip : [ip substringToIndex:r.location],
     frac = r.location == NSNotFound ? @"" : [ip substringFromIndex:r.location];
  id g = [NSMutableString string];
  NSUInteger L = [intPart length];
  for (NSUInteger i = 0; i < L; i++) {
    if (i && (L - i) % 3 == 0) {
      [g appendString:[CFNumberFormatterCopyProperty(f, kCFNumberFormatterGroupingSeparator) autorelease]];
    }
    [g appendString:[intPart substringWithRange:(NSRange){i, 1}]];
  }
  [g appendString:frac];
  id pre = [CFNumberFormatterCopyProperty(f, d < 0 ? kCFNumberFormatterNegativePrefix
                                                   : kCFNumberFormatterPositivePrefix) autorelease];
  id suf = [CFNumberFormatterCopyProperty(f, d < 0 ? kCFNumberFormatterNegativeSuffix
                                                   : kCFNumberFormatterPositiveSuffix) autorelease];
  return [[NSString stringWithFormat:@"%@%@%@", pre ? pre : @"", g, suf ? suf : @""] retain];
}

// ---- URLs
CFURLRef CFURLCreateWithString(void *al, CFStringRef s, CFURLRef base) {
  (void)al;
  id u = base ? [objc_lookUpClass("NSURL") URLWithString:s relativeToURL:base]
              : [objc_lookUpClass("NSURL") URLWithString:s];
  return [u retain];
}

CFURLRef CFURLCreateAbsoluteURLWithBytes(void *al, const unsigned char *b, CFIndex n, CFStringEncoding e,
                                         CFURLRef base, BOOL useComp) {
  (void)useComp;
  id s = [CFStringCreateWithBytes(al, b, n, e, NO) autorelease];
  return CFURLCreateWithString(al, s, base);
}

CFURLRef CFURLCreateFromFileSystemRepresentation(void *al, const unsigned char *p, CFIndex n, BOOL dir) {
  (void)al;
  (void)dir;
  id s = [[[NSString alloc] initWithBytes:p length:n encoding:4] autorelease];
  return [[objc_lookUpClass("NSURL") fileURLWithPath:s] retain];
}

BOOL CFURLGetFileSystemRepresentation(CFURLRef u, BOOL resolve, unsigned char *buf, CFIndex max) {
  (void)resolve;
  const char *p = [[u path] UTF8String];
  size_t n = strlen(p);
  if ((CFIndex)n + 1 > max) {
    return NO;
  }
  memcpy(buf, p, n + 1);
  return YES;
}

CFStringRef CFURLCopyNetLocation(CFURLRef u) {
  id h = [u host];
  if (!h) {
    return nil;
  }
  id p = [u port];
  return [(p ? [NSString stringWithFormat:@"%@:%@", h, p] : h) retain];
}

CFStringRef CFURLGetString(CFURLRef u) {
  return [u absoluteString];
}

CFStringRef CFURLCopyPath(CFURLRef u) {
  return [[u path] retain];
}

CFStringRef CFURLCreateStringByAddingPercentEscapes(void *al, CFStringRef s, CFStringRef leave,
                                                    CFStringRef escape, CFStringEncoding e) {
  (void)al;
  (void)e;
  id keep = [NSMutableString
      stringWithString:
          @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.~!*'();:@&=+$,/?#[]"];
  if (leave) {
    [keep appendString:leave];
  }
  if (escape) {
    for (NSUInteger i = 0; i < [escape length]; i++) {
      keep = [keep stringByReplacingOccurrencesOfString:[escape substringWithRange:(NSRange){i, 1}]
                                             withString:@""];
    }
  }
  return [[s stringByAddingPercentEncodingWithAllowedCharacters:[objc_lookUpClass("NSCharacterSet")
                                                                    characterSetWithCharactersInString:keep]]
      retain];
}

CFStringRef CFURLCreateStringByReplacingPercentEscapesUsingEncoding(void *al, CFStringRef s,
                                                                    CFStringRef leave, CFStringEncoding e) {
  (void)al;
  (void)leave;
  (void)e;
  return [[s stringByRemovingPercentEncoding] retain];
}

CFStringRef CFURLCreateStringByReplacingPercentEscapes(void *al, CFStringRef s, CFStringRef leave) {
  (void)al;
  (void)leave;
  return [[s stringByRemovingPercentEncoding] retain];
}

// ---- notification center (local) and run loop
id CFNotificationCenterGetLocalCenter(void) {
  return [objc_lookUpClass("NSNotificationCenter") performSelector:@selector(defaultCenter)];
}

@interface FWCFObserver : NSObject {
@public
  void (*_cb)(id, const void *, id, const void *, id);
  const void *_obs;
}
@end
@implementation FWCFObserver

- (void)note:(id)n {
  _cb(CFNotificationCenterGetLocalCenter(), _obs, [n performSelector:@selector(name)],
      [n performSelector:@selector(object)], [n performSelector:@selector(userInfo)]);
}

@end
static id cfobservers;

void CFNotificationCenterAddObserver(id c, const void *obs,
                                     void (*cb)(id, const void *, id, const void *, id), id name,
                                     const void *obj, int behavior) {
  (void)behavior;
  FWCFObserver *o = [[FWCFObserver alloc] init];
  o->_cb = cb;
  o->_obs = obs;
  if (!cfobservers) {
    cfobservers = [[NSMutableArray alloc] init];
  }
  [cfobservers addObject:o];
  [o release];
  [c addObserver:o selector:@selector(note:) name:name object:(id)obj];
}

void CFNotificationCenterRemoveEveryObserver(id c, const void *obs) {
  for (NSInteger i = (NSInteger)[cfobservers count] - 1; i >= 0; i--) {
    FWCFObserver *o = [cfobservers objectAtIndex:i];
    if (o->_obs == obs) {
      [c removeObserver:o];
      [cfobservers removeObjectAtIndex:i];
    }
  }
}

void CFNotificationCenterPostNotification(id c, id name, const void *obj, id info, BOOL now) {
  (void)now;
  [c postNotificationName:name object:(id)obj userInfo:info];
}

// a run loop is its thread (platform/system/green.c)
void *CFRunLoopGetMain(void) {
  return fw_main();
}

void *CFRunLoopGetCurrent(void) {
  return fw_self();
}

id kCFRunLoopDefaultMode = @"kCFRunLoopDefaultMode", kCFRunLoopCommonModes = @"kCFRunLoopCommonModes";

void CFRunLoopWakeUp(void *rl) {
  if (rl != fw_main()) {
    reflashed_loop_wake(rl);
  }
}

// run loop sources: version-0 sources are signalled and then performed on the next turn of the loop
typedef struct {
  CFIndex version;
  void *info;
  const void *(*retain)(const void *);
  void (*release)(const void *);
  id (*desc)(const void *);
  BOOL (*equal)(const void *, const void *);
  unsigned (*hash)(const void *);
  void (*schedule)(void *, void *, id);
  void (*cancel)(void *, void *, id);
  void (*perform)(void *);
} CFRunLoopSourceContext;

@interface FWLoopSource : NSObject {
@public
  CFRunLoopSourceContext ctx;
  void *rl;
  int signalled, added, valid;
  FWLoopSource *next;
}
@end
@implementation FWLoopSource
@end
typedef FWLoopSource src_t;  // a run loop keeps what is added to it
static src_t *sources;

void *CFRunLoopSourceCreate(void *al, CFIndex order, CFRunLoopSourceContext *ctx) {
  (void)al;
  (void)order;
  src_t *s = [FWLoopSource new];
  s->ctx = *ctx;
  s->valid = 1;
  if (s->ctx.retain) {
    s->ctx.info = (void *)s->ctx.retain(s->ctx.info);
  }
  return s;
}

void CFRunLoopAddSource(void *rl, src_t *s, id mode) {
  (void)rl;
  (void)mode;
  if (!s || s->added) {
    return;
  }
  [s retain];
  s->added = 1;
  s->rl = rl;
  s->next = sources;
  sources = s;
  if (s->ctx.schedule) {
    s->ctx.schedule(s->ctx.info, rl, mode);
  }
}

void CFRunLoopRemoveSource(void *rl, src_t *s, id mode) {
  (void)rl;
  (void)mode;
  for (src_t **pp = &sources; *pp; pp = &(*pp)->next) {
    if (*pp == s) {
      *pp = s->next;
      s->added = 0;
      [s release];
      break;
    }
  }
}

void CFRunLoopSourceSignal(src_t *s) {
  extern int fw_timer_add_for(void *, double, void (*)(void *), void *);
  if (s && !s->signalled) {
    s->signalled = 1;
    if (s->rl) {
      fw_timer_add_for(s->rl, host_now(), 0, 0);
    }
  }
}

void CFRunLoopSourceInvalidate(src_t *s) {
  if (s) {
    s->valid = 0;
    CFRunLoopRemoveSource(0, s, nil);
  }
}

// called from fw_loop_turn
void fw_run_sources(void) {
  void *self = fw_self();
  for (src_t *s = sources, *n; s; s = n) {
    [s retain];
    if (s->rl == self && s->signalled && s->valid) {
      s->signalled = 0;
      if (s->ctx.perform) {
        s->ctx.perform(s->ctx.info);
      }
    }
    n = s->next;
    [s release];
  }
}

// what a worker's run loop is made of (CTIsolateRunLoop): one observer of its entry and a repeating timer
int fw_timer_add(double, void (*)(void *), void *);
void fw_timers_drop(void *owner);
void reflashed_loop_run(void);
void reflashed_loop_stop(void *rl);

typedef struct {
  CFIndex version;
  void *info;
  const void *(*retain)(const void *);
  void (*release)(const void *);
  id (*desc)(const void *);
} CFRunLoopPartContext;
@class FWLoopPart;
typedef FWLoopPart part_t;
@interface FWLoopPart : NSObject {
@public
  void (*timer)(part_t *, void *), (*observe)(part_t *, unsigned, void *);
  void *info, *rl;
  unsigned acts;
  double every, at;
  part_t *next;
}
@end
@implementation FWLoopPart
@end
static part_t *parts;

void *CFRunLoopObserverCreate(void *al, unsigned acts, BOOL repeats, CFIndex order,
                              void (*f)(part_t *, unsigned, void *), CFRunLoopPartContext *c) {
  (void)al;
  (void)repeats;
  (void)order;
  part_t *p = [FWLoopPart new];
  p->observe = f;
  p->acts = acts;
  p->info = c ? c->info : 0;
  return p;
}

void CFRunLoopAddObserver(void *rl, part_t *p, id mode) {
  (void)mode;
  [p retain];
  p->rl = rl;
  p->next = parts;
  parts = p;
}

void *CFRunLoopTimerCreate(void *al, double at, double every, unsigned flags, CFIndex order,
                           void (*f)(part_t *, void *), CFRunLoopPartContext *c) {
  (void)al;
  (void)flags;
  (void)order;
  part_t *p = [FWLoopPart new];
  p->timer = f;
  p->at = at;
  p->every = every * 1000;
  p->info = c ? c->info : 0;
  return p;
}

static void part_fire(void *c) {
  part_t *p = c;
  double now = host_now();
  // the next slot after now
  if (p->every > 0) {
    p->at += p->every;
    if (p->at <= now) {
      p->at = now + p->every;
    }
    fw_timer_add(p->at, part_fire, p);
  }
  p->timer(p, p->info);
}

double CFAbsoluteTimeGetCurrent(void);

void CFRunLoopAddTimer(void *rl, part_t *p, id mode) {
  (void)mode;
  [p retain];
  p->rl = rl;
  p->next = parts;
  parts = p;
  double ms = (p->at - CFAbsoluteTimeGetCurrent()) * 1000;
  p->at = host_now() + (ms > 0 ? ms : 0);
  fw_timer_add(p->at, part_fire, p);
}

void CFRunLoopStop(void *rl) {
  if (rl != fw_main()) {
    reflashed_loop_stop(rl);
  }
}

void CFRunLoopRun(void) {
  // the page's event loop is the main one
  void *rl = fw_self();
  if (rl == fw_main()) {
    return;
  }
  reflashed_loop_run();
}

// kCFRunLoopEntry
void fw_loop_entry(void) {
  for (part_t *p = parts; p; p = p->next) {
    if (p->rl == fw_self() && p->observe && p->acts & 1) {
      p->observe(p, 1, p->info);
    }
  }
}

// the thread ended (platform/system/green.c): what its loop still held
void fw_loop_drop(void *rl) {
  fw_timers_drop(rl);
  for (part_t **pp = &parts; *pp;) {
    if ((*pp)->rl == rl) {
      part_t *p = *pp;
      *pp = p->next;
      [p release];
    } else {
      pp = &(*pp)->next;
    }
  }
  for (src_t **pp = &sources; *pp;) {
    if ((*pp)->rl == rl) {
      src_t *s = *pp;
      s->added = 0;
      s->rl = 0;
      *pp = s->next;
      [s release];
    } else {
      pp = &(*pp)->next;
    }
  }
  {
    extern void fw_net_drop(void *) __attribute__((weak));
    if (fw_net_drop) {
      fw_net_drop(rl);
    }
  }
}
