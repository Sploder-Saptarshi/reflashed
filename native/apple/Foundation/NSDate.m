// NSDate (seconds since 2001-01-01)
#include "frameworks.h"

#define REF1970 978307200.0

@interface NSDate : NSObject {
@public
  double _t;
}
@end

@implementation NSDate

+ (id)date {
  NSDate *d = [[self alloc] init];
  d->_t = host_date() / 1000.0 - REF1970;
  return [d autorelease];
}

+ (id)dateWithTimeIntervalSinceNow:(NSTimeInterval)s {
  NSDate *d = [self date];
  d->_t += s;
  return d;
}

+ (id)dateWithTimeIntervalSince1970:(NSTimeInterval)s {
  NSDate *d = [[[self alloc] init] autorelease];
  d->_t = s - REF1970;
  return d;
}

+ (id)dateWithTimeIntervalSinceReferenceDate:(NSTimeInterval)s {
  NSDate *d = [[[self alloc] init] autorelease];
  d->_t = s;
  return d;
}

+ (id)distantFuture {
  return [self dateWithTimeIntervalSinceReferenceDate:63113904000.0];
}

+ (id)distantPast {
  return [self dateWithTimeIntervalSinceReferenceDate:-63114076800.0];
}

+ (NSTimeInterval)timeIntervalSinceReferenceDate {
  return host_date() / 1000.0 - REF1970;
}

- (id)init {
  _t = host_date() / 1000.0 - REF1970;
  return self;
}

- (id)initWithTimeIntervalSinceNow:(NSTimeInterval)s {
  _t = host_date() / 1000.0 - REF1970 + s;
  return self;
}

- (id)initWithTimeIntervalSinceReferenceDate:(NSTimeInterval)s {
  _t = s;
  return self;
}

- (NSTimeInterval)timeIntervalSinceReferenceDate {
  return _t;
}

- (NSTimeInterval)timeIntervalSince1970 {
  return _t + REF1970;
}

- (NSTimeInterval)timeIntervalSinceNow {
  return _t - (host_date() / 1000.0 - REF1970);
}

- (NSTimeInterval)timeIntervalSinceDate:(id)o {
  return _t - ((NSDate *)o)->_t;
}

- (id)dateByAddingTimeInterval:(NSTimeInterval)s {
  return [NSDate dateWithTimeIntervalSinceReferenceDate:_t + s];
}

- (NSComparisonResult)compare:(id)o {
  double b = ((NSDate *)o)->_t;
  return _t < b ? NSOrderedAscending : _t > b ? NSOrderedDescending : NSOrderedSame;
}

- (BOOL)isEqual:(id)o {
  return o == self || ([o isKindOfClass:objc_lookUpClass("NSDate")] && ((NSDate *)o)->_t == _t);
}

- (id)earlierDate:(id)o {
  return [self compare:o] <= 0 ? self : o;
}

- (id)laterDate:(id)o {
  return [self compare:o] >= 0 ? self : o;
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [self retain];
}

- (id)description {
  char b[48];
  snprintf(b, sizeof b, "%.3f", _t + REF1970);
  return fw_str(b);
}

@end
