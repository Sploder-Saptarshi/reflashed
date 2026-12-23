// One request of the page's fetch in flight, shared by sessions, connections and CF streams. fw_net_poll
// (every tick) turns its progress into delegate calls. The browser follows redirects, sends cookies and
// answers authentication itself, so those callbacks never fire.
#include "URLLoad.h"

@interface NSURLSessionTask : NSObject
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

id fw_loads;

id fw_http_text(int hid, int what) {
  int n = host_http_text(hid, what, 0, 0);
  char *b = malloc(n + 1);
  host_http_text(hid, what, b, n + 1);
  b[n] = 0;
  id s = fw_str(b);
  free(b);
  return s;
}

id fw_http_headers(id text) {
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

id fw_url_error(int code, id url) {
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

int fw_load_start(FWLoad *l, id req) {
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
  if (!fw_loads) {
    fw_loads = [[NSMutableArray alloc] init];
  }
  [fw_loads addObject:l];
  return l->_id;
}

id fw_load_response(FWLoad *l) {
  id u = [NSURL URLWithString:fw_http_text(l->_id, 0)] ?: l->_url;
  NSHTTPURLResponse *r = [[NSHTTPURLResponse alloc] initWithURL:u
                                                     statusCode:host_http_status(l->_id)
                                                    HTTPVersion:@"HTTP/1.1"
                                                   headerFields:fw_http_headers(fw_http_text(l->_id, 1))];
  double n = host_http_length(l->_id);
  r->_len = n < 0 ? -1 : (long long)n;
  return [r autorelease];
}

id fw_load_read(FWLoad *l) {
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

void fw_net_poll(void) {
  void *self = fw_self();
  for (FWLoad *l in [[fw_loads copy] autorelease]) {
    if (l->_rl != self) {
      continue;
    }
    BOOL finished = [l->_owner isKindOfClass:[NSURLSessionTask class]] ? fw_session_task_poll(l->_owner)
                                                                       : fw_connection_poll(l->_owner);
    if (finished) {
      l->_done = YES;
      [fw_loads removeObject:l];
    }
  }
  fw_streams_poll(self);
  if (self == fw_main()) {
    fw_reachability_poll();
  }
}

// whether the calling thread's run loop (a worker's) has connections to look after
BOOL fw_net_busy(void) {
  void *self = fw_self();
  for (FWLoad *l in fw_loads) {
    if (l->_rl == self) {
      return YES;
    }
  }
  return fw_streams_busy(self);
}

// none are left for a thread that ended
void fw_net_drop(void *thread) {
  for (FWLoad *l in [[fw_loads copy] autorelease]) {
    if (l->_rl == thread) {
      [fw_loads removeObject:l];
    }
  }
  fw_streams_drop(thread);
}
