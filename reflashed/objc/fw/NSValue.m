// NSNumber, NSValue, NSNull, NSData / NSMutableData, NSDate, NSCharacterSet, NSError, NSException.
#include "fw.h"

// ---- NSNumber (kind: 0 int64, 1 double, 2 bool)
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

// ---- NSData / NSMutableData
@interface FWData : NSMutableData {
@public
  unsigned char *_p;
  NSUInteger _n, _cap;
  BOOL _nofree;
}
@end

static Class dataClass(void) {
  static Class c;
  if (!c) {
    c = objc_lookUpClass("FWData");
  }
  return c;
}

@implementation NSData

+ (id)alloc {
  return (self == (id)objc_lookUpClass("NSData") || self == (id)objc_lookUpClass("NSMutableData"))
             ? [dataClass() alloc]
             : [super alloc];
}

+ (id)data {
  return [[[self alloc] init] autorelease];
}

+ (id)dataWithBytes:(const void *)b length:(NSUInteger)n {
  return [[[self alloc] initWithBytes:b length:n] autorelease];
}

+ (id)dataWithBytesNoCopy:(void *)b length:(NSUInteger)n {
  return [[[self alloc] initWithBytesNoCopy:b length:n freeWhenDone:YES] autorelease];
}

+ (id)dataWithBytesNoCopy:(void *)b length:(NSUInteger)n freeWhenDone:(BOOL)f {
  return [[[self alloc] initWithBytesNoCopy:b length:n freeWhenDone:f] autorelease];
}

+ (id)dataWithData:(id)d {
  return [self dataWithBytes:[d bytes] length:[d length]];
}

+ (id)dataWithContentsOfFile:(id)path {
  return [[[self alloc] initWithContentsOfFile:path] autorelease];
}

+ (id)dataWithContentsOfURL:(id)url {
  return [self dataWithContentsOfFile:[url path]];
}

- (id)initWithContentsOfFile:(id)path {
  extern long fw_file_read(const char *path, unsigned char **out);
  unsigned char *b;
  long n = fw_file_read(fw_utf8(path), &b);
  if (n < 0) {
    [self release];
    return nil;
  }
  return [self initWithBytesNoCopy:b length:(NSUInteger)n freeWhenDone:YES];
}

- (id)initWithContentsOfURL:(id)url {
  return [self initWithContentsOfFile:[url path]];
}

- (id)initWithData:(id)d {
  return [self initWithBytes:[d bytes] length:[d length]];
}

- (id)initWithBytesNoCopy:(void *)b length:(NSUInteger)n {
  return [self initWithBytesNoCopy:b length:n freeWhenDone:YES];
}

- (const void *)bytes {
  return 0;
}

- (NSUInteger)length {
  return 0;
}

- (void)getBytes:(void *)out length:(NSUInteger)n {
  NSUInteger m = [self length];
  memcpy(out, [self bytes], n < m ? n : m);
}

- (void)getBytes:(void *)out range:(NSRange)r {
  memcpy(out, (const char *)[self bytes] + r.location, r.length);
}

- (id)subdataWithRange:(NSRange)r {
  return [NSData dataWithBytes:(const char *)[self bytes] + r.location length:r.length];
}

- (BOOL)isEqualToData:(id)o {
  return [o length] == [self length] && !memcmp([o bytes], [self bytes], [self length]);
}

- (BOOL)isEqual:(id)o {
  return o == self || ([o isKindOfClass:objc_lookUpClass("NSData")] && [self isEqualToData:o]);
}

- (NSUInteger)hash {
  return [self length];
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [[dataClass() alloc] initWithBytes:[self bytes] length:[self length]];
}

- (id)mutableCopyWithZone:(void *)z {
  (void)z;
  return [[dataClass() alloc] initWithBytes:[self bytes] length:[self length]];
}

- (BOOL)writeToFile:(id)path atomically:(BOOL)a {
  (void)a;
  extern int fw_file_write(const char *path, const void *b, long n);
  return fw_file_write(fw_utf8(path), [self bytes], (long)[self length]) == 0;
}

- (BOOL)writeToFile:(id)path options:(NSUInteger)o error:(id *)err {
  (void)o;
  if (err) {
    *err = nil;
  }
  return [self writeToFile:path atomically:YES];
}

- (BOOL)writeToURL:(id)url atomically:(BOOL)a {
  return [self writeToFile:[url path] atomically:a];
}

- (id)description {
  return [NSString stringWithFormat:@"<NSData %u bytes>", [self length]];
}

@end
@implementation NSMutableData

+ (id)alloc {
  return self == (id)objc_lookUpClass("NSMutableData") ? [dataClass() alloc] : [super alloc];
}

+ (id)dataWithLength:(NSUInteger)n {
  id d = [self data];
  [d setLength:n];
  return d;
}

+ (id)dataWithCapacity:(NSUInteger)n {
  (void)n;
  return [self data];
}

- (id)initWithLength:(NSUInteger)n {
  self = [self init];
  [self setLength:n];
  return self;
}

