// NSNumber, NSValue and NSNull
#include "frameworks.h"

@interface FWNumber : NSNumber {
@public
  int _kind;
  long long _i;
  double _d;
}
@end

static id num(int kind, long long i, double d) {
  FWNumber *n = [[objc_lookUpClass("FWNumber") alloc] init];
  n->_kind = kind;
  n->_i = i;
  n->_d = kind == 1 ? d : (double)i;
  if (kind != 1) {
    n->_d = (double)i;
  } else {
    n->_i = (long long)d;
  }
  return [n autorelease];
}

@implementation NSNumber

+ (id)numberWithInt:(int)v {
  return num(0, v, 0);
}

+ (id)numberWithUnsignedInt:(unsigned)v {
  return num(0, v, 0);
}

+ (id)numberWithLong:(long)v {
  return num(0, v, 0);
}

+ (id)numberWithUnsignedLong:(unsigned long)v {
  return num(0, v, 0);
}

+ (id)numberWithLongLong:(long long)v {
  return num(0, v, 0);
}

+ (id)numberWithUnsignedLongLong:(unsigned long long)v {
  return num(0, (long long)v, 0);
}

+ (id)numberWithInteger:(NSInteger)v {
  return num(0, v, 0);
}

+ (id)numberWithUnsignedInteger:(NSUInteger)v {
  return num(0, v, 0);
}

+ (id)numberWithShort:(short)v {
  return num(0, v, 0);
}

+ (id)numberWithChar:(char)v {
  return num(0, v, 0);
}

+ (id)numberWithBool:(BOOL)v {
  return num(2, v ? 1 : 0, 0);
}

+ (id)numberWithDouble:(double)v {
  return num(1, 0, v);
}

+ (id)numberWithFloat:(float)v {
  return num(1, 0, v);
}

- (id)initWithInt:(int)v {
  [self release];
  return [num(0, v, 0) retain];
}

- (id)initWithBool:(BOOL)v {
  [self release];
  return [num(2, v, 0) retain];
}

- (id)initWithDouble:(double)v {
  [self release];
  return [num(1, 0, v) retain];
}

- (id)initWithFloat:(float)v {
  [self release];
  return [num(1, 0, v) retain];
}

- (id)initWithLongLong:(long long)v {
  [self release];
  return [num(0, v, 0) retain];
}

- (id)initWithUnsignedInt:(unsigned)v {
  [self release];
  return [num(0, v, 0) retain];
}

- (id)initWithInteger:(NSInteger)v {
  [self release];
  return [num(0, v, 0) retain];
}

@end

@implementation FWNumber

- (int)intValue {
  return _kind == 1 ? (int)_d : (int)_i;
}

- (unsigned)unsignedIntValue {
  return _kind == 1 ? (unsigned)_d : (unsigned)_i;
}

- (long)longValue {
  return [self intValue];
}

- (unsigned long)unsignedLongValue {
  return [self unsignedIntValue];
}

- (long long)longLongValue {
  return _kind == 1 ? (long long)_d : _i;
}

- (unsigned long long)unsignedLongLongValue {
  return (unsigned long long)[self longLongValue];
}

- (NSInteger)integerValue {
  return [self intValue];
}

- (NSUInteger)unsignedIntegerValue {
  return [self unsignedIntValue];
}

- (short)shortValue {
  return (short)[self intValue];
}

- (char)charValue {
  return (char)[self intValue];
}

- (double)doubleValue {
  return _d;
}

- (float)floatValue {
  return (float)_d;
}

- (BOOL)boolValue {
  return _kind == 1 ? _d != 0 : _i != 0;
}

- (const char *)objCType {
  return _kind == 1 ? "d" : _kind == 2 ? "c" : "q";
}

- (id)stringValue {
  return [self description];
}

- (id)description {
  char b[64];
  if (_kind == 1) {
    snprintf(b, sizeof b, "%.17g", _d);
  } else {
    snprintf(b, sizeof b, "%lld", _i);
  }
  return fw_str(b);
}

