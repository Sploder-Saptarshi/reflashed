// NSString and NSMutableString: the front of the class cluster, and the methods that every string shares.
#include "NSString.h"

static int lower(unichar c) {
  return (c >= 'A' && c <= 'Z') ? c + 32 : (c >= 0xc0 && c <= 0xde && c != 0xd7) ? c + 32 : c;
}

@implementation NSString

+ (id)alloc {
  return (self == (id)objc_lookUpClass("NSString") || self == (id)objc_lookUpClass("NSMutableString"))
             ? [NSStringImpl alloc]
             : [super alloc];
}

+ (id)string {
  return [[[self alloc] init] autorelease];
}

+ (id)stringWithUTF8String:(const char *)s {
  return [[[self alloc] initWithUTF8String:s] autorelease];
}

+ (id)stringWithCString:(const char *)s encoding:(NSUInteger)encoding {
  return [[[self alloc] initWithCString:s encoding:encoding] autorelease];
}

+ (id)stringWithCString:(const char *)s {
  return [[[self alloc] initWithCString:s encoding:NSUTF8StringEncoding] autorelease];
}

+ (id)stringWithCharacters:(const unichar *)c length:(NSUInteger)n {
  return [[[self alloc] initWithCharacters:c length:n] autorelease];
}

+ (id)stringWithString:(id)s {
  return [[[self alloc] initWithString:s] autorelease];
}

+ (id)stringWithCapacity:(NSUInteger)n {
  return [[[self alloc] initWithCapacity:n] autorelease];
}

+ (id)stringWithFormat:(id)format, ... {
  va_list arguments;
  va_start(arguments, format);
  id r = [[self alloc] initWithFormat:format arguments:arguments];
  va_end(arguments);
  return [r autorelease];
}

