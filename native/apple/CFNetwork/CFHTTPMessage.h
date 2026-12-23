#pragma once
#include "frameworks.h"

@interface FWHTTPMessage : NSObject {
@public
  id _method, _url, _version, _headers, _body, _status, _statusLine;
  BOOL _request, _complete;
}
@end

void CFHTTPMessageSetBody(FWHTTPMessage *m, id body);
