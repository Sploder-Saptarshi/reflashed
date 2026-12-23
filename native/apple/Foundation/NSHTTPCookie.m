// Caches, credentials, cookies: the browser keeps its own HTTP cache, credentials and cookie jar
#include "URLLoad.h"

@interface NSURLCache : NSObject {
  NSUInteger _mem, _disk;
}
@end

@implementation NSURLCache

+ (id)sharedURLCache {
  static id c;
  if (!c) {
    c = [[self alloc] init];
  }
  return c;
}

+ (void)setSharedURLCache:(id)c {
  (void)c;
}

- (id)initWithMemoryCapacity:(NSUInteger)m diskCapacity:(NSUInteger)d diskPath:(id)p {
  (void)p;
  if ((self = [super init])) {
    _mem = m;
    _disk = d;
  }
  return self;
}

- (void)setDiskCapacity:(NSUInteger)n {
  _disk = n;
}

- (void)setMemoryCapacity:(NSUInteger)n {
  _mem = n;
}

- (NSUInteger)diskCapacity {
  return _disk;
}

- (NSUInteger)memoryCapacity {
  return _mem;
}

- (NSUInteger)currentDiskUsage {
  return 0;
}

- (NSUInteger)currentMemoryUsage {
  return 0;
}

- (id)cachedResponseForRequest:(id)r {
  (void)r;
  return nil;
}

- (void)storeCachedResponse:(id)c forRequest:(id)r {
  (void)c;
  (void)r;
}

- (void)removeCachedResponseForRequest:(id)r {
  (void)r;
}

- (void)removeAllCachedResponses {
}

@end

@interface NSURLCredential : NSObject {
@public
  id _user, _pass;
  NSUInteger _persist;
}
@end

@implementation NSURLCredential

+ (id)credentialWithUser:(id)u password:(id)p persistence:(NSUInteger)n {
  return [[[self alloc] initWithUser:u password:p persistence:n] autorelease];
}

+ (id)credentialForTrust:(id)t {
  (void)t;
  return [[[self alloc] init] autorelease];
}

- (id)initWithUser:(id)u password:(id)p persistence:(NSUInteger)n {
  if ((self = [super init])) {
    _user = [u copy];
    _pass = [p copy];
    _persist = n;
  }
  return self;
}

- (void)dealloc {
  [_user release];
  [_pass release];
  [super dealloc];
}

- (id)user {
  return _user;
}

- (id)password {
  return _pass;
}

- (BOOL)hasPassword {
  return _pass != nil;
}

- (NSUInteger)persistence {
  return _persist;
}

@end

@interface NSURLProtectionSpace : NSObject {
@public
  id _host, _realm, _method;
  NSInteger _port;
}
@end

@implementation NSURLProtectionSpace

- (id)host {
  return _host;
}

- (id)realm {
  return _realm;
}

- (id)authenticationMethod {
  return _method;
}

- (NSInteger)port {
  return _port;
}

- (BOOL)isProxy {
  return NO;
}

- (id)serverTrust {
  return nil;
}

- (id)protocol {
  return @"https";
}

@end

@interface NSHTTPCookie : NSObject {
@public
  id _props;
}
@end

@implementation NSHTTPCookie

+ (id)cookieWithProperties:(id)p {
  NSHTTPCookie *c = [[[self alloc] init] autorelease];
  c->_props = [p copy];
  return c;
}

+ (id)cookiesWithResponseHeaderFields:(id)h forURL:(id)u {
  (void)h;
  (void)u;
  return [NSArray array];
}

+ (id)requestHeaderFieldsWithCookies:(id)cs {
  id s = [NSMutableString string];
  for (NSHTTPCookie *c in cs) {
    [s appendFormat:@"%@%@=%@", [s length] ? @"; " : @"", [c name], [c value]];
  }
  return [s length] ? [NSDictionary dictionaryWithObject:s forKey:@"Cookie"] : [NSDictionary dictionary];
}

- (void)dealloc {
  [_props release];
  [super dealloc];
}

- (id)name {
  return [_props objectForKey:@"Name"];
}

- (id)value {
  return [_props objectForKey:@"Value"];
}

- (id)domain {
  return [_props objectForKey:@"Domain"];
}

- (id)path {
  return [_props objectForKey:@"Path"];
}

- (id)properties {
  return _props;
}

- (id)expiresDate {
  return [_props objectForKey:@"Expires"];
}

- (BOOL)isSecure {
  return [_props objectForKey:@"Secure"] != nil;
}

- (BOOL)isSessionOnly {
  return [_props objectForKey:@"Expires"] == nil;
}

@end

// cookies set by the app itself live here; the browser's own cookies for fetches are not visible to the page
@interface NSHTTPCookieStorage : NSObject {
  id _cookies;
  NSUInteger _policy;
}
@end

@implementation NSHTTPCookieStorage

+ (id)sharedHTTPCookieStorage {
  static NSHTTPCookieStorage *s;
  if (!s) {
    s = [[self alloc] init];
    s->_cookies = [[NSMutableArray alloc] init];
  }
  return s;
}

- (id)cookies {
  return _cookies;
}

- (id)cookiesForURL:(id)u {
  id host = [[u host] lowercaseString], out = [NSMutableArray array];
  for (NSHTTPCookie *c in _cookies) {
    id d = [[c domain] lowercaseString];
    if ([d hasPrefix:@"."]) {
      d = [d substringFromIndex:1];
    }
    if ([host isEqual:d] || [host hasSuffix:[@"." stringByAppendingString:d]]) {
      [out addObject:c];
    }
  }
  return out;
}

- (void)setCookie:(id)c {
  for (NSHTTPCookie *o in [[_cookies copy] autorelease]) {
    if ([[o name] isEqual:[c name]] && [[o domain] isEqual:[c domain]] && [[o path] isEqual:[c path]]) {
      [_cookies removeObject:o];
    }
  }
  [_cookies addObject:c];
}

- (void)deleteCookie:(id)c {
  [_cookies removeObject:c];
}

- (void)setCookies:(id)cs forURL:(id)u mainDocumentURL:(id)m {
  (void)u;
  (void)m;
  for (id c in cs) {
    [self setCookie:c];
  }
}

- (void)removeCookiesSinceDate:(id)d {
  (void)d;
  [_cookies removeAllObjects];
}

- (NSUInteger)cookieAcceptPolicy {
  return _policy;
}

- (void)setCookieAcceptPolicy:(NSUInteger)p {
  _policy = p;
}

@end
