// Formatting: the conversions of printf, %@ (description) and %C and %S (unichar).
#include "NSString.h"

static int is_utf8(const unsigned char *s) {
  while (*s) {
    int c = *s++, x = c < 0x80                ? 0
                      : c >= 0xc2 && c < 0xe0 ? 1
                      : c >= 0xe0 && c < 0xf0 ? 2
                      : c >= 0xf0 && c < 0xf5 ? 3
                                              : -1;
    if (x < 0) {
      return 0;
    }
    while (x--) {
      if ((*s++ & 0xc0) != 0x80) {
        return 0;
      }
    }
  }
  return 1;
}

// %s: UTF-8, or the system code page's bytes (SWF 5 text)
void fw_append_utf8(NSStringImpl *o, const char *u) {
  id t = [[NSStringImpl alloc]
      initWithBytes:u
             length:strlen(u)
           encoding:is_utf8((const unsigned char *)u) ? NSUTF8StringEncoding : NSWindowsCP1252StringEncoding];
  [o appendString:t];
  [t release];
}

void fw_append_utf16(NSStringImpl *o, const unichar *c, NSUInteger n) {
  id t = [[NSStringImpl alloc] initWithCharacters:c length:n];
  [o appendString:t];
  [t release];
}

static void format(NSStringImpl *o, id fmt, va_list ap) {
  NSUInteger n = fw_strlen(fmt);
  unichar tmp[256];
  const unichar *f = fw_strchars(fmt, tmp, 256);
  NSUInteger lit = 0;
  for (NSUInteger i = 0; i < n; i++) {
    if (f[i] != '%') {
      continue;
    }
    if (i > lit) {
      fw_append_utf16(o, f + lit, i - lit);
    }
    char spec[32];
    int k = 0;
    spec[k++] = '%';
    NSUInteger j = i + 1;
    while (j < n && k < 24 &&
           (f[j] == '-' || f[j] == '+' || f[j] == ' ' || f[j] == '#' || f[j] == '0' || f[j] == '\'')) {
      spec[k++] = (char)f[j++];
    }
    if (j < n && f[j] == '*') {
      k += snprintf(spec + k, 12, "%d", va_arg(ap, int));
      j++;
    }
    while (j < n && k < 24 && f[j] >= '0' && f[j] <= '9') {
      spec[k++] = (char)f[j++];
    }
    if (j < n && f[j] == '.') {
      spec[k++] = '.';
      j++;
      if (j < n && f[j] == '*') {
        k += snprintf(spec + k, 12, "%d", va_arg(ap, int));
        j++;
      }
      while (j < n && k < 24 && f[j] >= '0' && f[j] <= '9') {
        spec[k++] = (char)f[j++];
      }
    }
    int lng = 0;  // 0 int, 1 long (32-bit), 2 long long, 3 short/char, 4 size_t
    while (j < n && (f[j] == 'l' || f[j] == 'h' || f[j] == 'q' || f[j] == 'z' || f[j] == 't' || f[j] == 'j' ||
                     f[j] == 'L')) {
      if (f[j] == 'l') {
        lng = lng == 1 ? 2 : 1;
      } else if (f[j] == 'q' || f[j] == 'j') {
        lng = 2;
      } else if (f[j] == 'h') {
        lng = 3;
      } else if (f[j] == 'z' || f[j] == 't') {
        lng = 4;
      }
      j++;
    }
    if (j >= n) {
      lit = n;
      break;
    }
    unichar c = f[j];
    char buf[512];
    switch (c) {
    case '@': {
      id v = va_arg(ap, id);
      fw_append_utf8(o, v ? fw_utf8([v description]) : "(null)");
      break;
    }
    case '%': fw_append_utf8(o, "%"); break;
    case 'd':
    case 'i':
    case 'u':
    case 'x':
    case 'X':
    case 'o':
    case 'c':
      if (lng == 2) {
        spec[k++] = 'l';
        spec[k++] = 'l';
        spec[k++] = (char)c;
        spec[k] = 0;
        snprintf(buf, sizeof buf, spec, va_arg(ap, long long));
      } else {
        spec[k++] = (char)c;
        spec[k] = 0;
        snprintf(buf, sizeof buf, spec, va_arg(ap, int));
      }
      fw_append_utf8(o, buf);
      break;
    case 'f':
    case 'F':
    case 'e':
    case 'E':
    case 'g':
    case 'G':
    case 'a':
    case 'A':
      spec[k++] = (char)c;
      spec[k] = 0;
      snprintf(buf, sizeof buf, spec, va_arg(ap, double));
      fw_append_utf8(o, buf);
      break;
    case 's': {
      const char *s = va_arg(ap, const char *);
      if (!s) {
        s = "(null)";
      }
      // plain %s: a trace() line of any length
      if (k == 1) {
        fw_append_utf8(o, s);
        break;
      }
      spec[k++] = 's';
      spec[k] = 0;
      int m = snprintf(NULL, 0, spec, s);
      char *t = m < (int)sizeof buf ? buf : malloc(m + 1);
      snprintf(t, m + 1, spec, s);
      fw_append_utf8(o, t);
      if (t != buf) {
        free(t);
      }
      break;
    }
    case 'p':
      snprintf(buf, sizeof buf, "%p", va_arg(ap, void *));
      fw_append_utf8(o, buf);
      break;
    case 'C': {
      unichar u = (unichar)va_arg(ap, int);
      fw_append_utf16(o, &u, 1);
      break;
    }
    case 'S': {
      const unichar *u = va_arg(ap, const unichar *);
      NSUInteger m = 0;
      if (u) {
        while (u[m]) {
          m++;
        }
      }
      fw_append_utf16(o, u, m);
      break;
    }
    default: fw_append_utf16(o, f + i, j - i + 1); break;
    }
    i = j;
    lit = j + 1;
  }
  if (lit < n) {
    fw_append_utf16(o, f + lit, n - lit);
  }
}

@implementation NSStringImpl (Format)

- (id)initWithFormat:(id)fmt arguments:(va_list)ap {
  format(self, fmt, ap);
  return self;
}

@end
