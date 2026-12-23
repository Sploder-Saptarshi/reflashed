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

+ (id)stringWithCString:(const char *)s encoding:(NSUInteger)e {
  return [[[self alloc] initWithCString:s encoding:e] autorelease];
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

+ (id)stringWithFormat:(id)fmt, ... {
  va_list ap;
  va_start(ap, fmt);
  id r = [[self alloc] initWithFormat:fmt arguments:ap];
  va_end(ap);
  return [r autorelease];
}

+ (id)stringWithFileSystemRepresentation:(const char *)s length:(NSUInteger)n {
  return [[[self alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding] autorelease];
}

+ (id)stringWithContentsOfFile:(id)path encoding:(NSUInteger)e error:(id *)err {
  id d = [objc_lookUpClass("NSData") dataWithContentsOfFile:path];
  if (!d) {
    if (err) {
      *err = nil;
    }
    return nil;
  }
  return [[[self alloc] initWithData:d encoding:e] autorelease];
}

+ (id)stringWithContentsOfFile:(id)path usedEncoding:(NSUInteger *)e error:(id *)err {
  if (e) {
    *e = NSUTF8StringEncoding;
  }
  return [self stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:err];
}

- (id)description {
  return self;
}

- (NSUInteger)hash {
  NSUInteger n = [self length], h = n;
  unichar t[64];
  const unichar *c = fw_strchars(self, t, 64);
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
  unichar t1[64], t2[64];
  return !memcmp(fw_strchars(self, t1, 64), fw_strchars(o, t2, 64), n * 2);
}

- (NSComparisonResult)compare:(id)o options:(NSUInteger)opt range:(NSRange)r {
  NSUInteger m = fw_strlen(o);
  unichar t1[64], t2[64];
  const unichar *a = fw_strchars(self, t1, 64) + r.location, *b = fw_strchars(o, t2, 64);
  NSUInteger n = r.length;
  for (NSUInteger i = 0; i < n && i < m; i++) {
    if ((opt & NSNumericSearch) && a[i] >= '0' && a[i] <= '9' && b[i] >= '0' && b[i] <= '9') {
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
    if (opt & NSCaseInsensitiveSearch) {
      ca = lower(ca);
      cb = lower(cb);
    }
    if (ca != cb) {
      return ca < cb ? NSOrderedAscending : NSOrderedDescending;
    }
  }
  return n == m ? NSOrderedSame : n < m ? NSOrderedAscending : NSOrderedDescending;
}

- (NSComparisonResult)compare:(id)o options:(NSUInteger)opt {
  return [self compare:o options:opt range:(NSRange){0, [self length]}];
}

- (NSComparisonResult)compare:(id)o {
  return [self compare:o options:0];
}

- (NSComparisonResult)caseInsensitiveCompare:(id)o {
  return [self compare:o options:NSCaseInsensitiveSearch];
}

- (NSRange)rangeOfString:(id)s options:(NSUInteger)opt range:(NSRange)r {
  NSUInteger m = fw_strlen(s);
  unichar t1[64], t2[64];
  const unichar *a = fw_strchars(self, t1, 64), *b = fw_strchars(s, t2, 64);
  if (!m || m > r.length) {
    return (NSRange){NSNotFound, 0};
  }
  NSUInteger first = r.location, last = r.location + r.length - m;
  if (opt & NSAnchoredSearch) {
    if (opt & NSBackwardsSearch) {
      first = last;
    } else {
      last = first;
    }
  }
  for (NSUInteger k = 0; k <= last - first; k++) {
    NSUInteger i = (opt & NSBackwardsSearch) ? last - k : first + k, j = 0;
    for (; j < m; j++) {
      int x = a[i + j], y = b[j];
      if (opt & NSCaseInsensitiveSearch) {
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

- (NSRange)rangeOfString:(id)s options:(NSUInteger)opt {
  return [self rangeOfString:s options:opt range:(NSRange){0, [self length]}];
}

- (NSRange)rangeOfString:(id)s {
  return [self rangeOfString:s options:0];
}

- (NSRange)rangeOfCharacterFromSet:(id)set options:(NSUInteger)opt range:(NSRange)r {
  unichar t[64];
  const unichar *a = fw_strchars(self, t, 64);
  for (NSUInteger k = 0; k < r.length; k++) {
    NSUInteger i = (opt & NSBackwardsSearch) ? r.location + r.length - 1 - k : r.location + k;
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
  unichar t[64];
  return fw_strn(fw_strchars(self, t, 64) + r.location, r.length);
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

- (id)stringByAppendingFormat:(id)fmt, ... {
  va_list ap;
  va_start(ap, fmt);
  id s = [[NSStringImpl alloc] initWithFormat:fmt arguments:ap];
  va_end(ap);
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
  unichar t[64];
  const unichar *c = fw_strchars(self, t, 64);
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

- (const char *)cStringUsingEncoding:(NSUInteger)e {
  if (e == NSUTF8StringEncoding) {
    return [self UTF8String];
  }
  NSUInteger n = [self length];
  char *b = malloc(n + 1);
  unichar t[64];
  const unichar *c = fw_strchars(self, t, 64);
  for (NSUInteger i = 0; i < n; i++) {
    if (c[i] > 0xff && e != NSUTF8StringEncoding) {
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

- (BOOL)getCString:(char *)buf maxLength:(NSUInteger)max encoding:(NSUInteger)e {
  const char *s = [self cStringUsingEncoding:e];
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

- (BOOL)canBeConvertedToEncoding:(NSUInteger)e {
  return e == NSUTF8StringEncoding || e == NSUnicodeStringEncoding || [self cStringUsingEncoding:e] != 0;
}

- (NSUInteger)lengthOfBytesUsingEncoding:(NSUInteger)e {
  if (e == NSUTF8StringEncoding) {
    unichar t[64];
    return fw_utf16_to_utf8(fw_strchars(self, t, 64), [self length], 0);
  }
  if (e == NSUnicodeStringEncoding || e == NSUTF16LittleEndianStringEncoding ||
      e == NSUTF16BigEndianStringEncoding) {
    return [self length] * 2;
  }
  return [self length];
}

- (id)dataUsingEncoding:(NSUInteger)e allowLossyConversion:(BOOL)l {
  (void)l;
  Class D = objc_lookUpClass("NSData");
  if (e == NSUnicodeStringEncoding || e == NSUTF16LittleEndianStringEncoding) {
    unichar t[64];
    return [D dataWithBytes:fw_strchars(self, t, 64) length:[self length] * 2];
  }
  const char *s = e == NSUTF8StringEncoding ? [self UTF8String] : [self cStringUsingEncoding:e];
  return s ? [D dataWithBytes:s length:strlen(s)] : nil;
}

- (id)dataUsingEncoding:(NSUInteger)e {
  return [self dataUsingEncoding:e allowLossyConversion:NO];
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

// paths
- (id)pathComponents {
  id arr = [objc_lookUpClass("NSMutableArray") array];
  if ([self hasPrefix:@"/"]) {
    [arr addObject:@"/"];
  }
  for (id c in [self componentsSeparatedByString:@"/"]) {
    if ([c length]) {
      [arr addObject:c];
    }
  }
  return arr;
}

- (id)lastPathComponent {
  NSUInteger n = [self length];
  while (n > 1 && [self characterAtIndex:n - 1] == '/') {
    n--;
  }
  id s = [self substringToIndex:n];
  NSRange r = [s rangeOfString:@"/" options:NSBackwardsSearch];
  return (r.location == NSNotFound || n == 1) ? s : [s substringFromIndex:r.location + 1];
}

- (id)stringByDeletingLastPathComponent {
  NSUInteger n = [self length];
  while (n > 1 && [self characterAtIndex:n - 1] == '/') {
    n--;
  }
  id s = [self substringToIndex:n];
  NSRange r = [s rangeOfString:@"/" options:NSBackwardsSearch];
  if (r.location == NSNotFound) {
    return @"";
  }
  if (r.location == 0) {
    return @"/";
  }
  return [s substringToIndex:r.location];
}

- (id)stringByAppendingPathComponent:(id)c {
  NSUInteger n = [self length];
  if (!n) {
    return [[c copy] autorelease];
  }
  if ([self characterAtIndex:n - 1] == '/') {
    return [self stringByAppendingString:[c hasPrefix:@"/"] ? [c substringFromIndex:1] : c];
  }
  return [self stringByAppendingString:[c hasPrefix:@"/"] ? c : [@"/" stringByAppendingString:c]];
}

- (id)pathExtension {
  id l = [self lastPathComponent];
  NSRange r = [l rangeOfString:@"." options:NSBackwardsSearch];
  return (r.location == NSNotFound || r.location == 0) ? @"" : [l substringFromIndex:r.location + 1];
}

- (id)stringByDeletingPathExtension {
  id l = [self lastPathComponent];
  NSRange r = [l rangeOfString:@"." options:NSBackwardsSearch];
  if (r.location == NSNotFound || r.location == 0) {
    return self;
  }
  return [self substringToIndex:[self length] - ([l length] - r.location)];
}

- (id)stringByAppendingPathExtension:(id)e {
  return [[self stringByAppendingString:@"."] stringByAppendingString:e];
}

- (BOOL)isAbsolutePath {
  return [self hasPrefix:@"/"] || [self hasPrefix:@"~"];
}

- (id)stringByExpandingTildeInPath {
  return [self hasPrefix:@"~"] ? [@"/home" stringByAppendingString:[self substringFromIndex:1]] : self;
}

- (id)stringByStandardizingPath {
  id comps = [self pathComponents];
  id out = [objc_lookUpClass("NSMutableArray") array];
  for (id c in comps) {
    if ([c isEqualToString:@"."]) {
      continue;
    }
    if ([c isEqualToString:@".."] && [out count] && ![[out lastObject] isEqualToString:@"/"]) {
      [out removeLastObject];
      continue;
    }
    [out addObject:c];
  }
  NSStringImpl *r = [[NSStringImpl alloc] init];
  for (NSUInteger i = 0; i < [out count]; i++) {
    id c = [out objectAtIndex:i];
    if (i && !(i == 1 && [[out objectAtIndex:0] isEqualToString:@"/"])) {
      [r appendString:@"/"];
    }
    [r appendString:c];
  }
  return [r autorelease];
}

- (id)stringByResolvingSymlinksInPath {
  return [self stringByStandardizingPath];
}

// percent encoding
static int strchr_(const char *s, int c) {
  for (; *s; s++) {
    if (*s == c) {
      return 1;
    }
  }
  return 0;
}

static int unreserved(unichar c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
         c == '.' || c == '~';
}

static id percentEncode(id self, id allowed) {
  const char *u = [self UTF8String];
  NSStringImpl *r = [[NSStringImpl alloc] init];
  char b[4];
  for (const unsigned char *p = (const unsigned char *)u; *p; p++) {
    BOOL ok = *p < 0x80 && (allowed ? [allowed characterIsMember:*p]
                                    : (unreserved(*p) || strchr_(":/?#[]@!$&'()*+,;=%", *p)));
    if (ok) {
      unichar c = *p;
      fw_append_utf16(r, &c, 1);
    } else {
      snprintf(b, 4, "%%%02X", *p);
      fw_append_utf8(r, b);
    }
  }
  return [r autorelease];
}

- (id)stringByAddingPercentEncodingWithAllowedCharacters:(id)set {
  return percentEncode(self, set);
}

- (id)stringByAddingPercentEscapesUsingEncoding:(NSUInteger)e {
  (void)e;
  return percentEncode(self, nil);
}

- (id)stringByRemovingPercentEncoding {
  const char *u = [self UTF8String];
  size_t n = strlen(u);
  char *o = malloc(n + 1);
  size_t k = 0;
  for (size_t i = 0; i < n; i++) {
    if (u[i] == '%' && i + 2 < n) {
      int h = 0, ok = 1;
      for (int d = 1; d <= 2; d++) {
        char c = u[i + d];
        h <<= 4;
        if (c >= '0' && c <= '9') {
          h |= c - '0';
        } else if ((c | 32) >= 'a' && (c | 32) <= 'f') {
          h |= (c | 32) - 'a' + 10;
        } else {
          ok = 0;
        }
      }
      if (ok) {
        o[k++] = (char)h;
        i += 2;
        continue;
      }
    }
    o[k++] = u[i];
  }
  o[k] = 0;
  id r = fw_str(o);
  free(o);
  return r;
}

- (id)stringByReplacingPercentEscapesUsingEncoding:(NSUInteger)e {
  (void)e;
  return [self stringByRemovingPercentEncoding];
}

- (id)propertyListFromStringsFileFormat {
  UNIMPL("propertyListFromStringsFileFormat");
  return nil;
}

- (void)getCharacters:(unichar *)b {
  [self getCharacters:b range:(NSRange){0, [self length]}];
}

- (BOOL)writeToFile:(id)path atomically:(BOOL)a encoding:(NSUInteger)e error:(id *)err {
  (void)a;
  if (err) {
    *err = nil;
  }
  return [[self dataUsingEncoding:e] writeToFile:path atomically:YES];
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
