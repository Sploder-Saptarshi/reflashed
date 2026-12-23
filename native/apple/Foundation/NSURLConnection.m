// NSURLConnection (delegate style, as older iOS code paths use it)
#include "URLLoad.h"

@interface NSURLConnection : NSObject {
@public
  id _req, _delegate;
  FWLoad *_load;
  BOOL _started;
}
@end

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
  fw_load_start(_load, _req);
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

BOOL fw_connection_poll(id connection) {
  NSURLConnection *c = connection;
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
    err = fw_url_error(-1001, l->_url);
  } else if (st == 3) {
    fin = YES;
    err = fw_url_error(host_http_error(l->_id), l->_url);
  } else {
    if (st >= 1 && !l->_respSent) {
      l->_respSent = YES;
      if ([d respondsToSelector:@selector(connection:didReceiveResponse:)]) {
        [d connection:c didReceiveResponse:fw_load_response(l)];
      }
    }
    if (st >= 1 && !l->_cancelled) {
      id chunk = fw_load_read(l);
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
