// What the files of NSString share.
#pragma once
#include "frameworks.h"

enum {
  NSASCIIStringEncoding = 1,
  NSUTF8StringEncoding = 4,
  NSISOLatin1StringEncoding = 5,
  NSUnicodeStringEncoding = 10,
  NSUTF16LittleEndianStringEncoding = 0x94000100,
  NSUTF16BigEndianStringEncoding = 0x90000100,
  NSWindowsCP1252StringEncoding = 12,
  NSMacOSRomanStringEncoding = 30
};

enum {
  NSCaseInsensitiveSearch = 1,
  NSLiteralSearch = 2,
  NSBackwardsSearch = 4,
  NSAnchoredSearch = 8,
  NSNumericSearch = 64
};

// writes to out unless it is 0; returns the length
NSUInteger fw_utf16_to_utf8(const unichar *c, NSUInteger n, char *out);
void fw_append_utf8(NSStringImpl *to, const char *s);
void fw_append_utf16(NSStringImpl *to, const unichar *c, NSUInteger n);
