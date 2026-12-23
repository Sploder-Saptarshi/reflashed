// CFURL
#include "CoreFoundation.h"

CFURLRef CFURLCreateWithString(void *al, CFStringRef s, CFURLRef base) {
  (void)al;
  id u = base ? [objc_lookUpClass("NSURL") URLWithString:s relativeToURL:base]
              : [objc_lookUpClass("NSURL") URLWithString:s];
  return [u retain];
}

CFURLRef CFURLCreateAbsoluteURLWithBytes(void *al, const unsigned char *b, CFIndex n, CFStringEncoding e,
                                         CFURLRef base, BOOL useComp) {
  (void)useComp;
  id s = [CFStringCreateWithBytes(al, b, n, e, NO) autorelease];
  return CFURLCreateWithString(al, s, base);
}

CFURLRef CFURLCreateFromFileSystemRepresentation(void *al, const unsigned char *p, CFIndex n, BOOL dir) {
  (void)al;
  (void)dir;
  id s = [[[NSString alloc] initWithBytes:p length:n encoding:4] autorelease];
  return [[objc_lookUpClass("NSURL") fileURLWithPath:s] retain];
}

BOOL CFURLGetFileSystemRepresentation(CFURLRef u, BOOL resolve, unsigned char *buf, CFIndex max) {
  (void)resolve;
  const char *p = [[u path] UTF8String];
  size_t n = strlen(p);
  if ((CFIndex)n + 1 > max) {
    return NO;
  }
  memcpy(buf, p, n + 1);
  return YES;
}

CFStringRef CFURLCopyNetLocation(CFURLRef u) {
  id h = [u host];
  if (!h) {
    return nil;
  }
  id p = [u port];
  return [(p ? [NSString stringWithFormat:@"%@:%@", h, p] : h) retain];
}

CFStringRef CFURLCreateStringByAddingPercentEscapes(void *al, CFStringRef s, CFStringRef leave,
                                                    CFStringRef escape, CFStringEncoding e) {
  (void)al;
  (void)e;
  id keep = [NSMutableString
      stringWithString:
          @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.~!*'();:@&=+$,/?#[]"];
  if (leave) {
    [keep appendString:leave];
  }
  if (escape) {
    for (NSUInteger i = 0; i < [escape length]; i++) {
      keep = [keep stringByReplacingOccurrencesOfString:[escape substringWithRange:(NSRange){i, 1}]
                                             withString:@""];
    }
  }
  return [[s stringByAddingPercentEncodingWithAllowedCharacters:[objc_lookUpClass("NSCharacterSet")
                                                                    characterSetWithCharactersInString:keep]]
      retain];
}

CFStringRef CFURLCreateStringByReplacingPercentEscapesUsingEncoding(void *al, CFStringRef s,
                                                                    CFStringRef leave, CFStringEncoding e) {
  (void)al;
  (void)leave;
  (void)e;
  return [[s stringByRemovingPercentEncoding] retain];
}
