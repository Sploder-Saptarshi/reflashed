// Property lists: XML and binary (bplist00) reading, XML writing; NSPropertyListSerialization.
#include "frameworks.h"

@interface NSDate : NSObject
+ (id)dateWithTimeIntervalSinceReferenceDate:(double)t;
- (double)timeIntervalSinceReferenceDate;
@end

@interface NSDictionary (PL)
- (id)allKeys;
@end

// ---- XML
typedef struct {
  const char *p, *e;
} xr;

static void skipws(xr *r) {
  while (r->p < r->e && (*r->p == ' ' || *r->p == '\t' || *r->p == '\n' || *r->p == '\r')) {
    r->p++;
  }
}

static void skipmeta(xr *r) {  // <?xml ...?>, <!DOCTYPE ...>, comments
  for (;;) {
    skipws(r);
    if (r->p + 1 < r->e && r->p[0] == '<' && (r->p[1] == '?' || r->p[1] == '!')) {
      if (r->p + 3 < r->e && r->p[2] == '-' && r->p[3] == '-') {
        const char *q = r->p + 4;
        while (q + 2 < r->e && !(q[0] == '-' && q[1] == '-' && q[2] == '>')) {
          q++;
        }
        r->p = q + 3;
      } else {
        while (r->p < r->e && *r->p != '>') {
          r->p++;
        }
        r->p++;
      }
    } else {
      return;
    }
  }
}

static int tag(xr *r, char *name, int n, int *close, int *empty) {
  skipmeta(r);
  if (r->p >= r->e || *r->p != '<') {
    return 0;
  }
  r->p++;
  *close = 0;
  *empty = 0;
  if (*r->p == '/') {
    *close = 1;
    r->p++;
  }
  int k = 0;
  while (r->p < r->e && *r->p != '>' && *r->p != ' ' && *r->p != '/' && k < n - 1) {
    name[k++] = *r->p++;
  }
  name[k] = 0;
  while (r->p < r->e && *r->p != '>') {
    if (*r->p == '/') {
      *empty = 1;
    }
    r->p++;
  }
  r->p++;
  return 1;
}

static id text(xr *r) {  // up to the next '<', with entities decoded
  const char *s = r->p;
  while (r->p < r->e && *r->p != '<') {
    r->p++;
  }
  size_t n = r->p - s;
  char *b = malloc(n + 1);
  size_t k = 0;
  for (size_t i = 0; i < n; i++) {
    if (s[i] == '&') {
      if (!strncmp(s + i, "&lt;", 4)) {
        b[k++] = '<';
        i += 3;
        continue;
      }
      if (!strncmp(s + i, "&gt;", 4)) {
        b[k++] = '>';
        i += 3;
        continue;
      }
      if (!strncmp(s + i, "&amp;", 5)) {
        b[k++] = '&';
        i += 4;
        continue;
      }
      if (!strncmp(s + i, "&quot;", 6)) {
        b[k++] = '"';
        i += 5;
        continue;
      }
      if (!strncmp(s + i, "&apos;", 6)) {
        b[k++] = '\'';
        i += 5;
        continue;
      }
      if (s[i + 1] == '#') {
        unsigned v = 0;
        size_t j = i + 2;
        int hex = s[j] == 'x';
        if (hex) {
          j++;
        }
        for (; j < n && s[j] != ';'; j++) {
          v = hex ? v * 16 + (s[j] <= '9' ? s[j] - '0' : (s[j] | 32) - 'a' + 10) : v * 10 + (s[j] - '0');
        }
        if (v < 0x80) {
          b[k++] = (char)v;
        } else if (v < 0x800) {
          b[k++] = 0xc0 | (v >> 6);
          b[k++] = 0x80 | (v & 63);
        } else {
          b[k++] = 0xe0 | (v >> 12);
          b[k++] = 0x80 | ((v >> 6) & 63);
          b[k++] = 0x80 | (v & 63);
        }
        i = j;
        continue;
      }
    }
    b[k++] = s[i];
  }
  b[k] = 0;
  id str = fw_str(b);
  free(b);
  return str;
}

