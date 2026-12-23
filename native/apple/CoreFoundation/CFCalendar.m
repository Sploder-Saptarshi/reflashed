// Time, time zones, calendars and locales
#include "CoreFoundation.h"

CFAbsoluteTime CFAbsoluteTimeGetCurrent(void) {
  return host_date() / 1000.0 - kCFAbsoluteTimeIntervalSince1970;
}

double host_tz_offset(double ms);  // seconds east of GMT at that time (host's time zone)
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
