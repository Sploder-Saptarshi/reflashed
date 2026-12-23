// NSLocale
#include "frameworks.h"

void host_locale(char *buf, int n);  // e.g. "en-US"
@interface NSLocale : NSObject {
@public
  id _id;
}
@end

@implementation NSLocale

+ (id)currentLocale {
  static NSLocale *l;
  if (!l) {
    char b[64];
    host_locale(b, 64);
    l = [[self alloc] init];
    id s = [fw_str(b) stringByReplacingOccurrencesOfString:@"-" withString:@"_"];
    l->_id = [s retain];
  }
  return l;
}

+ (id)systemLocale {
  return [self currentLocale];
}

+ (id)autoupdatingCurrentLocale {
  return [self currentLocale];
}

+ (id)preferredLanguages {
  char b[64];
  host_locale(b, 64);
  return [NSArray arrayWithObjects:fw_str(b), nil];
}

+ (id)canonicalLocaleIdentifierFromString:(id)s {
  return [s stringByReplacingOccurrencesOfString:@"-" withString:@"_"];
}

+ (id)canonicalLanguageIdentifierFromString:(id)s {
  return [s stringByReplacingOccurrencesOfString:@"_" withString:@"-"];
}

+ (id)localeWithLocaleIdentifier:(id)i {
  NSLocale *l = [[[self alloc] init] autorelease];
  l->_id = [i copy];
  return l;
}

- (id)initWithLocaleIdentifier:(id)i {
  _id = [i copy];
  return self;
}

- (id)localeIdentifier {
  return _id;
}

- (id)objectForKey:(id)k {
  id parts = [_id componentsSeparatedByString:@"_"];
  if ([k isEqual:@"kCFLocaleLanguageCodeKey"] || [k isEqual:@"NSLocaleLanguageCode"]) {
    return [parts objectAtIndex:0];
  }
  if ([k isEqual:@"kCFLocaleCountryCodeKey"] || [k isEqual:@"NSLocaleCountryCode"]) {
    return [parts count] > 1 ? [parts lastObject] : nil;
  }
  if ([k isEqual:@"kCFLocaleDecimalSeparatorKey"] || [k isEqual:@"NSLocaleDecimalSeparator"]) {
    return @".";
  }
  if ([k isEqual:@"kCFLocaleGroupingSeparatorKey"] || [k isEqual:@"NSLocaleGroupingSeparator"]) {
    return @",";
  }
  if ([k isEqual:@"kCFLocaleIdentifierKey"] || [k isEqual:@"NSLocaleIdentifier"]) {
    return _id;
  }
  return nil;
}

- (id)displayNameForKey:(id)k value:(id)v {
  (void)k;
  return v;
}

- (id)languageCode {
  return [[_id componentsSeparatedByString:@"_"] objectAtIndex:0];
}

- (id)countryCode {
  id p = [_id componentsSeparatedByString:@"_"];
  return [p count] > 1 ? [p lastObject] : nil;
}

@end
