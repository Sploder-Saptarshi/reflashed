// CFString
#include "CoreFoundation.h"

static const struct {
  CFStringEncoding e;
  unsigned cp;
} kPages[] = {{kCFStringEncodingDOSJapanese, 932},     {kCFStringEncodingShiftJIS, 932},
              {kCFStringEncodingGB_18030_2000, 54936}, {kCFStringEncodingBig5, 950},
              {kCFStringEncodingEUC_KR, 949},          {kCFStringEncodingWindowsLatin2, 1250}};

static unsigned codepage(CFStringEncoding e) {
  for (unsigned i = 0; i < sizeof kPages / sizeof *kPages; i++) {
    if (kPages[i].e == e) {
      return kPages[i].cp;
    }
  }
  return (e >> 28) == 4 ? e & 0xfffffff : 0;
}

// src/player/host/language/code-pages.ts
int host_decode(unsigned cp, const void *b, int n, unichar *out, int max);
int host_encode(unsigned cp, const unichar *c, int n, int loss, unsigned char *out, int max);

static NSUInteger nsenc(CFStringEncoding e) {
  switch (e) {
  case kCFStringEncodingUTF8: return 4;
  case kCFStringEncodingASCII: return 1;
  case kCFStringEncodingISOLatin1: return 5;
  case kCFStringEncodingWindowsLatin1: return 12;
  case kCFStringEncodingMacRoman: return 30;
  case kCFStringEncodingUnicode: return 10;
  case kCFStringEncodingUTF16LE: return 0x94000100;
  case kCFStringEncodingUTF16BE: return 0x90000100;
  }
  return codepage(e) ? 0x40000000 | codepage(e) : 0;
}

CFStringRef CFStringCreateWithCString(void *al, const char *s, CFStringEncoding e) {
  (void)al;
  NSUInteger n = nsenc(e);
  return s ? [[NSString alloc] initWithBytes:s length:strlen(s) encoding:n ? n : 4] : nil;
}

CFStringRef CFStringCreateWithBytes(void *al, const void *b, CFIndex n, CFStringEncoding e, BOOL bom) {
  (void)al;
  (void)bom;
  NSUInteger k = nsenc(e);
  return [[NSString alloc] initWithBytes:b length:n encoding:k ? k : 4];
}

CFStringRef CFStringCreateWithCharacters(void *al, const unichar *c, CFIndex n) {
  (void)al;
  return [[NSString alloc] initWithCharacters:c length:n];
}

CFStringRef CFStringCreateCopy(void *al, CFStringRef s) {
  (void)al;
  return [s copy];
}

CFMutableStringRef CFStringCreateMutable(void *al, CFIndex max) {
  (void)al;
  (void)max;
  return [[NSMutableString alloc] init];
}

CFIndex CFStringGetLength(CFStringRef s) {
  return (CFIndex)[s length];
}

unichar CFStringGetCharacterAtIndex(CFStringRef s, CFIndex i) {
  return [s characterAtIndex:i];
}

void CFStringGetCharacters(CFStringRef s, CFRange r, unichar *b) {
  [s getCharacters:b range:(NSRange){r.location, r.length}];
}

// allowed by the API: callers fall back
const char *CFStringGetCStringPtr(CFStringRef s, CFStringEncoding e) {
  (void)s;
  (void)e;
  return 0;
}

// as on Windows
CFStringEncoding CFStringGetSystemEncoding(void) {
  return kCFStringEncodingWindowsLatin1;
}

CFIndex CFStringGetMaximumSizeForEncoding(CFIndex n, CFStringEncoding e) {
  return e == kCFStringEncodingUTF8 ? n * 3
         : (e == kCFStringEncodingUnicode || e == kCFStringEncodingUTF16LE || e == kCFStringEncodingUTF16BE)
             ? n * 2
             : n;
}

BOOL CFStringGetCString(CFStringRef s, char *buf, CFIndex size, CFStringEncoding e) {
  if (!s || size <= 0) {
    return NO;
  }
  NSUInteger k = nsenc(e);
  const char *c = [s cStringUsingEncoding:k ? k : 4];
  if (!c) {
    return NO;
  }
  size_t n = strlen(c);
  if ((CFIndex)n + 1 > size) {
    return NO;
  }
  memcpy(buf, c, n + 1);
  return YES;
}

