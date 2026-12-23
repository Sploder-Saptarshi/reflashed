// CoreFoundation's read and write streams: HTTP requests and memory buffers
#include "CFHTTPMessage.h"
#include "Foundation/URLLoad.h"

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
  fw_load_start(s->_load, r);
  [fw_loads removeObject:s->_load];
  s->_status = sOpening;
  return YES;
}

int CFReadStreamGetStatus(FWStream *s) {
  return s->_status;
}

// for THttpPost (RTMP in HTTP) on a coroutine, which must not wait in a loop: opening counts as open, and
// reflashed_stream_waiting (platform/threads/background_threads.c) says whether there is still nothing to
// read; when there never will be, the stream has ended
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

static void pollStream(FWStream *s) {
  if (s->_kind != 1 || !s->_load || s->_status >= sAtEnd) {
    return;
  }
  int st = host_http_state(s->_load->_id);
  if (st == 3) {
    s->_status = sError;
    s->_error = [fw_url_error(host_http_error(s->_load->_id), s->_msg->_url) retain];
    emit(s, kErr);
    return;
  }
  if (st >= 1 && !s->_resp) {
    FWHTTPMessage *r = [[FWHTTPMessage alloc] init];
    r->_status = (id)(intptr_t)host_http_status(s->_load->_id);
    r->_version = @"HTTP/1.1";
    r->_headers = [fw_http_headers(fw_http_text(s->_load->_id, 1)) mutableCopy];
    r->_url = [[NSURL URLWithString:fw_http_text(s->_load->_id, 0)] retain];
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

void fw_streams_poll(void *thread) {
  for (FWStream *s in [[streams copy] autorelease]) {
    if (s->_rl == thread) {
      pollStream(s);
    }
  }
}

BOOL fw_streams_busy(void *thread) {
  for (FWStream *s in streams) {
    if (s->_rl == thread) {
      return YES;
    }
  }
  return NO;
}

void fw_streams_drop(void *thread) {
  for (FWStream *s in [[streams copy] autorelease]) {
    if (s->_rl == thread) {
      s->_scheduled = NO;
      [streams removeObject:s];
    }
  }
}
