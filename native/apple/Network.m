// URL loading for AIR's iOS layer over the browser's fetch: NSURLRequest/NSURLSession/NSURLConnection (the
// URLLoader path, cocoa_urlstream), CFNetwork's HTTP message and read streams (CTHTTPPost), proxy settings,
// reachability and the cookie store. The host runs each request; fw_net_poll (every tick) turns its progress
// into delegate calls. The browser follows redirects, sends cookies and answers authentication itself, so
// those callbacks never fire.
#include "fw.h"

int host_http_start(const char *method, const char *url, const char *headers, const void *body, int len,
                    double timeoutMs);
// 0 waiting, 1 response headers in, 2 body complete, 3 failed
int host_http_state(int id);
int host_http_status(int id);
// what 0: final URL, 1: headers "Name: value\n"...; returns length
int host_http_text(int id, int what, char *buf, int n);
int host_http_read(int id, void *buf, int n);  // body bytes available now
int host_http_error(int id);  // NSURLError code when failed
double host_http_length(int id);  // Content-Length or -1
void host_http_close(int id);
int host_online(void);
double host_now(void);
@protocol NSMutableCopying
- (id)mutableCopyWithZone:(void *)z;
@end
@interface NSError : NSObject
+ (id)errorWithDomain:(id)d code:(NSInteger)c userInfo:(id)u;
@end
@interface NSURL : NSObject
+ (id)URLWithString:(id)s;
@end

static id hstr(int hid, int what) {
  int n = host_http_text(hid, what, 0, 0);
  char *b = malloc(n + 1);
  host_http_text(hid, what, b, n + 1);
  b[n] = 0;
  id s = fw_str(b);
  free(b);
  return s;
}