- (id)initWithCapacity:(NSUInteger)n {
  (void)n;
  return [self init];
}

- (void)appendData:(id)d {
  [self appendBytes:[d bytes] length:[d length]];
}

- (void)increaseLengthBy:(NSUInteger)n {
  [self setLength:[self length] + n];
}

@end
@implementation FWData

static void dreserve(FWData *d, NSUInteger n) {
  if (n <= d->_cap && !d->_nofree) {
    return;
  }
  NSUInteger c = d->_cap > n ? d->_cap : n;
  if (c < 16) {
    c = 16;
  }
  if (c < d->_cap * 2) {
    c = d->_cap * 2;
  }
  unsigned char *p = malloc(c);
  if (d->_n) {
    memcpy(p, d->_p, d->_n);
  }
  if (!d->_nofree) {
    free(d->_p);
  }
  d->_p = p;
  d->_cap = c;
  d->_nofree = NO;
}

- (id)initWithBytes:(const void *)b length:(NSUInteger)n {
  dreserve(self, n);
  if (n) {
    memcpy(_p, b, n);
  }
  _n = n;
  return self;
}

- (id)initWithBytesNoCopy:(void *)b length:(NSUInteger)n freeWhenDone:(BOOL)f {
  _p = b;
  _n = n;
  _cap = n;
  _nofree = !f;
  return self;
}

- (void)dealloc {
  if (!_nofree) {
    free(_p);
  }
  [super dealloc];
}

- (const void *)bytes {
  return _p;
}

- (void *)mutableBytes {
  if (_nofree) {
    dreserve(self, _n);
  }
  return _p;
}

- (NSUInteger)length {
  return _n;
}

- (void)setLength:(NSUInteger)n {
  dreserve(self, n);
  if (n > _n) {
    memset(_p + _n, 0, n - _n);
  }
  _n = n;
}

- (void)appendBytes:(const void *)b length:(NSUInteger)n {
  dreserve(self, _n + n);
  memcpy(_p + _n, b, n);
  _n += n;
}

- (void)replaceBytesInRange:(NSRange)r withBytes:(const void *)b {
  if (r.location + r.length > _n) {
    [self setLength:r.location + r.length];
  }
  if (_nofree) {
    dreserve(self, _n);
  }
  memcpy(_p + r.location, b, r.length);
}

- (void)resetBytesInRange:(NSRange)r {
  if (_nofree) {
    dreserve(self, _n);
  }
  memset(_p + r.location, 0, r.length);
}

@end

// ---- NSDate (seconds since 2001-01-01)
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

// ---- NSCharacterSet (bitmap for the BMP)
@interface FWCharSet : NSCharacterSet {
@public
  unsigned char *_bits;
  BOOL _inv;
}
@end
@implementation NSCharacterSet

+ (id)fw_withRanges:(const unichar *)r count:(int)n {
  FWCharSet *s = [[objc_lookUpClass("FWCharSet") alloc] init];
  s->_bits = calloc(8192, 1);
  for (int i = 0; i < n; i += 2) {
    for (unsigned c = r[i]; c <= r[i + 1]; c++) {
      s->_bits[c >> 3] |= 1 << (c & 7);
    }
  }
  return [s autorelease];
}

+ (id)characterSetWithCharactersInString:(id)str {
  FWCharSet *s = [[objc_lookUpClass("FWCharSet") alloc] init];
  s->_bits = calloc(8192, 1);
  NSUInteger n = [str length];
  for (NSUInteger i = 0; i < n; i++) {
    unichar c = [str characterAtIndex:i];
    s->_bits[c >> 3] |= 1 << (c & 7);
  }
  return [s autorelease];
}

+ (id)whitespaceCharacterSet {
  static const unichar r[] = {' ', ' ', '\t', '\t', 0xa0, 0xa0, 0x2000, 0x200b, 0x3000, 0x3000};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:10] retain];
  }
  return s;
}

+ (id)whitespaceAndNewlineCharacterSet {
  static const unichar r[] = {' ',  ' ',    '\t',   '\r',   0x85,   0x85,   0xa0,
                              0xa0, 0x2000, 0x200b, 0x2028, 0x2029, 0x3000, 0x3000};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:14] retain];
  }
  return s;
}

+ (id)newlineCharacterSet {
  static const unichar r[] = {'\n', '\r', 0x85, 0x85, 0x2028, 0x2029};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:6] retain];
  }
  return s;
}

+ (id)decimalDigitCharacterSet {
  static const unichar r[] = {'0', '9'};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:2] retain];
  }
  return s;
}

+ (id)alphanumericCharacterSet {
  static const unichar r[] = {'0', '9', 'A', 'Z', 'a', 'z', 0xc0, 0x24f};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:8] retain];
  }
  return s;
}

+ (id)letterCharacterSet {
  static const unichar r[] = {'A', 'Z', 'a', 'z', 0xc0, 0x24f};
  static id s;
  if (!s) {
    s = [[self fw_withRanges:r count:6] retain];
  }
  return s;
}