static id b64decode(id s);
static id xval(xr *r);

static id xval_tag(xr *r, const char *t, int empty) {
  char nm[32];
  int close, emp;
  if (!strcmp(t, "dict")) {
    id d = [NSMutableDictionary dictionary];
    if (empty) {
      return d;
    }
    for (;;) {
      if (!tag(r, nm, 32, &close, &emp)) {
        return d;
      }
      if (close) {
        return d;  // </dict>
      }
      // </key>
      id k = emp ? @"" : text(r);
      tag(r, nm, 32, &close, &emp);
      if (!tag(r, nm, 32, &close, &emp)) {
        return d;
      }
      id v = xval_tag(r, nm, emp);
      if (v && k) {
        [d setObject:v forKey:k];
      }
    }
  }
  if (!strcmp(t, "array")) {
    id a = [NSMutableArray array];
    if (empty) {
      return a;
    }
    for (;;) {
      if (!tag(r, nm, 32, &close, &emp) || close) {
        return a;
      }
      id v = xval_tag(r, nm, emp);
      if (v) {
        [a addObject:v];
      }
    }
  }
  if (!strcmp(t, "true")) {
    return [NSNumber numberWithBool:YES];
  }
  if (!strcmp(t, "false")) {
    return [NSNumber numberWithBool:NO];
  }
  id s = empty ? @"" : text(r);
  if (!empty) {
    tag(r, nm, 32, &close, &emp);
  }
  if (!strcmp(t, "string") || !strcmp(t, "key")) {
    return s;
  }
  if (!strcmp(t, "integer")) {
    return [NSNumber numberWithLongLong:[s longLongValue]];
  }
  if (!strcmp(t, "real")) {
    return [NSNumber numberWithDouble:[s doubleValue]];
  }
  if (!strcmp(t, "data")) {
    return b64decode(s);
  }
  if (!strcmp(t, "date")) {
    return [NSDate dateWithTimeIntervalSinceReferenceDate:0];
  }
  return s;
}

static id xval(xr *r) {
  char nm[32];
  int close, emp;
  if (!tag(r, nm, 32, &close, &emp)) {
    return nil;
  }
  return xval_tag(r, nm, emp);
}

static id parse_xml(const char *p, size_t n) {
  xr r = {p, p + n};
  char nm[32];
  int close, emp;
  if (!tag(&r, nm, 32, &close, &emp)) {
    return nil;
  }
  if (!strcmp(nm, "plist")) {
    return xval(&r);
  }
  return xval_tag(&r, nm, emp);
}

static id b64decode(id s) {
  const char *u = [s UTF8String];
  size_t n = strlen(u);
  unsigned char *o = malloc(n * 3 / 4 + 4);
  size_t k = 0;
  unsigned acc = 0;
  int bits = 0;
  for (size_t i = 0; i < n; i++) {
    int c = u[i], v = c >= 'A' && c <= 'Z'   ? c - 'A'
                      : c >= 'a' && c <= 'z' ? c - 'a' + 26
                      : c >= '0' && c <= '9' ? c - '0' + 52
                      : c == '+'             ? 62
                      : c == '/'             ? 63
                                             : -1;
    if (v < 0) {
      continue;
    }
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      o[k++] = (acc >> bits) & 255;
    }
  }
  return [NSData dataWithBytesNoCopy:o length:k freeWhenDone:YES];
}

// ---- binary plist
typedef struct {
  const unsigned char *b;
  size_t n;
  int osz, rsz;
  uint64_t nobj, top, offs;
} bp;

static uint64_t be(const unsigned char *p, int n) {
  uint64_t v = 0;
  while (n--) {
    v = v << 8 | *p++;
  }
  return v;
}

static id bobj(bp *P, uint64_t ref, int depth);

