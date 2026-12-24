// CFString: NSString underneath, plus the conversion to bytes.
#include "../Foundation/NSString.h"
#include "CoreFoundation.h"

// Encodings that are a Windows code page under another number
static const struct {
  CFStringEncoding encoding;
  unsigned code_page;
} code_pages[] = {{kCFStringEncodingDOSJapanese, 932},     {kCFStringEncodingShiftJIS, 932},
                  {kCFStringEncodingGB_18030_2000, 54936}, {kCFStringEncodingBig5, 950},
                  {kCFStringEncodingEUC_KR, 949},          {kCFStringEncodingWindowsLatin2, 1250}};

// 0: the encoding is none. 0x40000000 | code page stands for any other one
static unsigned code_page_of(CFStringEncoding encoding) {
  for (unsigned i = 0; i < sizeof code_pages / sizeof *code_pages; i++) {
    if (code_pages[i].encoding == encoding) {
      return code_pages[i].code_page;
    }
  }
  return (encoding >> 28) == 4 ? encoding & 0xfffffff : 0;
}

// src/player/host/language/code-pages.ts
int host_decode(unsigned cp, const void *b, int n, unichar *out, int max);
int host_encode(unsigned cp, const unichar *c, int n, int loss, unsigned char *out, int max);

// 0: unknown
static NSUInteger ns_encoding(CFStringEncoding encoding) {
  switch (encoding) {
  case kCFStringEncodingUTF8: return NSUTF8StringEncoding;
  case kCFStringEncodingASCII: return NSASCIIStringEncoding;
  case kCFStringEncodingISOLatin1: return NSISOLatin1StringEncoding;
  case kCFStringEncodingWindowsLatin1: return NSWindowsCP1252StringEncoding;
  case kCFStringEncodingMacRoman: return NSMacOSRomanStringEncoding;
  case kCFStringEncodingUnicode: return NSUnicodeStringEncoding;
  case kCFStringEncodingUTF16LE: return NSUTF16LittleEndianStringEncoding;
  case kCFStringEncodingUTF16BE: return NSUTF16BigEndianStringEncoding;
  }
  unsigned code_page = code_page_of(encoding);
  return code_page ? 0x40000000 | code_page : 0;
}

static NSUInteger ns_encoding_or_utf8(CFStringEncoding encoding) {
  NSUInteger known = ns_encoding(encoding);
  return known ? known : NSUTF8StringEncoding;
}

CFStringRef CFStringCreateWithCString(void *al, const char *s, CFStringEncoding e) {
  (void)al;
  return s ? [[NSString alloc] initWithBytes:s length:strlen(s) encoding:ns_encoding_or_utf8(e)] : nil;
}

CFStringRef CFStringCreateWithBytes(void *al, const void *b, CFIndex n, CFStringEncoding e, BOOL bom) {
  (void)al;
  (void)bom;
  return [[NSString alloc] initWithBytes:b length:n encoding:ns_encoding_or_utf8(e)];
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
  const char *c = [s cStringUsingEncoding:ns_encoding_or_utf8(e)];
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

// Writes one code point in an encoding that needs no table. Returns the number of bytes; 0: it can't be
// written
static int encode_character(uint32_t code, CFStringEncoding encoding, unsigned char loss_byte,
                            unsigned char out[4]) {
  if (encoding == kCFStringEncodingUTF8) {
    int size = code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
    static const unsigned char lead[5] = {0, 0, 0xc0, 0xe0, 0xf0};
    for (int i = size - 1; i > 0; i--) {
      out[i] = 0x80 | (code & 0x3f);
      code >>= 6;
    }
    out[0] = lead[size] | code;
    return size;
  }
  if (encoding == kCFStringEncodingUnicode || encoding == kCFStringEncodingUTF16LE) {
    out[0] = code & 0xff;
    out[1] = code >> 8;
    return 2;
  }
  if (encoding == kCFStringEncodingUTF16BE) {
    out[0] = code >> 8;
    out[1] = code & 0xff;
    return 2;
  }
  unsigned limit = encoding == kCFStringEncodingASCII ? 0x80 : 0x100;
  out[0] = code < limit ? code : loss_byte;
  return code < limit || loss_byte ? 1 : 0;
}

// Through the page's code page tables; -1: it has none for this one
static int encode_by_code_page(unsigned code_page, const unichar *characters, int length,
                               unsigned char loss_byte, unsigned char *buffer, int capacity) {
  int ascii = 0;
  while (ascii < length && characters[ascii] < 0x80) {
    ascii++;
  }
  // ASCII is itself everywhere but in the ISO 2022 code pages (50000 to 51999)
  if (ascii == length && (code_page < 50000 || code_page >= 52000)) {
    return -1;
  }
  return host_encode(code_page, characters, length, loss_byte, buffer, buffer ? capacity : 0);
}

// Encodes a range into `buffer` (NULL: only counts). Returns the characters converted; *used gets the bytes
CFIndex CFStringGetBytes(CFStringRef s, CFRange range, CFStringEncoding encoding, unsigned char loss_byte,
                         BOOL external, unsigned char *buffer, CFIndex capacity, CFIndex *used) {
  (void)external;
  unichar copy[64];
  const unichar *characters = fw_strchars(s, copy, 64) + range.location;
  // MacRoman is the player's "system code page"
  BOOL is_1252 = encoding == kCFStringEncodingWindowsLatin1 || encoding == kCFStringEncodingMacRoman;
  unsigned code_page = is_1252 ? 1252 : code_page_of(encoding);
  if (code_page) {
    int size = encode_by_code_page(code_page, characters, range.length, loss_byte, buffer, capacity);
    if (size >= 0) {
      if (used) {
        *used = size;
      }
      return range.length;
    }
  }
  CFIndex size = 0, i = 0;
  for (; i < range.length; i++) {
    uint32_t code = characters[i];
    if (encoding == kCFStringEncodingUTF8 && code >= 0xd800 && code < 0xdc00 && i + 1 < range.length) {
      code = 0x10000 + ((code - 0xd800) << 10) + (characters[i + 1] - 0xdc00);
    }
    unsigned char bytes[4];
    int count = encode_character(code, encoding, loss_byte, bytes);
    if (!count || (buffer && size + count > capacity)) {
      break;
    }
    if (buffer) {
      memcpy(buffer + size, bytes, count);
    }
    size += count;
    if (code >= 0x10000) {
      i++;
    }
  }
  if (used) {
    *used = size;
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
  return code_page_of(e) ? code_page_of(e) : 65001;
}

CFStringEncoding CFStringConvertWindowsCodepageToEncoding(unsigned cp) {
  switch (cp) {
  case 65001: return kCFStringEncodingUTF8;
  case 1252: return kCFStringEncodingWindowsLatin1;
  case 28591: return kCFStringEncodingISOLatin1;
  case 20127: return kCFStringEncodingASCII;
  }
  for (unsigned i = 0; i < sizeof code_pages / sizeof *code_pages; i++) {
    if (code_pages[i].code_page == cp) {
      return code_pages[i].encoding;
    }
  }
  // kCFStringEncodingInvalidId
  return host_decode(cp, "", 0, 0, 0) == 0 ? 0x40000000 | cp : 0xffffffffu;
}
