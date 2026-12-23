// Date and number formatters (the properties AIR's globalization code reads). They answer with what Windows'
// regional settings hold, as Flash Player's do there (long and medium dates are the long date, two decimals,
// trailing zeros kept), from the browser's Intl (src/player/host/language/locale.ts)
#include "CoreFoundation.h"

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