// encode a range into buf; returns characters converted, *used bytes
CFIndex CFStringGetBytes(CFStringRef s, CFRange r, CFStringEncoding e, unsigned char lossByte, BOOL extRep,
                         unsigned char *buf, CFIndex max, CFIndex *used) {
  (void)extRep;
  unichar tmp[64];
  const unichar *c = fw_strchars(s, tmp, 64) + r.location;
  CFIndex k = 0, i = 0;
  // MacRoman: the player's "system code page"
  unsigned cp = e == kCFStringEncodingWindowsLatin1 || e == kCFStringEncodingMacRoman ? 1252 : codepage(e);
  if (cp) {
    while (i < r.length && c[i] < 0x80) {
      i++;
    }
    if (i < r.length || (cp >= 50000 && cp < 52000)) {
      int n = host_encode(cp, c, r.length, lossByte, buf, buf ? max : 0);
      if (n >= 0) {
        if (used) {
          *used = n;
        }
        return r.length;
      }
    }
    i = 0;
  }
  for (; i < r.length; i++) {
    unsigned u = c[i];
    unsigned char o[4];
    int n = 0;
    if (e == kCFStringEncodingUTF8) {
      if (u >= 0xd800 && u < 0xdc00 && i + 1 < r.length) {
        u = 0x10000 + ((u - 0xd800) << 10) + (c[i + 1] - 0xdc00);
      }
      if (u < 0x80) {
        o[n++] = u;
      } else if (u < 0x800) {
        o[n++] = 0xc0 | (u >> 6);
        o[n++] = 0x80 | (u & 63);
      } else if (u < 0x10000) {
        o[n++] = 0xe0 | (u >> 12);
        o[n++] = 0x80 | ((u >> 6) & 63);
        o[n++] = 0x80 | (u & 63);
      } else {
        o[n++] = 0xf0 | (u >> 18);
        o[n++] = 0x80 | ((u >> 12) & 63);
        o[n++] = 0x80 | ((u >> 6) & 63);
        o[n++] = 0x80 | (u & 63);
      }
    } else if (e == kCFStringEncodingUnicode || e == kCFStringEncodingUTF16LE) {
      o[n++] = u & 255;
      o[n++] = u >> 8;
    } else if (e == kCFStringEncodingUTF16BE) {
      o[n++] = u >> 8;
      o[n++] = u & 255;
    } else {
      unsigned lim = e == kCFStringEncodingASCII ? 0x80 : 0x100;
      if (u < lim) {
        o[n++] = u;
      } else if (lossByte) {
        o[n++] = lossByte;
      } else {
        break;
      }
    }
    if (buf && k + n > max) {
      break;
    }
    if (buf) {
      memcpy(buf + k, o, n);
    }
    k += n;
    if (u >= 0x10000) {
      i++;
    }
  }
  if (used) {
    *used = k;
  }
  return i;
}

void CFStringAppend(CFMutableStringRef s, CFStringRef a) {
  [s appendString:a];
}

void CFStringAppendCString(CFMutableStringRef s, const char *c, CFStringEncoding e) {
  id t = CFStringCreateWithCString(0, c, e);
  [s appendString:t];
  [t release];
}

void CFStringAppendCharacters(CFMutableStringRef s, const unichar *c, CFIndex n) {
  id t = [[NSString alloc] initWithCharacters:c length:n];
  [s appendString:t];
  [t release];
}

void CFStringLowercase(CFMutableStringRef s, CFLocaleRef l) {
  (void)l;
  [s setString:[s lowercaseString]];
}

void CFStringUppercase(CFMutableStringRef s, CFLocaleRef l) {
  (void)l;
  [s setString:[s uppercaseString]];
}

// strings are kept as given: composed input stays composed
void CFStringNormalize(CFMutableStringRef s, int form) {
  (void)s;
  (void)form;
}

int CFStringCompare(CFStringRef a, CFStringRef b, unsigned opts) {
  return [a compare:b options:(opts & 1) | ((opts & 64) ? 64 : 0)];
}

// src/player/host/language/locale.ts: Intl.Collator
int host_collate(const unichar *a, int an, const unichar *b, int bn, unsigned opts, const char *locale);
CFStringRef CFLocaleGetIdentifier(CFLocaleRef l);

int CFStringCompareWithOptionsAndLocale(CFStringRef a, CFStringRef b, CFRange r, unsigned opts,
                                        CFLocaleRef l) {
  // 32: kCFCompareLocalized
  if (!(opts & 32)) {
    return [a compare:b options:(opts & 1) | ((opts & 64) ? 64 : 0) range:(NSRange){r.location, r.length}];
  }
  unichar t1[64], t2[64];
  return host_collate(fw_strchars(a, t1, 64) + r.location, r.length, fw_strchars(b, t2, 64), fw_strlen(b),
                      opts, l ? [CFLocaleGetIdentifier(l) UTF8String] : "en-US");
}

unsigned CFStringConvertEncodingToWindowsCodepage(CFStringEncoding e) {
  switch (e) {
  case kCFStringEncodingUTF8: return 65001;
  case kCFStringEncodingWindowsLatin1: return 1252;
  case kCFStringEncodingISOLatin1: return 28591;
  case kCFStringEncodingASCII: return 20127;
  case kCFStringEncodingMacRoman: return 10000;
  }
  return codepage(e) ? codepage(e) : 65001;
}

CFStringEncoding CFStringConvertWindowsCodepageToEncoding(unsigned cp) {
  switch (cp) {
  case 65001: return kCFStringEncodingUTF8;
  case 1252: return kCFStringEncodingWindowsLatin1;
  case 28591: return kCFStringEncodingISOLatin1;
  case 20127: return kCFStringEncodingASCII;
  }
  for (unsigned i = 0; i < sizeof kPages / sizeof *kPages; i++) {
    if (kPages[i].cp == cp) {
      return kPages[i].e;
    }
  }
  // kCFStringEncodingInvalidId
  return host_decode(cp, "", 0, 0, 0) == 0 ? 0x40000000 | cp : 0xffffffffu;
}
