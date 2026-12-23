// NSURL
#include "frameworks.h"

int fw_vfs_stat(const char *path, int *isdir, long *size);

@interface NSURL : NSObject {
@public
  id _s;
  BOOL _file;
}
@end

@implementation NSURL

+ (id)URLWithString:(id)s {
  return [[[self alloc] initWithString:s] autorelease];
}

+ (id)URLWithString:(id)s relativeToURL:(id)base {
  if (!base || [s rangeOfString:@"://"].location != NSNotFound) {
    return [self URLWithString:s];
  }
  id b = [base absoluteString];
  if ([s hasPrefix:@"/"]) {
    NSRange r = [b rangeOfString:@"/"
                         options:0
                           range:(NSRange){[b rangeOfString:@"://"].location + 3,
                                           [b length] - [b rangeOfString:@"://"].location - 3}];
    return [self URLWithString:[(r.location == NSNotFound ? b : [b substringToIndex:r.location])
                                   stringByAppendingString:s]];
  }
  return [self URLWithString:[[b stringByDeletingLastPathComponent] stringByAppendingFormat:@"/%@", s]];
}

+ (id)fileURLWithPath:(id)p {
  NSURL *u = [[[self alloc] init] autorelease];
  u->_s = [[@"file://" stringByAppendingString:p] retain];
  u->_file = YES;
  return u;
}

+ (id)fileURLWithPath:(id)p isDirectory:(BOOL)d {
  (void)d;
  return [self fileURLWithPath:p];
}

- (id)initWithString:(id)s {
  if (!s) {
    [self release];
    return nil;
  }
  _s = [s copy];
  _file = [s hasPrefix:@"file:"];
  return self;
}

- (id)initFileURLWithPath:(id)p {
  _s = [[@"file://" stringByAppendingString:p] retain];
  _file = YES;
  return self;
}

- (id)initFileURLWithPath:(id)p isDirectory:(BOOL)d {
  (void)d;
  return [self initFileURLWithPath:p];
}

- (void)dealloc {
  [_s release];
  [super dealloc];
}

- (id)absoluteString {
  return _s;
}

- (id)absoluteURL {
  return self;
}

- (id)relativeString {
  return _s;
}

- (id)description {
  return _s;
}

- (BOOL)isFileURL {
  return _file;
}

- (id)scheme {
  NSRange r = [_s rangeOfString:@":"];
  return r.location == NSNotFound ? nil : [_s substringToIndex:r.location];
}

- (id)afterScheme {
  NSRange r = [_s rangeOfString:@"://"];
  return r.location == NSNotFound ? _s : [_s substringFromIndex:r.location + 3];
}

- (id)host {
  if (_file) {
    return nil;
  }
  id a = [self afterScheme];
  NSRange r = [a rangeOfString:@"/"];
  id h = r.location == NSNotFound ? a : [a substringToIndex:r.location];
  NSRange at = [h rangeOfString:@"@"];
  if (at.location != NSNotFound) {
    h = [h substringFromIndex:at.location + 1];
  }
  NSRange c = [h rangeOfString:@":"];
  return c.location == NSNotFound ? h : [h substringToIndex:c.location];
}

- (id)port {
  if (_file) {
    return nil;
  }
  id a = [self afterScheme];
  NSRange r = [a rangeOfString:@"/"];
  id h = r.location == NSNotFound ? a : [a substringToIndex:r.location];
  NSRange c = [h rangeOfString:@":" options:4];
  return c.location == NSNotFound ? nil
                                  : [NSNumber numberWithInt:[[h substringFromIndex:c.location + 1] intValue]];
}

- (id)path {
  id a = [self afterScheme];
  if (!_file) {
    NSRange r = [a rangeOfString:@"/"];
    a = r.location == NSNotFound ? @"" : [a substringFromIndex:r.location];
  }
  NSRange q = [a rangeOfString:@"?"];
  if (q.location != NSNotFound) {
    a = [a substringToIndex:q.location];
  }
  NSRange f = [a rangeOfString:@"#"];
  if (f.location != NSNotFound) {
    a = [a substringToIndex:f.location];
  }
  return [a stringByRemovingPercentEncoding];
}

- (id)query {
  NSRange q = [_s rangeOfString:@"?"];
  if (q.location == NSNotFound) {
    return nil;
  }
  id r = [_s substringFromIndex:q.location + 1];
  NSRange f = [r rangeOfString:@"#"];
  return f.location == NSNotFound ? r : [r substringToIndex:f.location];
}

- (id)fragment {
  NSRange f = [_s rangeOfString:@"#"];
  return f.location == NSNotFound ? nil : [_s substringFromIndex:f.location + 1];
}

- (id)lastPathComponent {
  return [[self path] lastPathComponent];
}

- (id)pathExtension {
  return [[self path] pathExtension];
}

- (id)pathComponents {
  return [[self path] pathComponents];
}

- (id)URLByAppendingPathComponent:(id)c {
  return [NSURL URLWithString:[_s stringByAppendingPathComponent:c]];
}

- (id)URLByDeletingLastPathComponent {
  return [NSURL URLWithString:[_s stringByDeletingLastPathComponent]];
}

- (const char *)fileSystemRepresentation {
  return [[self path] UTF8String];
}

- (BOOL)isEqual:(id)o {
  return [o isKindOfClass:objc_lookUpClass("NSURL")] && [_s isEqual:((NSURL *)o)->_s];
}

- (NSUInteger)hash {
  return [_s hash];
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [self retain];
}

- (BOOL)getResourceValue:(id *)v forKey:(id)k error:(id *)e {
  (void)k;
  if (v) {
    *v = nil;
  }
  if (e) {
    *e = nil;
  }
  return NO;
}

- (BOOL)setResourceValue:(id)v forKey:(id)k error:(id *)e {
  (void)v;
  (void)k;
  if (e) {
    *e = nil;
  }
  return YES;
}

- (BOOL)checkResourceIsReachableAndReturnError:(id *)e {
  if (e) {
    *e = nil;
  }
  int d;
  long s;
  return fw_vfs_stat(fw_utf8([self path]), &d, &s) == 0;
}

@end
