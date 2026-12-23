// NSString: percent encoding, as in addresses
#include "NSString.h"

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

@implementation NSString (PercentEncoding)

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

@end