static uint64_t blen(bp *P, const unsigned char **p, int low) {
  if (low != 15) {
    return low;
  }
  int marker = **p;
  (*p)++;
  int sz = 1 << (marker & 15);
  uint64_t v = be(*p, sz);
  *p += sz;
  (void)P;
  return v;
}

static id bobj(bp *P, uint64_t ref, int depth) {
  if (ref >= P->nobj || depth > 64) {
    return nil;
  }
  uint64_t off = be(P->b + P->offs + ref * P->osz, P->osz);
  if (off >= P->n) {
    return nil;
  }
  const unsigned char *p = P->b + off;
  int m = *p++, hi = m >> 4, lo = m & 15;
  switch (hi) {
  case 0: return lo == 8 ? [NSNumber numberWithBool:NO] : lo == 9 ? [NSNumber numberWithBool:YES] : nil;
  case 1: {
    int n = 1 << lo;
    uint64_t v = be(p, n);
    return [NSNumber numberWithLongLong:n == 8   ? (long long)v
                                        : n == 4 ? (long long)(uint32_t)v
                                                 : (long long)v];
  }
  case 2: {
    if (lo == 2) {
      uint32_t v = (uint32_t)be(p, 4);
      float f;
      memcpy(&f, &v, 4);
      return [NSNumber numberWithDouble:f];
    }
    uint64_t v = be(p, 8);
    double d;
    memcpy(&d, &v, 8);
    return [NSNumber numberWithDouble:d];
  }
  case 3: {
    uint64_t v = be(p, 8);
    double d;
    memcpy(&d, &v, 8);
    return [NSDate dateWithTimeIntervalSinceReferenceDate:d];
  }
  case 4: {
    uint64_t n = blen(P, &p, lo);
    return [NSData dataWithBytes:p length:n];
  }
  case 5: {
    uint64_t n = blen(P, &p, lo);
    return [[[NSString alloc] initWithBytes:p length:n encoding:1] autorelease];
  }
  case 6: {
    uint64_t n = blen(P, &p, lo);
    unichar *c = malloc(n * 2 + 2);
    for (uint64_t i = 0; i < n; i++) {
      c[i] = (unichar)be(p + 2 * i, 2);
    }
    id s = fw_strn(c, n);
    free(c);
    return s;
  }
  case 10: {
    uint64_t n = blen(P, &p, lo);
    id a = [NSMutableArray array];
    for (uint64_t i = 0; i < n; i++) {
      id v = bobj(P, be(p + i * P->rsz, P->rsz), depth + 1);
      if (v) {
        [a addObject:v];
      }
    }
    return a;
  }
  case 13: {
    uint64_t n = blen(P, &p, lo);
    id d = [NSMutableDictionary dictionary];
    for (uint64_t i = 0; i < n; i++) {
      id k = bobj(P, be(p + i * P->rsz, P->rsz), depth + 1),
         v = bobj(P, be(p + (n + i) * P->rsz, P->rsz), depth + 1);
      if (k && v) {
        [d setObject:v forKey:k];
      }
    }
    return d;
  }
  }
  return nil;
}

static id parse_bin(const unsigned char *b, size_t n) {
  if (n < 40) {
    return nil;
  }
  const unsigned char *t = b + n - 32;
  bp P = {b, n, t[6], t[7], be(t + 8, 8), be(t + 16, 8), be(t + 24, 8)};
  if (P.offs + P.nobj * P.osz > n) {
    return nil;
  }
  return bobj(&P, P.top, 0);
}

id fw_plist_parse(const void *b, size_t n) {
  if (n >= 8 && !memcmp(b, "bplist00", 8)) {
    return parse_bin(b, n);
  }
  return parse_xml(b, n);
}

id fw_plist_read_file(id path) {
  id d = [NSData dataWithContentsOfFile:path];
  return d ? fw_plist_parse([d bytes], [d length]) : nil;
}

