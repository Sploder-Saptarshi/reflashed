// NSData and NSMutableData
#include "frameworks.h"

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
