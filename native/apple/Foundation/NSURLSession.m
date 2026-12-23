// NSURLSession: what AIR's URLLoader uses (cocoa_urlstream)
#include "URLLoad.h"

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
  fw_load_start(_load, _req);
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
  for (FWLoad *l in fw_loads) {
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

BOOL fw_session_task_poll(id task) {
  NSURLSessionTask *t = task;
  FWLoad *l = t->_load;
  NSURLSession *s = t->_session;
  id d = s->_delegate;
  if (t->_state == 1) {
    return NO;
  }
  if (l->_cancelled) {
    taskFinish(t, fw_url_error(-999, l->_url));
    return YES;
  }
  int st = host_http_state(l->_id);
  if (st == 0 && l->_timeout > 0 && host_now() - l->_started > l->_timeout) {
    taskFinish(t, fw_url_error(-1001, l->_url));
    return YES;
  }
  if (st == 3) {
    taskFinish(t, fw_url_error(host_http_error(l->_id), l->_url));
    return YES;
  }
  if (st >= 1 && !l->_respSent) {
    l->_respSent = YES;
    t->_response = [fw_load_response(l) retain];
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
        taskFinish(t, fw_url_error(-999, l->_url));
        return YES;
      }
    }
  }
  if (st >= 1) {
    id chunk = fw_load_read(l);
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