+ (id)URLQueryAllowedCharacterSet {
  return [self characterSetWithCharactersInString:
                   @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~!$&'()*+,;=:@/?"];
}

+ (id)URLFragmentAllowedCharacterSet {
  return [self URLQueryAllowedCharacterSet];
}

+ (id)URLPathAllowedCharacterSet {
  return [self characterSetWithCharactersInString:
                   @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~!$&'()*+,;=:@/"];
}

+ (id)URLHostAllowedCharacterSet {
  return [self characterSetWithCharactersInString:
                   @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~!$&'()*+,;=:[]"];
}

- (BOOL)characterIsMember:(unichar)c {
  (void)c;
  return NO;
}

- (id)invertedSet {
  FWCharSet *s = [[objc_lookUpClass("FWCharSet") alloc] init];
  s->_bits = calloc(8192, 1);
  for (unsigned c = 0; c < 65536; c++) {
    if (![self characterIsMember:(unichar)c]) {
      s->_bits[c >> 3] |= 1 << (c & 7);
    }
  }
  return [s autorelease];
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [self retain];
}

- (id)mutableCopyWithZone:(void *)z {
  (void)z;
  FWCharSet *s = [[objc_lookUpClass("FWCharSet") alloc] init];
  s->_bits = calloc(8192, 1);
  for (unsigned c = 0; c < 65536; c++) {
    if ([self characterIsMember:(unichar)c]) {
      s->_bits[c >> 3] |= 1 << (c & 7);
    }
  }
  return s;
}

@end
@implementation FWCharSet

- (void)dealloc {
  free(_bits);
  [super dealloc];
}

- (BOOL)characterIsMember:(unichar)c {
  return (_bits[c >> 3] >> (c & 7)) & 1;
}

- (void)addCharactersInString:(id)str {
  NSUInteger n = [str length];
  for (NSUInteger i = 0; i < n; i++) {
    unichar c = [str characterAtIndex:i];
    _bits[c >> 3] |= 1 << (c & 7);
  }
}

- (void)addCharactersInRange:(NSRange)r {
  for (NSUInteger c = r.location; c < r.location + r.length && c < 65536; c++) {
    _bits[c >> 3] |= 1 << (c & 7);
  }
}

- (void)removeCharactersInString:(id)str {
  NSUInteger n = [str length];
  for (NSUInteger i = 0; i < n; i++) {
    unichar c = [str characterAtIndex:i];
    _bits[c >> 3] &= ~(1 << (c & 7));
  }
}

@end
@interface NSMutableCharacterSet : FWCharSet
@end
@implementation NSMutableCharacterSet

+ (id)alloc {
  return [super alloc];
}

- (id)init {
  _bits = calloc(8192, 1);
  return self;
}

@end

// ---- NSError, NSException
@interface NSError : NSObject {
@public
  id _domain, _info;
  NSInteger _code;
}
@end
@implementation NSError

+ (id)errorWithDomain:(id)d code:(NSInteger)c userInfo:(id)u {
  NSError *e = [[self alloc] init];
  e->_domain = [d copy];
  e->_code = c;
  e->_info = [u retain];
  return [e autorelease];
}

- (id)initWithDomain:(id)d code:(NSInteger)c userInfo:(id)u {
  _domain = [d copy];
  _code = c;
  _info = [u retain];
  return self;
}

- (void)dealloc {
  [_domain release];
  [_info release];
  [super dealloc];
}

- (id)domain {
  return _domain;
}

- (NSInteger)code {
  return _code;
}

- (id)userInfo {
  return _info;
}

- (id)localizedDescription {
  id d = [_info objectForKey:@"NSLocalizedDescription"];
  return d ? d : [NSString stringWithFormat:@"%@ error %d", _domain, _code];
}

- (id)description {
  return [self localizedDescription];
}

@end
@interface NSException : NSObject {
@public
  id _name, _reason, _info;
}
@end
@implementation NSException

+ (id)exceptionWithName:(id)n reason:(id)r userInfo:(id)u {
  NSException *e = [[self alloc] init];
  e->_name = [n copy];
  e->_reason = [r copy];
  e->_info = [u retain];
  return [e autorelease];
}

+ (void)raise:(id)name format:(id)fmt, ... {
  va_list ap;
  va_start(ap, fmt);
  id s = [[NSString alloc] initWithFormat:fmt arguments:ap];
  va_end(ap);
  char b[512];
  snprintf(b, sizeof b, "%s: %s", fw_utf8(name), fw_utf8(s));
  host_objc_unimpl("NSException raise", b);
}

- (void)raise {
  char b[512];
  snprintf(b, sizeof b, "%s: %s", fw_utf8(_name), fw_utf8(_reason));
  host_objc_unimpl("NSException raise", b);
}

- (id)name {
  return _name;
}

- (id)reason {
  return _reason;
}

- (id)userInfo {
  return _info;
}

@end
