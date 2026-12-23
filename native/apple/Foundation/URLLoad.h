#pragma once
#include "frameworks.h"

// the page's side: src/player/host/network/http.ts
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
double host_now(void);

@interface NSError : NSObject
+ (id)errorWithDomain:(id)d code:(NSInteger)c userInfo:(id)u;
@end

@interface NSURL : NSObject
+ (id)URLWithString:(id)s;
@end

@protocol NSMutableCopying
- (id)mutableCopyWithZone:(void *)z;
@end

@interface NSURLRequest : NSObject <NSCopying, NSMutableCopying> {
@public
  id _url, _method, _headers, _body;
  double _timeout;
  NSUInteger _cache;
  BOOL _cookies;
}
+ (id)requestWithURL:(id)url;
- (id)URL;
- (id)valueForHTTPHeaderField:(id)name;
@end

@interface NSMutableURLRequest : NSURLRequest
- (void)setHTTPMethod:(id)method;
- (void)setHTTPBody:(id)body;
- (void)setValue:(id)value forHTTPHeaderField:(id)name;
- (void)setAllHTTPHeaderFields:(id)fields;
@end

@interface NSURLResponse : NSObject {
@public
  id _url, _mime, _enc;
  long long _len;
}
- (long long)expectedContentLength;
@end

@interface NSHTTPURLResponse : NSURLResponse {
@public
  NSInteger _status;
  id _headers;
}
- (id)initWithURL:(id)url statusCode:(NSInteger)status HTTPVersion:(id)version headerFields:(id)fields;
@end

@interface FWLoad : NSObject {
@public
  void *_rl;
  int _id, _state;
  id _owner, _response, _url;
  BOOL _respSent, _done, _cancelled;
  double _started, _timeout;
}
@end

extern id fw_loads;  // the FWLoad objects in flight

int fw_load_start(FWLoad *l, id request);
id fw_load_response(FWLoad *l);  // an NSHTTPURLResponse
id fw_load_read(FWLoad *l);  // what has arrived since the last call; nil: nothing
id fw_http_text(int id, int what);  // see host_http_text
id fw_http_headers(id text);  // as a dictionary
id fw_url_error(int code, id url);

// Deliver what has arrived to a load's owner. YES: the load has finished.
BOOL fw_session_task_poll(id task);
BOOL fw_connection_poll(id connection);

// The same for CF streams and reachability, which have no owner
void fw_streams_poll(void *thread);
BOOL fw_streams_busy(void *thread);
void fw_streams_drop(void *thread);
void fw_reachability_poll(void);