- (NSComparisonResult)compare:(id)o {
  double a = _d, b = [o doubleValue];
  return a < b ? NSOrderedAscending : a > b ? NSOrderedDescending : NSOrderedSame;
}

- (BOOL)isEqual:(id)o {
  return o == self || ([o isKindOfClass:objc_lookUpClass("NSNumber")] && [self compare:o] == NSOrderedSame);
}

- (BOOL)isEqualToNumber:(id)o {
  return [self isEqual:o];
}

- (NSUInteger)hash {
  return (NSUInteger)(long long)_d;
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [self retain];
}

@end

// ---- NSValue (boxes structs by bytes)
@interface NSValue : NSObject {
@public
  void *_b;
  NSUInteger _n;
  char _type[32];
}
@end

@implementation NSValue

+ (id)valueWithBytes:(const void *)b objCType:(const char *)t {
  NSValue *v = [[self alloc] init];
  NSUInteger n = 0;
  if (t[0] == '{') {
    n = 16;
  } else if (t[0] == 'd' || t[0] == 'q' || t[0] == 'Q') {
    n = 8;
  } else {
    n = 4;
  }
  if (!strcmp(t, "{CGPoint=ff}") || !strcmp(t, "{CGSize=ff}")) {
    n = 8;
  }
  if (!strcmp(t, "{_NSRange=II}")) {
    n = 8;
  }
  if (!strncmp(t, "{CGAffineTransform", 18)) {
    n = 24;
  }
  v->_b = malloc(n);
  memcpy(v->_b, b, n);
  v->_n = n;
  size_t tl = strlen(t);
  if (tl > 31) {
    tl = 31;
  }
  memcpy(v->_type, t, tl);
  v->_type[tl] = 0;
  return [v autorelease];
}

+ (id)valueWithCGRect:(CGRect)r {
  return [self valueWithBytes:&r objCType:"{CGRect={CGPoint=ff}{CGSize=ff}}"];
}

+ (id)valueWithCGPoint:(CGPoint)p {
  return [self valueWithBytes:&p objCType:"{CGPoint=ff}"];
}

+ (id)valueWithCGSize:(CGSize)s {
  return [self valueWithBytes:&s objCType:"{CGSize=ff}"];
}

+ (id)valueWithRange:(NSRange)r {
  return [self valueWithBytes:&r objCType:"{_NSRange=II}"];
}

+ (id)valueWithPointer:(const void *)p {
  return [self valueWithBytes:&p objCType:"^v"];
}

+ (id)valueWithNonretainedObject:(id)o {
  return [self valueWithBytes:&o objCType:"@"];
}

- (void)dealloc {
  free(_b);
  [super dealloc];
}

- (void)getValue:(void *)out {
  memcpy(out, _b, _n);
}

- (CGRect)CGRectValue {
  CGRect r = {{0, 0}, {0, 0}};
  if (_n >= 16) {
    memcpy(&r, _b, 16);
  }
  return r;
}

- (CGPoint)CGPointValue {
  CGPoint p = {0, 0};
  if (_n >= 8) {
    memcpy(&p, _b, 8);
  }
  return p;
}

- (CGSize)CGSizeValue {
  CGSize s = {0, 0};
  if (_n >= 8) {
    memcpy(&s, _b, 8);
  }
  return s;
}

- (NSRange)rangeValue {
  NSRange r = {0, 0};
  if (_n >= 8) {
    memcpy(&r, _b, 8);
  }
  return r;
}

- (void *)pointerValue {
  return *(void **)_b;
}

- (id)nonretainedObjectValue {
  return *(id *)_b;
}

- (const char *)objCType {
  return _type;
}

- (BOOL)isEqual:(id)o {
  return o == self || ([o isKindOfClass:objc_lookUpClass("NSValue")] && ((NSValue *)o)->_n == _n &&
                       !memcmp(((NSValue *)o)->_b, _b, _n));
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [self retain];
}

@end

@interface NSNull : NSObject
@end

@implementation NSNull

+ (id)null {
  static id n;
  if (!n) {
    n = [[self alloc] init];
  }
  return n;
}

- (id)description {
  return @"<null>";
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return self;
}

@end
