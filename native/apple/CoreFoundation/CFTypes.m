// Memory, types, data, numbers, arrays and dictionaries
#include "CoreFoundation.h"

id CFRetain(id o) {
  return [o retain];
}

void CFRelease(id o) {
  [o release];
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

unsigned long CFNumberGetTypeID(void) {
  return T_NUMBER;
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

// ---- arrays and dictionaries
CFIndex CFArrayGetCount(CFArrayRef a) {
  return (CFIndex)[a count];
}

const void *CFArrayGetValueAtIndex(CFArrayRef a, CFIndex i) {
  return [a objectAtIndex:i];
}

const void *CFDictionaryGetValue(CFDictionaryRef d, const void *k) {
  return [d objectForKey:(id)k];
}

CFIndex CFDictionaryGetCountOfKey(CFDictionaryRef d, const void *k) {
  return [d objectForKey:(id)k] ? 1 : 0;
}

void CFDictionaryApplyFunction(CFDictionaryRef d, void (*fn)(const void *, const void *, void *), void *ctx) {
  for (id k in [d allKeys]) {
    fn(k, [d objectForKey:k], ctx);
  }
}

char kCFTypeDictionaryKeyCallBacks[24], kCFTypeDictionaryValueCallBacks[20], kCFTypeArrayCallBacks[20],
    kCFCopyStringDictionaryKeyCallBacks[24];