// ---- XML writing
static void esc(id out, id s) {
  s = [[[s stringByReplacingOccurrencesOfString:@"&" withString:@"&amp;"]
      stringByReplacingOccurrencesOfString:@"<"
                                withString:@"&lt;"] stringByReplacingOccurrencesOfString:@">"
                                                                              withString:@"&gt;"];
  [out appendString:s];
}

static void wval(id out, id v) {
  if ([v isKindOfClass:objc_lookUpClass("NSString")]) {
    [out appendString:@"<string>"];
    esc(out, v);
    [out appendString:@"</string>"];
  } else if ([v isKindOfClass:objc_lookUpClass("NSNumber")]) {
    const char *t = [v objCType];
    if (t[0] == 'c') {
      [out appendString:[v boolValue] ? @"<true/>" : @"<false/>"];
    } else if (t[0] == 'd') {
      [out appendFormat:@"<real>%@</real>", [v description]];
    } else {
      [out appendFormat:@"<integer>%lld</integer>", [v longLongValue]];
    }
  } else if ([v isKindOfClass:objc_lookUpClass("NSDictionary")]) {
    [out appendString:@"<dict>"];
    for (id k in [v allKeys]) {
      [out appendString:@"<key>"];
      esc(out, k);
      [out appendString:@"</key>"];
      wval(out, [v objectForKey:k]);
    }
    [out appendString:@"</dict>"];
  } else if ([v isKindOfClass:objc_lookUpClass("NSArray")]) {
    [out appendString:@"<array>"];
    for (id o in v) {
      wval(out, o);
    }
    [out appendString:@"</array>"];
  } else if ([v isKindOfClass:objc_lookUpClass("NSData")]) {
    static const char *T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *p = [v bytes];
    NSUInteger n = [v length];
    [out appendString:@"<data>"];
    for (NSUInteger i = 0; i < n; i += 3) {
      unsigned x = p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
      char q[5];
      q[0] = T[x >> 18];
      q[1] = T[(x >> 12) & 63];
      q[2] = i + 1 < n ? T[(x >> 6) & 63] : '=';
      q[3] = i + 2 < n ? T[x & 63] : '=';
      q[4] = 0;
      [out appendString:fw_str(q)];
    }
    [out appendString:@"</data>"];
  } else if ([v isKindOfClass:objc_lookUpClass("NSDate")]) {
    [out appendFormat:@"<real>%f</real>", [v timeIntervalSinceReferenceDate]];
  }
}

id fw_plist_xml(id v) {
  id out = [NSMutableString
      stringWithString:@"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">"];
  wval(out, v);
  [out appendString:@"</plist>\n"];
  return out;
}

@interface NSPropertyListSerialization : NSObject
@end

@implementation NSPropertyListSerialization

+ (id)propertyListWithData:(id)d options:(NSUInteger)o format:(NSUInteger *)f error:(id *)e {
  if (e) {
    *e = nil;
  }
  id r = fw_plist_parse([d bytes], [d length]);
  if (f) {
    *f = [d length] >= 8 && !memcmp([d bytes], "bplist00", 8) ? 200 : 100;
  }
  return (o & 1) || (o & 2) ? [[r mutableCopy] autorelease] : r;
}

+ (id)propertyListFromData:(id)d
          mutabilityOption:(NSUInteger)o
                    format:(NSUInteger *)f
          errorDescription:(id *)e {
  return [self propertyListWithData:d options:o format:f error:e];
}

+ (id)dataWithPropertyList:(id)p format:(NSUInteger)f options:(NSUInteger)o error:(id *)e {
  (void)f;
  (void)o;
  if (e) {
    *e = nil;
  }
  return [fw_plist_xml(p) dataUsingEncoding:4];
}

+ (id)dataFromPropertyList:(id)p format:(NSUInteger)f errorDescription:(id *)e {
  return [self dataWithPropertyList:p format:f options:0 error:e];
}

+ (BOOL)propertyList:(id)p isValidForFormat:(NSUInteger)f {
  (void)p;
  (void)f;
  return YES;
}

@end
