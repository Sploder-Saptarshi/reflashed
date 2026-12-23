// UIPasteboard: the page's clipboard
#include "frameworks.h"

// UTF-8 text the page last saw on the clipboard; -1 none
int host_clipboard_get(char *buf, int n);
void host_clipboard_set(const char *utf8);

@interface UIPasteboard : NSObject {
@public
  id _name, _items;
}
@end

@implementation UIPasteboard

+ (id)generalPasteboard {
  static UIPasteboard *p;
  if (!p) {
    p = [[self alloc] init];
    p->_name = @"com.apple.UIKit.pboard.general";
  }
  return p;
}

+ (id)pasteboardWithName:(id)n create:(BOOL)c {
  (void)c;
  UIPasteboard *p = [[[self alloc] init] autorelease];
  p->_name = [n copy];
  return p;
}

+ (id)pasteboardWithUniqueName {
  return [self pasteboardWithName:[[objc_lookUpClass("NSProcessInfo") performSelector:@selector(processInfo)]
                                      performSelector:@selector(globallyUniqueString)]
                           create:YES];
}

+ (void)removePasteboardWithName:(id)n {
  (void)n;
}

- (BOOL)isGeneral {
  return self == [UIPasteboard generalPasteboard];
}

- (id)string {
  if ([self isGeneral]) {
    char *b = malloc(1 << 20);
    int n = host_clipboard_get(b, 1 << 20);
    id r = n >= 0 ? fw_str(b) : nil;
    free(b);
    return r;
  }
  return [_items objectForKey:@"public.utf8-plain-text"];
}

- (void)setString:(id)s {
  if ([self isGeneral]) {
    host_clipboard_set(fw_utf8(s));
  }
  if (!_items) {
    _items = [[NSMutableDictionary alloc] init];
  }
  if (s) {
    [_items setObject:s forKey:@"public.utf8-plain-text"];
  } else {
    [_items removeAllObjects];
  }
}

- (id)valueForPasteboardType:(id)t {
  if ([t isEqual:@"public.utf8-plain-text"] || [t isEqual:@"public.text"] ||
      [t isEqual:@"public.plain-text"]) {
    return [self string];
  }
  return [_items objectForKey:t];
}

- (id)dataForPasteboardType:(id)t {
  id v = [self valueForPasteboardType:t];
  return [v isKindOfClass:objc_lookUpClass("NSString")] ? [v dataUsingEncoding:4] : v;
}

- (void)setValue:(id)v forPasteboardType:(id)t {
  if ([t hasPrefix:@"public.utf8"] || [t isEqual:@"public.text"]) {
    [self setString:v];
  } else {
    if (!_items) {
      _items = [[NSMutableDictionary alloc] init];
    }
    [_items setObject:v forKey:t];
  }
}

- (void)setData:(id)d forPasteboardType:(id)t {
  [self setValue:d forPasteboardType:t];
}

- (BOOL)containsPasteboardTypes:(id)types {
  for (id t in types) {
    if ([self valueForPasteboardType:t]) {
      return YES;
    }
  }
  return NO;
}

- (id)pasteboardTypes {
  return [self string] ? [NSArray arrayWithObjects:@"public.utf8-plain-text", nil] : [NSArray array];
}

- (BOOL)hasStrings {
  return [self string] != nil;
}

- (void)setItems:(id)items {
  (void)items;
  [_items removeAllObjects];
  if ([self isGeneral]) {
    host_clipboard_set("");
  }
}

- (id)name {
  return _name;
}

- (void)setPersistent:(BOOL)p {
  (void)p;
}

@end
