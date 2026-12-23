#pragma once
#include "frameworks.h"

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

CFNumberRef CFNumberCreate(void *al, int type, const void *v);
CFStringRef CFStringCreateWithBytes(void *al, const void *b, CFIndex n, CFStringEncoding e, BOOL bom);
CFTimeZoneRef CFTimeZoneCopyDefault(void);
double CFTimeZoneGetSecondsFromGMT(CFTimeZoneRef z, CFAbsoluteTime t);
id CFCalendarCreateWithIdentifier(void *al, id ident);

extern id kCFBooleanTrue, kCFBooleanFalse, kCFNull;
extern id kCFGregorianCalendar;
extern const CFAbsoluteTime kCFAbsoluteTimeIntervalSince1970;
