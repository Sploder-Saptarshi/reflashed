// CFNetwork's HTTP messages (CTHTTPPost)
#include "CFHTTPMessage.h"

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

id CFHTTPMessageCopyAllHeaderFields(FWHTTPMessage *m) {
  return [m->_headers copy];
}

void CFHTTPMessageSetBody(FWHTTPMessage *m, id b) {
  b = [b copy];
  [m->_body release];
  m->_body = b;
}

NSInteger CFHTTPMessageGetResponseStatusCode(FWHTTPMessage *m) {
  return (NSInteger)(intptr_t)m->_status;
}
