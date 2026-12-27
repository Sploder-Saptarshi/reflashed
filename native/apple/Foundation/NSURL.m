// NSURL
#include "frameworks.h"

int fw_vfs_stat(const char *path, int *isdir, long *size);

@interface NSURL : NSObject {
@public
  id _s;
  BOOL _file;
}
@end

// What comes before the first `mark`; all of it if there is none
static id upTo(id s, id mark) {
  NSRange r = [s rangeOfString:mark];
  return r.location == NSNotFound ? s : [s substringToIndex:r.location];
}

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
    NSUInteger host = [b rangeOfString:@"://"].location + 3;
    NSRange r = [b rangeOfString:@"/" options:0 range:(NSRange){host, [b length] - host}];
    return [self URLWithString:[(r.location == NSNotFound ? b : [b substringToIndex:r.location])
                                   stringByAppendingString:s]];
  }
  return [self URLWithString:[[b stringByDeletingLastPathComponent] stringByAppendingFormat:@"/%@", s]];
}

+ (id)fileURLWithPath:(id)p {
  return [[[self alloc] initFileURLWithPath:p] autorelease];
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

// user@host:port
- (id)authority {
  return upTo([self afterScheme], @"/");
}

- (id)host {
  if (_file) {
    return nil;
  }
  id h = [self authority];
  NSRange at = [h rangeOfString:@"@"];
  if (at.location != NSNotFound) {
    h = [h substringFromIndex:at.location + 1];
  }
  return upTo(h, @":");
}

- (id)port {
  if (_file) {
    return nil;
  }
  id h = [self authority];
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
  return [upTo(upTo(a, @"?"), @"#") stringByRemovingPercentEncoding];
}

- (id)query {
  NSRange q = [_s rangeOfString:@"?"];
  if (q.location == NSNotFound) {
    return nil;
  }
  return upTo([_s substringFromIndex:q.location + 1], @"#");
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