static id parseHeaders(id text) {
  id d = [NSMutableDictionary dictionary];
  for (id line in [text componentsSeparatedByString:@"\n"]) {
    NSRange r = [line rangeOfString:@":"];
    if (r.location == NSNotFound) {
      continue;
    }
    id k = [line substringToIndex:r.location],
       v = [[line substringFromIndex:r.location + 1]
           stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    id old = nil;
    for (id e in [d allKeys]) {
      if ([e caseInsensitiveCompare:k] == 0) {
        old = e;
        break;
      }
    }
    if (old) {
      [d setObject:[NSString stringWithFormat:@"%@, %@", [d objectForKey:old], v] forKey:old];
    } else {
      [d setObject:v forKey:k];
    }
  }
  return d;
}

static id urlError(int code, id url) {
  id info =
      url ? [NSDictionary
                dictionaryWithObjectsAndKeys:[url absoluteString], @"NSErrorFailingURLStringKey", url,
                                             @"NSErrorFailingURLKey",
                                             code == -1009 ? @"The Internet connection appears to be offline."
                                             : code == -1001 ? @"The request timed out."
                                             : code == -1003
                                                 ? @"A server with the specified hostname could not be found."
                                                 : @"Could not connect to the server.",
                                             @"NSLocalizedDescription", nil]
          : nil;
  return [NSError errorWithDomain:@"NSURLErrorDomain" code:code userInfo:info];
}

// ---- requests and responses
@interface NSURLRequest : NSObject <NSCopying, NSMutableCopying> {
@public
  id _url, _method, _headers, _body;
  double _timeout;
  NSUInteger _cache;
  BOOL _cookies;
}
@end
@interface NSMutableURLRequest : NSURLRequest
@end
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

@interface NSURLResponse : NSObject {
@public
  id _url, _mime, _enc;
  long long _len;
}
@end
@interface NSHTTPURLResponse : NSURLResponse {
@public
  NSInteger _status;
  id _headers;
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

// ---- one in-flight host request, shared by sessions, connections and CF streams
@interface FWLoad : NSObject {
@public
  void *_rl;
  int _id, _state;
  id _owner, _response, _url;
  BOOL _respSent, _done, _cancelled;
  double _started, _timeout;
}
@end
@implementation FWLoad

- (void)dealloc {
  if (_id) {
    host_http_close(_id);
  }
  [_response release];
  [_url release];
  [super dealloc];
}

@end
static id loads;  // active FWLoad objects, polled each tick

static int startLoad(FWLoad *l, id req) {
  NSURLRequest *r = req;
  id hdr = [NSMutableString string];
  for (id k in r->_headers) {
    [hdr appendFormat:@"%@: %@\n", k, [r->_headers objectForKey:k]];
  }
  if (!r->_cookies) {
    [hdr appendString:@"X-FW-No-Cookies: 1\n"];
  }
  l->_url = [r->_url retain];
  l->_id = host_http_start(fw_utf8(r->_method), fw_utf8([r->_url absoluteString]), fw_utf8(hdr),
                           [r->_body bytes], (int)[r->_body length], r -> _timeout * 1000);
  l->_started = host_now();
  l->_timeout = r->_timeout * 1000;
  l->_rl = fw_self();
  if (!loads) {
    loads = [[NSMutableArray alloc] init];
  }
  [loads addObject:l];
  return l->_id;
}

static id makeResponse(FWLoad *l) {
  id u = [NSURL URLWithString:hstr(l->_id, 0)] ?: l->_url;
  NSHTTPURLResponse *r = [[NSHTTPURLResponse alloc] initWithURL:u
                                                     statusCode:host_http_status(l->_id)
                                                    HTTPVersion:@"HTTP/1.1"
                                                   headerFields:parseHeaders(hstr(l->_id, 1))];
  double n = host_http_length(l->_id);
  r->_len = n < 0 ? -1 : (long long)n;
  return [r autorelease];
}

static id readAll(FWLoad *l) {
  unsigned char buf[65536];
  id d = nil;
  int n;
  while ((n = host_http_read(l->_id, buf, sizeof buf)) > 0) {
    if (!d) {
      d = [NSMutableData data];
    }
    [d appendBytes:buf length:n];
  }
  return d;
}

// ---- NSURLSession
@interface NSURLSessionConfiguration : NSObject <NSCopying> {
@public
  double _timeout;
  id _headers;
}
@end
@implementation NSURLSessionConfiguration

+ (id)defaultSessionConfiguration {
  NSURLSessionConfiguration *c = [[[self alloc] init] autorelease];
  c->_timeout = 60;
  return c;
}

+ (id)ephemeralSessionConfiguration {
  return [self defaultSessionConfiguration];
}

+ (id)backgroundSessionConfigurationWithIdentifier:(id)i {
  (void)i;
  return [self defaultSessionConfiguration];
}

- (id)copyWithZone:(void *)z {
  (void)z;
  NSURLSessionConfiguration *c = [[NSURLSessionConfiguration alloc] init];
  c->_timeout = _timeout;
  c->_headers = [_headers copy];
  return c;
}

- (void)dealloc {
  [_headers release];
  [super dealloc];
}

- (void)setTimeoutIntervalForRequest:(double)t {
  _timeout = t;
}

- (double)timeoutIntervalForRequest {
  return _timeout;
}

- (void)setTimeoutIntervalForResource:(double)t {
  (void)t;
}

- (void)setHTTPAdditionalHeaders:(id)h {
  h = [h copy];
  [_headers release];
  _headers = h;
}

- (id)HTTPAdditionalHeaders {
  return _headers;
}

- (void)setRequestCachePolicy:(NSUInteger)p {
  (void)p;
}

- (void)setURLCache:(id)c {
  (void)c;
}

- (void)setHTTPShouldSetCookies:(BOOL)b {
  (void)b;
}

- (void)setHTTPCookieAcceptPolicy:(NSUInteger)p {
  (void)p;
}

- (void)setAllowsCellularAccess:(BOOL)b {
  (void)b;
}

- (void)setHTTPMaximumConnectionsPerHost:(NSInteger)n {
  (void)n;
}

@end
@interface NSURLSessionTask : NSObject {
@public
  NSUInteger _ident;
  id _session, _req, _response;
  FWLoad *_load;
  NSInteger _state;
  void (^_done)(id, id, id);
  id _data;
  long long _received;
}
@end
@interface NSURLSessionDataTask : NSURLSessionTask
@end
@interface NSURLSession : NSObject {
@public
  id _config, _delegate, _queue;
  BOOL _invalid;
}
@end
static NSUInteger taskIds;
@implementation NSURLSessionTask

- (void)dealloc {
  [_req release];
  [_response release];
  [_load release];
  [_done release];
  [_data release];
  [super dealloc];
}

- (NSUInteger)taskIdentifier {
  return _ident;
}

- (id)originalRequest {
  return _req;
}

- (id)currentRequest {
  return _req;
}

- (id)response {
  return _response;
}

- (NSInteger)state {
  return _state;
}

- (long long)countOfBytesReceived {
  return _received;
}

- (long long)countOfBytesExpectedToReceive {
  return _response ? [_response expectedContentLength] : -1;
}

- (void)setPriority:(float)p {
  (void)p;
}

- (void)resume {
  // suspended -> running
  if (_state != 1 || _load) {
    if (_state == 1) {
      _state = 0;
    }
    return;
  }
  _state = 0;
  _load = [[FWLoad alloc] init];
  _load->_owner = self;
  NSURLSession *s = _session;
  NSURLSessionConfiguration *c = s->_config;
  if ([c->_headers count]) {
    id r = [_req mutableCopy];
    for (id k in c->_headers) {
      if (![r valueForHTTPHeaderField:k]) {
        [r setValue:[c->_headers objectForKey:k] forHTTPHeaderField:k];
      }
    }
    [_req release];
    _req = r;
  }
  startLoad(_load, _req);
}

- (void)suspend {
  if (_state == 0) {
    _state = 1;
  }
}

- (void)cancel {
  if (_state >= 2) {
    return;
  }
  if (_load) {
    _load->_cancelled = YES;
  }
}

@end
@implementation NSURLSessionDataTask
@end
@implementation NSURLSession

+ (id)sharedSession {
  static id s;
  if (!s) {
    s = [[self alloc] initWithConfiguration:[NSURLSessionConfiguration defaultSessionConfiguration]
                                   delegate:nil];
  }
  return s;
}

+ (id)sessionWithConfiguration:(id)c {
  return [[[self alloc] initWithConfiguration:c delegate:nil] autorelease];
}

+ (id)sessionWithConfiguration:(id)c delegate:(id)d delegateQueue:(id)q {
  NSURLSession *s = [[[self alloc] initWithConfiguration:c delegate:d] autorelease];
  s->_queue = [q retain];
  return s;
}

// sessions retain their delegate until invalidated
- (id)initWithConfiguration:(id)c delegate:(id)d {
  if ((self = [super init])) {
    _config = [c copy];
    _delegate = [d retain];
  }
  return self;
}

- (void)dealloc {
  [_config release];
  [_delegate release];
  [_queue release];
  [super dealloc];
}

- (id)configuration {
  return _config;
}

- (id)delegate {
  return _delegate;
}

- (id)delegateQueue {
  return _queue;
}

- (id)taskWith:(id)req done:(id)blk {
  NSURLSessionDataTask *t = [[[NSURLSessionDataTask alloc] init] autorelease];
  t->_ident = ++taskIds;
  t->_session = self;
  t->_req = [req copy];
  t->_state = 1;
  t->_done = [blk copy];
  return t;
}

- (id)dataTaskWithRequest:(id)r {
  return [self taskWith:r done:nil];
}

- (id)dataTaskWithURL:(id)u {
  return [self taskWith:[NSURLRequest requestWithURL:u] done:nil];
}

- (id)dataTaskWithRequest:(id)r completionHandler:(void (^)(id, id, id))h {
  return [self taskWith:r done:h];
}

- (id)dataTaskWithURL:(id)u completionHandler:(void (^)(id, id, id))h {
  return [self taskWith:[NSURLRequest requestWithURL:u] done:h];
}

- (void)finishTasksAndInvalidate {
  _invalid = YES;
}

- (void)invalidateAndCancel {
  _invalid = YES;
  for (FWLoad *l in loads) {
    if ([l->_owner isKindOfClass:[NSURLSessionTask class]] &&
        ((NSURLSessionTask *)l->_owner)->_session == self) {
      l->_cancelled = YES;
    }
  }
}

@end

// NSURLSession delegate delivery for one task
static void taskFinish(NSURLSessionTask *t, id err) {
  NSURLSession *s = t->_session;
  t->_state = 3;
  if (t->_done) {
    t->_done(t->_data, t->_response, err);
  } else if ([s->_delegate respondsToSelector:@selector(URLSession:task:didCompleteWithError:)]) {
    [s->_delegate URLSession:s task:t didCompleteWithError:err];
  }
}

static BOOL pollTask(NSURLSessionTask *t) {  // returns YES when finished
  FWLoad *l = t->_load;
  NSURLSession *s = t->_session;
  id d = s->_delegate;
  if (t->_state == 1) {
    return NO;
  }
  if (l->_cancelled) {
    taskFinish(t, urlError(-999, l->_url));
    return YES;
  }
  int st = host_http_state(l->_id);
  if (st == 0 && l->_timeout > 0 && host_now() - l->_started > l->_timeout) {
    taskFinish(t, urlError(-1001, l->_url));
    return YES;
  }
  if (st == 3) {
    taskFinish(t, urlError(host_http_error(l->_id), l->_url));
    return YES;
  }
  if (st >= 1 && !l->_respSent) {
    l->_respSent = YES;
    t->_response = [makeResponse(l) retain];
    if (!t->_done && [d respondsToSelector:@selector(URLSession:
                                                       dataTask:didReceiveResponse:completionHandler:)]) {
      __block int disposition = -1;
      [d URLSession:s
                    dataTask:t
          didReceiveResponse:t->_response
           completionHandler:^(NSInteger disp) {
             disposition = (int)disp;
           }];
      // NSURLSessionResponseCancel
      if (disposition == 0) {
        l->_cancelled = YES;
        taskFinish(t, urlError(-999, l->_url));
        return YES;
      }
    }
  }
  if (st >= 1) {
    id chunk = readAll(l);
    if (chunk) {
      t->_received += [chunk length];
      if (t->_done) {
        if (!t->_data) {
          t->_data = [[NSMutableData alloc] init];
        }
        [t->_data appendData:chunk];
      } else if ([d respondsToSelector:@selector(URLSession:dataTask:didReceiveData:)]) {
        [d URLSession:s dataTask:t didReceiveData:chunk];
      }
    }
  }
  if (st == 2) {
    if (t->_done && !t->_data) {
      t->_data = [[NSData alloc] init];
    }
    taskFinish(t, nil);
    return YES;
  }
  return NO;
}

// ---- NSURLConnection (delegate style, as older iOS code paths use it)
@interface NSURLConnection : NSObject {
@public
  id _req, _delegate;
  FWLoad *_load;
  BOOL _started;
}
@end
static BOOL pollConnection(NSURLConnection *c);
@implementation NSURLConnection

+ (BOOL)canHandleRequest:(id)r {
  id s = [[[r URL] scheme] lowercaseString];
  return [s isEqual:@"http"] || [s isEqual:@"https"] || [s isEqual:@"data"];
}

+ (id)connectionWithRequest:(id)r delegate:(id)d {
  return [[[self alloc] initWithRequest:r delegate:d] autorelease];
}

- (id)initWithRequest:(id)r delegate:(id)d {
  return [self initWithRequest:r delegate:d startImmediately:YES];
}

- (id)initWithRequest:(id)r delegate:(id)d startImmediately:(BOOL)go {
  if ((self = [super init])) {
    _req = [r copy];
    _delegate = [d retain];
    if (go) {
      [self start];
    }
  }
  return self;
}

- (void)dealloc {
  [_req release];
  [_delegate release];
  [_load release];
  [super dealloc];
}

- (id)originalRequest {
  return _req;
}

- (id)currentRequest {
  return _req;
}

// a running connection keeps itself alive
- (void)start {
  if (_started) {
    return;
  }
  _started = YES;
  _load = [[FWLoad alloc] init];
  _load->_owner = self;
  [self retain];
  startLoad(_load, _req);
}

- (void)cancel {
  if (_load && !_load->_done) {
    _load->_cancelled = YES;
  }
}

- (void)scheduleInRunLoop:(id)rl forMode:(id)m {
  (void)rl;
  (void)m;
}

- (void)unscheduleFromRunLoop:(id)rl forMode:(id)m {
  (void)rl;
  (void)m;
}

- (void)setDelegateQueue:(id)q {
  (void)q;
}

// a synchronous load cannot block the browser's only thread: data: URLs and files in the app's storage are
// read directly
+ (id)sendSynchronousRequest:(id)r returningResponse:(id *)resp error:(id *)err {
  id u = [r URL], scheme = [[u scheme] lowercaseString];
  if ([scheme isEqual:@"file"]) {
    id d = [NSData dataWithContentsOfFile:[u path]];
    if (d) {
      if (resp) {
        NSURLResponse *x = [[[NSURLResponse alloc] init] autorelease];
        x->_url = [u retain];
        x->_len = [d length];
        *resp = x;
      }
      return d;
    }
    if (err) {
      *err = [NSError errorWithDomain:@"NSURLErrorDomain" code:-1100 userInfo:nil];
    }
    return nil;
  }
  if (err) {
    *err = [NSError
        errorWithDomain:@"NSURLErrorDomain"
                   code:-1004
               userInfo:[NSDictionary dictionaryWithObject:
                                          @"Synchronous network requests are not possible in a browser."
                                                    forKey:@"NSLocalizedDescription"]];
  }
  if (resp) {
    *resp = nil;
  }
  return nil;
}

@end

static BOOL pollConnection(NSURLConnection *c) {
  FWLoad *l = c->_load;
  id d = c->_delegate;
  BOOL fin = NO;
  id err = nil;
  // cancel sends no further delegate messages
  if (l->_cancelled) {
    [c release];
    return YES;
  }
  int st = host_http_state(l->_id);
  if (st == 0 && l->_timeout > 0 && host_now() - l->_started > l->_timeout) {
    fin = YES;
    err = urlError(-1001, l->_url);
  } else if (st == 3) {
    fin = YES;
    err = urlError(host_http_error(l->_id), l->_url);
  } else {
    if (st >= 1 && !l->_respSent) {
      l->_respSent = YES;
      if ([d respondsToSelector:@selector(connection:didReceiveResponse:)]) {
        [d connection:c didReceiveResponse:makeResponse(l)];
      }
    }
    if (st >= 1 && !l->_cancelled) {
      id chunk = readAll(l);
      if (chunk && [d respondsToSelector:@selector(connection:didReceiveData:)]) {
        [d connection:c didReceiveData:chunk];
      }
    }
    if (st == 2 && !l->_cancelled) {
      fin = YES;
      if ([d respondsToSelector:@selector(connectionDidFinishLoading:)]) {
        [d connectionDidFinishLoading:c];
      }
    }
  }
  if (err && [d respondsToSelector:@selector(connection:didFailWithError:)]) {
    [d connection:c didFailWithError:err];
  }
  if (fin || l->_cancelled) {
    l->_done = YES;
    [c release];
    return YES;
  }
  return NO;
}

// ---- caches, credentials, cookies: the browser keeps its own HTTP cache, credentials and cookie jar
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

// ---- CFNetwork: HTTP messages
@interface FWHTTPMessage : NSObject {
@public
  id _method, _url, _version, _headers, _body, _status, _statusLine;
  BOOL _request, _complete;
}
@end
@implementation FWHTTPMessage

- (void)dealloc {
  [_method release];
  [_url release];
  [_version release];
  [_headers release];
  [_body release];
  [_statusLine release];
  [super dealloc];
}

@end

id CFHTTPMessageCreateRequest(void *a, id method, id url, id version) {
  (void)a;
  FWHTTPMessage *m = [[FWHTTPMessage alloc] init];
  m->_request = YES;
  m->_method = [method copy];
  m->_url = [url retain];
  m->_version = [version copy];
  m->_headers = [[NSMutableDictionary alloc] init];
  return m;
}

id CFHTTPMessageCreateResponse(void *a, NSInteger code, id status, id version) {
  (void)a;
  FWHTTPMessage *m = [[FWHTTPMessage alloc] init];
  m->_status = (id)(intptr_t)code;
  m->_statusLine = [status copy];
  m->_version = [version copy];
  m->_headers = [[NSMutableDictionary alloc] init];
  m->_complete = YES;
  return m;
}

void CFHTTPMessageSetHeaderFieldValue(FWHTTPMessage *m, id f, id v) {
  for (id k in [m->_headers allKeys]) {
    if ([k caseInsensitiveCompare:f] == 0) {
      [m->_headers removeObjectForKey:k];
    }
  }
  if (v) {
    [m->_headers setObject:v forKey:f];
  }
}

id CFHTTPMessageCopyHeaderFieldValue(FWHTTPMessage *m, id f) {
  for (id k in m->_headers) {
    if ([k caseInsensitiveCompare:f] == 0) {
      return [[m->_headers objectForKey:k] retain];
    }
  }
  return nil;
}

id CFHTTPMessageCopyAllHeaderFields(FWHTTPMessage *m) {
  return [m->_headers copy];
}

void CFHTTPMessageSetBody(FWHTTPMessage *m, id b) {
  b = [b copy];
  [m->_body release];
  m->_body = b;
}

id CFHTTPMessageCopyBody(FWHTTPMessage *m) {
  return [m->_body retain];
}

NSInteger CFHTTPMessageGetResponseStatusCode(FWHTTPMessage *m) {
  return (NSInteger)(intptr_t)m->_status;
}

id CFHTTPMessageCopyResponseStatusLine(FWHTTPMessage *m) {
  return
      [[NSString alloc] initWithFormat:@"HTTP/1.1 %d %@", (int)(intptr_t)m->_status, m->_statusLine ?: @""];
}

id CFHTTPMessageCopyRequestURL(FWHTTPMessage *m) {
  return [m->_url retain];
}

id CFHTTPMessageCopyRequestMethod(FWHTTPMessage *m) {
  return [m->_method retain];
}

BOOL CFHTTPMessageIsRequest(FWHTTPMessage *m) {
  return m->_request;
}

BOOL CFHTTPMessageIsHeaderComplete(FWHTTPMessage *m) {
  return m->_complete;
}

// ---- CF read/write streams: HTTP requests, memory buffers; sockets come from FWSocketStream in Sockets.m
typedef struct {
  int version;
  void *info;
  void *(*retain)(void *);
  void (*release)(void *);
  void *desc;
} CFStreamClientContext_;

@interface FWStream : NSObject {
@public
  void *_rl;
  int _status, _kind;
  unsigned _events;
  void (*_cb)(id, unsigned, void *);
  CFStreamClientContext_ _ctx;
  BOOL _scheduled;
  id _props, _error;
  FWLoad *_load;
  FWHTTPMessage *_msg;
  id _resp;
  const unsigned char *_bytes;
  long _len, _pos;
  unsigned _sent;
}
@end
@implementation FWStream

- (void)dealloc {
  if (_ctx.release && _ctx.info) {
    _ctx.release(_ctx.info);
  }
  [_props release];
  [_error release];
  [_load release];
  [_msg release];
  [_resp release];
  [super dealloc];
}

@end

enum { kOpen = 1, kHas = 2, kCan = 4, kErr = 8, kEnd = 16 };

enum { sNotOpen, sOpening, sOpen, sReading, sWriting, sAtEnd, sClosed, sError };

static id streams;  // streams with a client and a run loop, polled each tick

static void emit(FWStream *s, unsigned ev) {
  if (s->_cb && (s->_events & ev) && s->_scheduled) {
    s->_cb(s, ev, s->_ctx.info);
  }
}

static FWStream *newStream(int kind) {
  FWStream *s = [[FWStream alloc] init];
  s->_kind = kind;
  s->_props = [[NSMutableDictionary alloc] init];
  return s;
}

FWStream *CFReadStreamCreateForHTTPRequest(void *a, FWHTTPMessage *m) {
  (void)a;
  FWStream *s = newStream(1);
  s->_msg = [m retain];
  return s;
}

FWStream *CFReadStreamCreateForStreamedHTTPRequest(void *a, FWHTTPMessage *m, FWStream *body) {
  (void)a;
  FWStream *s = newStream(1);
  s->_msg = [m retain];
  // memory body streams only
  if (body && body->_kind == 2) {
    CFHTTPMessageSetBody(m, [NSData dataWithBytes:body->_bytes length:body->_len]);
  }
  return s;
}

FWStream *CFReadStreamCreateWithBytesNoCopy(void *a, const void *b, long n, void *dealloc) {
  (void)a;
  (void)dealloc;
  FWStream *s = newStream(2);
  s->_bytes = b;
  s->_len = n;
  return s;
}

BOOL CFReadStreamSetClient(FWStream *s, unsigned events, void (*cb)(id, unsigned, void *),
                           CFStreamClientContext_ *ctx) {
  if (s->_ctx.release && s->_ctx.info) {
    s->_ctx.release(s->_ctx.info);
  }
  s->_events = cb ? events : 0;
  s->_cb = cb;
  memset(&s->_ctx, 0, sizeof s->_ctx);
  if (ctx) {
    s->_ctx = *ctx;
    if (ctx->retain && ctx->info) {
      s->_ctx.info = ctx->retain(ctx->info);
    }
  }
  return YES;
}

void CFReadStreamScheduleWithRunLoop(FWStream *s, void *rl, id mode) {
  (void)mode;
  if (s->_scheduled) {
    return;
  }
  s->_scheduled = YES;
  s->_rl = rl ? rl : fw_self();
  if (!streams) {
    streams = [[NSMutableArray alloc] init];
  }
  [streams addObject:s];
}

void CFReadStreamUnscheduleFromRunLoop(FWStream *s, void *rl, id mode) {
  (void)rl;
  (void)mode;
  if (s->_scheduled) {
    s->_scheduled = NO;
    [streams removeObject:s];
  }
}

BOOL CFReadStreamSetProperty(FWStream *s, id k, id v) {
  if (v) {
    [s->_props setObject:v forKey:k];
  } else {
    [s->_props removeObjectForKey:k];
  }
  return YES;
}

id CFReadStreamCopyProperty(FWStream *s, id k) {
  if ([k isEqual:@"kCFStreamPropertyHTTPResponseHeader"]) {
    return [s->_resp retain];
  }
  if ([k isEqual:@"kCFStreamPropertyHTTPRequestBytesWrittenCount"]) {
    return [[NSNumber alloc] initWithLongLong:s->_sent];
  }
  if ([k isEqual:@"kCFStreamPropertyHTTPFinalURL"]) {
    return s->_resp ? [((FWHTTPMessage *)s->_resp)->_url retain] : nil;
  }
  return [[s->_props objectForKey:k] retain];
}

BOOL CFReadStreamOpen(FWStream *s) {
  if (s->_status != sNotOpen) {
    return NO;
  }
  if (s->_kind == 2) {
    s->_status = sOpen;
    return YES;
  }
  FWHTTPMessage *m = s->_msg;
  NSMutableURLRequest *r = [NSMutableURLRequest requestWithURL:m->_url];
  [r setHTTPMethod:m->_method];
  [r setAllHTTPHeaderFields:m->_headers];
  [r setHTTPBody:m->_body];
  // polled through the stream list
  s->_load = [[FWLoad alloc] init];
  s->_load->_owner = s;
  startLoad(s->_load, r);
  [loads removeObject:s->_load];
  s->_status = sOpening;
  return YES;
}

int CFReadStreamGetStatus(FWStream *s) {
  return s->_status;
}

// for THttpPost (RTMP in HTTP) on a coroutine, which must not wait in a loop: opening counts as open, and
// reflashed_stream_waiting (platform/system/threads.c) says whether there is still nothing to read; when there
// never will be, the stream has ended
int reflashed_stream_status(FWStream *s) {
  return s->_status == sOpening ? sOpen : s->_status;
}

BOOL CFReadStreamHasBytesAvailable(FWStream *);

_Bool reflashed_stream_waiting(FWStream *s) {
  if (s->_status == sAtEnd || s->_status == sClosed || !s->_load || CFReadStreamHasBytesAvailable(s)) {
    return NO;
  }
  int st = host_http_state(s->_load->_id);
  if (st < 2 && s->_status != sError) {
    return YES;
  }
  s->_status = sAtEnd;
  return NO;
}

BOOL CFReadStreamHasBytesAvailable(FWStream *s) {
  if (s->_kind == 2) {
    return s->_pos < s->_len;
  }
  return s->_load && host_http_state(s->_load->_id) >= 1 && host_http_read(s->_load->_id, 0, 0) > 0;
}

long CFReadStreamRead(FWStream *s, unsigned char *buf, long n) {
  if (s->_status == sError) {
    return -1;
  }
  if (s->_kind == 2) {
    long k = s->_len - s->_pos;
    if (k > n) {
      k = n;
    }
    memcpy(buf, s->_bytes + s->_pos, k);
    s->_pos += k;
    if (s->_pos >= s->_len) {
      s->_status = sAtEnd;
    }
    return k;
  }
  if (!s->_load) {
    return -1;
  }
  int k = host_http_read(s->_load->_id, buf, (int)n);
  if (k == 0 && host_http_state(s->_load->_id) == 2) {
    s->_status = sAtEnd;
  }
  return k;
}

void CFReadStreamClose(FWStream *s) {
  if (s->_status != sNotOpen) {
    s->_status = sClosed;
  }
  CFReadStreamUnscheduleFromRunLoop(s, 0, nil);
  if (s->_load) {
    host_http_close(s->_load->_id);
    s->_load->_id = 0;
  }
}

typedef struct {
  long domain;
  int error;
} CFStreamError_;

CFStreamError_ CFReadStreamGetError(FWStream *s) {
  CFStreamError_ e = {0, 0};
  if (s->_error) {
    e.domain = 1;
    e.error = (int)[s->_error code];
  }
  return e;
}

id CFReadStreamCopyError(FWStream *s) {
  return [s->_error retain];
}

static void pollStream(FWStream *s) {
  if (s->_kind != 1 || !s->_load || s->_status >= sAtEnd) {
    return;
  }
  int st = host_http_state(s->_load->_id);
  if (st == 3) {
    s->_status = sError;
    s->_error = [urlError(host_http_error(s->_load->_id), s->_msg->_url) retain];
    emit(s, kErr);
    return;
  }
  if (st >= 1 && !s->_resp) {
    FWHTTPMessage *r = [[FWHTTPMessage alloc] init];
    r->_status = (id)(intptr_t)host_http_status(s->_load->_id);
    r->_version = @"HTTP/1.1";
    r->_headers = [parseHeaders(hstr(s->_load->_id, 1)) mutableCopy];
    r->_url = [[NSURL URLWithString:hstr(s->_load->_id, 0)] retain];
    r->_complete = YES;
    s->_resp = r;
    s->_sent = (unsigned)[s->_msg->_body length];
    s->_status = sOpen;
    emit(s, kOpen);
  }
  if (st >= 1 && host_http_read(s->_load->_id, 0, 0) > 0) {
    emit(s, kHas);
  } else if (st == 2 && s->_status < sAtEnd) {
    s->_status = sAtEnd;
    emit(s, kEnd);
  }
}

// ---- proxy settings and reachability: the browser chooses proxies; reachability follows navigator.onLine
id CFNetworkCopySystemProxySettings(void) {
  return [[NSDictionary alloc] initWithObjectsAndKeys:[NSNumber numberWithInt:0], @"HTTPEnable",
                                                      [NSNumber numberWithInt:0], @"HTTPSEnable", nil];
}

id CFNetworkCopyProxiesForURL(id url, id settings) {
  (void)url;
  (void)settings;
  return [[NSArray alloc]
      initWithObjects:[NSDictionary dictionaryWithObject:@"kCFProxyTypeNone" forKey:@"kCFProxyTypeKey"], nil];
}

typedef struct {
  int version;
  void *info;
  void *(*retain)(void *);
  void (*release)(void *);
  void *desc;
} SCContext;

@interface FWReach : NSObject {
@public
  void (*_cb)(id, unsigned, void *);
  void *_info;
  int _last;
  BOOL _sched;
}
@end
@implementation FWReach
@end
static id reaches;

// kSCNetworkReachabilityFlagsReachable
static unsigned reachFlags(void) {
  return host_online() ? 2 : 0;
}

id SCNetworkReachabilityCreateWithAddress(void *a, const void *addr) {
  (void)a;
  (void)addr;
  FWReach *r = [[FWReach alloc] init];
  r->_last = reachFlags();
  return r;
}

id SCNetworkReachabilityCreateWithName(void *a, const char *n) {
  (void)a;
  (void)n;
  FWReach *r = [[FWReach alloc] init];
  r->_last = reachFlags();
  return r;
}

BOOL SCNetworkReachabilityGetFlags(id r, unsigned *f) {
  (void)r;
  *f = reachFlags();
  return YES;
}

BOOL SCNetworkReachabilitySetCallback(FWReach *r, void (*cb)(id, unsigned, void *), SCContext *c) {
  r->_cb = cb;
  r->_info = c ? c->info : 0;
  return YES;
}

BOOL SCNetworkReachabilityScheduleWithRunLoop(FWReach *r, void *rl, id m) {
  (void)rl;
  (void)m;
  if (!reaches) {
    reaches = [[NSMutableArray alloc] init];
  }
  if (!r->_sched) {
    r->_sched = YES;
    [reaches addObject:r];
  }
  return YES;
}

BOOL SCNetworkReachabilityUnscheduleFromRunLoop(FWReach *r, void *rl, id m) {
  (void)rl;
  (void)m;
  if (r->_sched) {
    r->_sched = NO;
    [reaches removeObject:r];
  }
  return YES;
}

// ---- polling, every tick
extern void fw_socket_poll(void) __attribute__((weak));

void fw_net_poll(void) {
  void *self = fw_self();
  if ([loads count]) {
    for (FWLoad *l in [[loads copy] autorelease]) {
      if (l->_rl == self) {
        BOOL fin = [l->_owner isKindOfClass:[NSURLSessionTask class]]
                       ? pollTask((NSURLSessionTask *)l->_owner)
                       : pollConnection((NSURLConnection *)l->_owner);
        if (fin) {
          l->_done = YES;
          [loads removeObject:l];
        }
      }
    }
  }
  if ([streams count]) {
    for (FWStream *s in [[streams copy] autorelease]) {
      if (s->_rl == self) {
        pollStream(s);
      }
    }
  }
  if (self != fw_main()) {
    return;
  }
  if ([reaches count]) {
    unsigned f = reachFlags();
    for (FWReach *r in [[reaches copy] autorelease]) {
      if ((int)f != r->_last) {
        r->_last = (int)f;
        if (r->_cb) {
          r->_cb(r, f, r->_info);
        }
      }
    }
  }
  if (fw_socket_poll) {
    fw_socket_poll();
  }
}

// whether the calling thread's run loop (a worker's) has connections to look after; and none are left for a
// thread that ended
BOOL fw_net_busy(void) {
  void *self = fw_self();
  for (FWLoad *l in loads) {
    if (l->_rl == self) {
      return YES;
    }
  }
  for (FWStream *s in streams) {
    if (s->_rl == self) {
      return YES;
    }
  }
  return NO;
}

void fw_net_drop(void *rl) {
  for (FWLoad *l in [[loads copy] autorelease]) {
    if (l->_rl == rl) {
      [loads removeObject:l];
    }
  }
  for (FWStream *s in [[streams copy] autorelease]) {
    if (s->_rl == rl) {
      s->_scheduled = NO;
      [streams removeObject:s];
    }
  }
}