+ (id)stringWithFileSystemRepresentation:(const char *)s length:(NSUInteger)n {
  return [[[self alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding] autorelease];
}

+ (id)stringWithContentsOfFile:(id)path encoding:(NSUInteger)encoding error:(id *)error {
  id d = [objc_lookUpClass("NSData") dataWithContentsOfFile:path];
  if (!d) {
    if (error) {
      *error = nil;
    }
    return nil;
  }
  return [[[self alloc] initWithData:d encoding:encoding] autorelease];
}

+ (id)stringWithContentsOfFile:(id)path usedEncoding:(NSUInteger *)encoding error:(id *)error {
  if (encoding) {
    *encoding = NSUTF8StringEncoding;
  }
  return [self stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:error];
}

- (id)description {
  return self;
}

- (NSUInteger)hash {
  NSUInteger n = [self length], h = n;
  unichar room[64];
  const unichar *c = fw_strchars(self, room, 64);
  for (NSUInteger i = 0; i < n; i++) {
    h = h * 31 + c[i];
  }
  return h;
}

- (BOOL)isEqual:(id)o {
  return o == self || ([o isKindOfClass:objc_lookUpClass("NSString")] && [self isEqualToString:o]);
}

- (BOOL)isEqualToString:(id)o {
  if (o == self) {
    return YES;
  }
  if (!o) {
    return NO;
  }
  NSUInteger n = [self length];
  if (n != [o length]) {
    return NO;
  }
  unichar room1[64], room2[64];
  return !memcmp(fw_strchars(self, room1, 64), fw_strchars(o, room2, 64), n * 2);
}

- (NSComparisonResult)compare:(id)o options:(NSUInteger)options range:(NSRange)r {
  NSUInteger m = fw_strlen(o);
  unichar room1[64], room2[64];
  const unichar *a = fw_strchars(self, room1, 64) + r.location, *b = fw_strchars(o, room2, 64);
  NSUInteger n = r.length;
  for (NSUInteger i = 0; i < n && i < m; i++) {
    if ((options & NSNumericSearch) && a[i] >= '0' && a[i] <= '9' && b[i] >= '0' && b[i] <= '9') {
      NSUInteger x = i, y = i;
      double va = 0, vb = 0;
      while (x < n && a[x] >= '0' && a[x] <= '9') {
        va = va * 10 + (a[x++] - '0');
      }
      while (y < m && b[y] >= '0' && b[y] <= '9') {
        vb = vb * 10 + (b[y++] - '0');
      }
      if (va != vb) {
        return va < vb ? NSOrderedAscending : NSOrderedDescending;
      }
      if (x != y) {
        return x < y ? NSOrderedAscending : NSOrderedDescending;
      }
      i = x - 1;
      continue;
    }
    int ca = a[i], cb = b[i];
    if (options & NSCaseInsensitiveSearch) {
      ca = lower(ca);
      cb = lower(cb);
    }
    if (ca != cb) {
      return ca < cb ? NSOrderedAscending : NSOrderedDescending;
    }
  }
  return n == m ? NSOrderedSame : n < m ? NSOrderedAscending : NSOrderedDescending;
}

- (NSComparisonResult)compare:(id)o options:(NSUInteger)options {
  return [self compare:o options:options range:(NSRange){0, [self length]}];
}

- (NSComparisonResult)compare:(id)o {
  return [self compare:o options:0];
}

- (NSComparisonResult)caseInsensitiveCompare:(id)o {
  return [self compare:o options:NSCaseInsensitiveSearch];
}

- (NSRange)rangeOfString:(id)s options:(NSUInteger)options range:(NSRange)r {
  NSUInteger m = fw_strlen(s);
  unichar room1[64], room2[64];
  const unichar *a = fw_strchars(self, room1, 64), *b = fw_strchars(s, room2, 64);
  if (!m || m > r.length) {
    return (NSRange){NSNotFound, 0};
  }
  NSUInteger first = r.location, last = r.location + r.length - m;
  if (options & NSAnchoredSearch) {
    if (options & NSBackwardsSearch) {
      first = last;
    } else {
      last = first;
    }
  }
  for (NSUInteger k = 0; k <= last - first; k++) {
    NSUInteger i = (options & NSBackwardsSearch) ? last - k : first + k, j = 0;
    for (; j < m; j++) {
      int x = a[i + j], y = b[j];
      if (options & NSCaseInsensitiveSearch) {
        x = lower(x);
        y = lower(y);
      }
      if (x != y) {
        break;
      }
    }
    if (j == m) {
      return (NSRange){i, m};
    }
  }
  return (NSRange){NSNotFound, 0};
}

- (NSRange)rangeOfString:(id)s options:(NSUInteger)options {
  return [self rangeOfString:s options:options range:(NSRange){0, [self length]}];
}

- (NSRange)rangeOfString:(id)s {
  return [self rangeOfString:s options:0];
}

- (NSRange)rangeOfCharacterFromSet:(id)set options:(NSUInteger)options range:(NSRange)r {
  unichar room[64];
  const unichar *a = fw_strchars(self, room, 64);
  for (NSUInteger k = 0; k < r.length; k++) {
    NSUInteger i = (options & NSBackwardsSearch) ? r.location + r.length - 1 - k : r.location + k;
    if ([set characterIsMember:a[i]]) {
      return (NSRange){i, 1};
    }
  }
  return (NSRange){NSNotFound, 0};
}

- (NSRange)rangeOfCharacterFromSet:(id)set options:(NSUInteger)o {
  return [self rangeOfCharacterFromSet:set options:o range:(NSRange){0, [self length]}];
}

- (NSRange)rangeOfCharacterFromSet:(id)set {
  return [self rangeOfCharacterFromSet:set options:0];
}

- (BOOL)hasPrefix:(id)p {
  NSUInteger m = fw_strlen(p);
  return m && m <= [self length] && [self rangeOfString:p options:NSAnchoredSearch].location == 0;
}

- (BOOL)hasSuffix:(id)p {
  NSUInteger m = fw_strlen(p), n = [self length];
  return m && m <= n && [self rangeOfString:p options:NSAnchoredSearch | NSBackwardsSearch].location == n - m;
}

- (id)substringWithRange:(NSRange)r {
  unichar room[64];
  return fw_strn(fw_strchars(self, room, 64) + r.location, r.length);
}

- (id)substringFromIndex:(NSUInteger)i {
  return [self substringWithRange:(NSRange){i, [self length] - i}];
}

- (id)substringToIndex:(NSUInteger)i {
  return [self substringWithRange:(NSRange){0, i}];
}

- (id)stringByAppendingString:(id)s {
  NSStringImpl *r = [[NSStringImpl alloc] initWithString:self];
  [r appendString:s];
  return [r autorelease];
}

- (id)stringByAppendingFormat:(id)format, ... {
  va_list arguments;
  va_start(arguments, format);
  id s = [[NSStringImpl alloc] initWithFormat:format arguments:arguments];
  va_end(arguments);
  id r = [self stringByAppendingString:s];
  [s release];
  return r;
}

- (id)stringByReplacingOccurrencesOfString:(id)a withString:(id)b {
  NSStringImpl *r = [[NSStringImpl alloc] initWithString:self];
  NSUInteger from = 0, la = fw_strlen(a), lb = fw_strlen(b);
  if (!la) {
    return [r autorelease];
  }
  for (;;) {
    NSRange f = [r rangeOfString:a options:0 range:(NSRange){from, [r length] - from}];
    if (f.location == NSNotFound) {
      break;
    }
    [r replaceCharactersInRange:f withString:b];
    from = f.location + lb;
  }
  return [r autorelease];
}

- (id)lowercaseString {
  NSUInteger n = [self length];
  unichar *b = malloc(n * 2 + 2);
  [self getCharacters:b range:(NSRange){0, n}];
  for (NSUInteger i = 0; i < n; i++) {
    b[i] = lower(b[i]);
  }
  id r = fw_strn(b, n);
  free(b);
  return r;
}

- (id)uppercaseString {
  NSUInteger n = [self length];
  unichar *b = malloc(n * 2 + 2);
  [self getCharacters:b range:(NSRange){0, n}];
  for (NSUInteger i = 0; i < n; i++) {
    unichar c = b[i];
    if ((c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7)) {
      b[i] = c - 32;
    }
  }
  id r = fw_strn(b, n);
  free(b);
  return r;
}

- (id)precomposedStringWithCanonicalMapping {
  return [[self copy] autorelease];
}

- (id)componentsSeparatedByString:(id)sep {
  id arr = [objc_lookUpClass("NSMutableArray") array];
  NSUInteger from = 0, n = [self length], m = fw_strlen(sep);
  for (;;) {
    NSRange f = m ? [self rangeOfString:sep options:0 range:(NSRange){from, n - from}]
                  : (NSRange){NSNotFound, 0};
    if (f.location == NSNotFound) {
      [arr addObject:[self substringFromIndex:from]];
      break;
    }
    [arr addObject:[self substringWithRange:(NSRange){from, f.location - from}]];
    from = f.location + m;
  }
  return arr;
}

- (id)stringByTrimmingCharactersInSet:(id)set {
  NSUInteger n = [self length], a = 0, b = n;
  unichar room[64];
  const unichar *c = fw_strchars(self, room, 64);
  while (a < b && [set characterIsMember:c[a]]) {
    a++;
  }
  while (b > a && [set characterIsMember:c[b - 1]]) {
    b--;
  }
  return [self substringWithRange:(NSRange){a, b - a}];
}

- (int)intValue {
  return (int)strtol(fw_utf8(self), 0, 10);
}

- (NSInteger)integerValue {
  return [self intValue];
}

- (long long)longLongValue {
  const char *s = fw_utf8(self);
  while (*s == ' ' || *s == '\t' || *s == '\n') {
    s++;
  }
  int neg = *s == '-';
  if (*s == '-' || *s == '+') {
    s++;
  }
  long long v = 0;
  while (*s >= '0' && *s <= '9') {
    v = v * 10 + (*s++ - '0');
  }
  return neg ? -v : v;
}

- (double)doubleValue {
  return strtod(fw_utf8(self), 0);
}

- (float)floatValue {
  return (float)[self doubleValue];
}

- (BOOL)boolValue {
  const char *s = fw_utf8(self);
  while (*s == ' ') {
    s++;
  }
  return *s == 'Y' || *s == 'y' || *s == 'T' || *s == 't' || (*s >= '1' && *s <= '9');
}

- (const char *)cStringUsingEncoding:(NSUInteger)encoding {
  if (encoding == NSUTF8StringEncoding) {
    return [self UTF8String];
  }
  NSUInteger n = [self length];
  char *b = malloc(n + 1);
  unichar room[64];
  const unichar *c = fw_strchars(self, room, 64);
  for (NSUInteger i = 0; i < n; i++) {
    if (c[i] > 0xff && encoding != NSUTF8StringEncoding) {
      free(b);
      return 0;
    }
    b[i] = (char)c[i];
  }
  b[n] = 0;
  [[[NSData alloc] initWithBytesNoCopy:b length:n + 1 freeWhenDone:YES] autorelease];
  return b;
}

- (const char *)cString {
  return [self UTF8String];
}

- (BOOL)getCString:(char *)buf maxLength:(NSUInteger)max encoding:(NSUInteger)encoding {
  const char *s = [self cStringUsingEncoding:encoding];
  if (!s) {
    return NO;
  }
  NSUInteger n = strlen(s);
  if (n + 1 > max) {
    return NO;
  }
  memcpy(buf, s, n + 1);
  return YES;
}

- (BOOL)canBeConvertedToEncoding:(NSUInteger)encoding {
  return encoding == NSUTF8StringEncoding || encoding == NSUnicodeStringEncoding ||
         [self cStringUsingEncoding:encoding] != 0;
}

- (NSUInteger)lengthOfBytesUsingEncoding:(NSUInteger)encoding {
  if (encoding == NSUTF8StringEncoding) {
    unichar room[64];
    return fw_utf16_to_utf8(fw_strchars(self, room, 64), [self length], 0);
  }
  if (encoding == NSUnicodeStringEncoding || encoding == NSUTF16LittleEndianStringEncoding ||
      encoding == NSUTF16BigEndianStringEncoding) {
    return [self length] * 2;
  }
  return [self length];
}

- (id)dataUsingEncoding:(NSUInteger)encoding allowLossyConversion:(BOOL)l {
  (void)l;
  Class data_class = objc_lookUpClass("NSData");
  if (encoding == NSUnicodeStringEncoding || encoding == NSUTF16LittleEndianStringEncoding) {
    unichar room[64];
    return [data_class dataWithBytes:fw_strchars(self, room, 64) length:[self length] * 2];
  }
  const char *s = encoding == NSUTF8StringEncoding ? [self UTF8String] : [self cStringUsingEncoding:encoding];
  return s ? [data_class dataWithBytes:s length:strlen(s)] : nil;
}

- (id)dataUsingEncoding:(NSUInteger)encoding {
  return [self dataUsingEncoding:encoding allowLossyConversion:NO];
}

- (const char *)fileSystemRepresentation {
  return [self UTF8String];
}

- (BOOL)getFileSystemRepresentation:(char *)b maxLength:(NSUInteger)m {
  return [self getCString:b maxLength:m encoding:NSUTF8StringEncoding];
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [[NSStringImpl alloc] initWithString:self];
}

- (id)mutableCopyWithZone:(void *)z {
  (void)z;
  return [[NSStringImpl alloc] initWithString:self];
}

- (id)stringValue {
  return self;
}

- (id)propertyListFromStringsFileFormat {
  UNIMPL("propertyListFromStringsFileFormat");
  return nil;
}

- (void)getCharacters:(unichar *)b {
  [self getCharacters:b range:(NSRange){0, [self length]}];
}

- (BOOL)writeToFile:(id)path atomically:(BOOL)a encoding:(NSUInteger)encoding error:(id *)error {
  (void)a;
  if (error) {
    *error = nil;
  }
  return [[self dataUsingEncoding:encoding] writeToFile:path atomically:YES];
}

- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)s objects:(id *)o count:(NSUInteger)n {
  (void)s;
  (void)o;
  (void)n;
  return 0;
}

@end

@implementation NSMutableString

+ (id)alloc {
  return self == (id)objc_lookUpClass("NSMutableString") ? [NSStringImpl alloc] : [super alloc];
}

@end
