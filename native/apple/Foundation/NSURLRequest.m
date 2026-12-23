// NSURLRequest and NSURLResponse
#include "URLLoad.h"

@implementation NSURLRequest

+ (id)requestWithURL:(id)u {
  return [[[self alloc] initWithURL:u] autorelease];
}

+ (id)requestWithURL:(id)u cachePolicy:(NSUInteger)c timeoutInterval:(double)t {
  return [[[self alloc] initWithURL:u cachePolicy:c timeoutInterval:t] autorelease];
}

- (id)initWithURL:(id)u {
  return [self initWithURL:u cachePolicy:0 timeoutInterval:60];
}

- (id)initWithURL:(id)u cachePolicy:(NSUInteger)c timeoutInterval:(double)t {
  if ((self = [super init])) {
    _url = [u retain];
    _method = @"GET";
    _headers = [[NSMutableDictionary alloc] init];
    _timeout = t;
    _cache = c;
    _cookies = YES;
  }
  return self;
}

- (void)dealloc {
  [_url release];
  [_method release];
  [_headers release];
  [_body release];
  [super dealloc];
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [self mutableCopyWithZone:0];
}

- (id)mutableCopyWithZone:(void *)z {
  (void)z;
  NSMutableURLRequest *r = [[NSMutableURLRequest alloc] initWithURL:_url
                                                        cachePolicy:_cache
                                                    timeoutInterval:_timeout];
  r->_method = [_method copy];
  [r->_headers addEntriesFromDictionary:_headers];
  r->_body = [_body retain];
  r->_cookies = _cookies;
  return r;
}

- (id)URL {
  return _url;
}

- (id)mainDocumentURL {
  return _url;
}

- (id)HTTPMethod {
  return _method;
}

- (id)allHTTPHeaderFields {
  return _headers;
}

- (id)valueForHTTPHeaderField:(id)f {
  for (id k in _headers) {
    if ([k caseInsensitiveCompare:f] == 0) {
      return [_headers objectForKey:k];
    }
  }
  return nil;
}

- (id)HTTPBody {
  return _body;
}

- (double)timeoutInterval {
  return _timeout;
}

- (NSUInteger)cachePolicy {
  return _cache;
}

- (BOOL)HTTPShouldHandleCookies {
  return _cookies;
}

@end

@implementation NSMutableURLRequest

- (void)setURL:(id)u {
  [u retain];
  [_url release];
  _url = u;
}

- (void)setHTTPMethod:(id)m {
  m = [m copy];
  [_method release];
  _method = m;
}

- (void)setHTTPBody:(id)b {
  b = [b copy];
  [_body release];
  _body = b;
}

- (void)setTimeoutInterval:(double)t {
  _timeout = t;
}

- (void)setCachePolicy:(NSUInteger)c {
  _cache = c;
}

- (void)setHTTPShouldHandleCookies:(BOOL)b {
  _cookies = b;
}

- (void)setMainDocumentURL:(id)u {
  (void)u;
}

- (void)setAllHTTPHeaderFields:(id)h {
  [_headers removeAllObjects];
  [_headers addEntriesFromDictionary:h];
}

- (void)setValue:(id)v forHTTPHeaderField:(id)f {
  for (id k in [_headers allKeys]) {
    if ([k caseInsensitiveCompare:f] == 0) {
      [_headers removeObjectForKey:k];
    }
  }
  if (v) {
    [_headers setObject:v forKey:f];
  }
}

- (void)addValue:(id)v forHTTPHeaderField:(id)f {
  id old = [self valueForHTTPHeaderField:f];
  [self setValue:old ? [NSString stringWithFormat:@"%@,%@", old, v] : v forHTTPHeaderField:f];
}

@end

@implementation NSURLResponse

- (void)dealloc {
  [_url release];
  [_mime release];
  [_enc release];
  [super dealloc];
}

- (id)URL {
  return _url;
}

- (id)MIMEType {
  return _mime;
}

- (id)textEncodingName {
  return _enc;
}

- (long long)expectedContentLength {
  return _len;
}

- (id)suggestedFilename {
  id l = [[_url path] lastPathComponent];
  return [l length] ? l : @"Unknown";
}

@end

@implementation NSHTTPURLResponse

- (id)initWithURL:(id)u statusCode:(NSInteger)s HTTPVersion:(id)v headerFields:(id)h {
  (void)v;
  if ((self = [super init])) {
    _url = [u retain];
    _status = s;
    _headers = [h copy] ?: [[NSDictionary alloc] init];
    _len = -1;
    [self parseType];
  }
  return self;
}

- (void)parseType {
  id ct = nil;
  for (id k in _headers) {
    if ([k caseInsensitiveCompare:@"Content-Type"] == 0) {
      ct = [_headers objectForKey:k];
    }
  }
  if (!ct) {
    return;
  }
  id parts = [ct componentsSeparatedByString:@";"];
  _mime = [[[parts objectAtIndex:0] stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]]
      retain];
  for (id p in parts) {
    NSRange r = [p rangeOfString:@"charset="];
    if (r.location != NSNotFound) {
      _enc = [[[p substringFromIndex:r.location + 8]
          stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]] retain];
    }
  }
}

- (void)dealloc {
  [_headers release];
  [super dealloc];
}

- (NSInteger)statusCode {
  return _status;
}

- (id)allHeaderFields {
  return _headers;
}

- (id)valueForHTTPHeaderField:(id)f {
  for (id k in _headers) {
    if ([k caseInsensitiveCompare:f] == 0) {
      return [_headers objectForKey:k];
    }
  }
  return nil;
}

+ (id)localizedStringForStatusCode:(NSInteger)s {
  return s < 300 ? @"no error" : s < 400 ? @"redirected" : s < 500 ? @"client error" : @"server error";
}

@end
