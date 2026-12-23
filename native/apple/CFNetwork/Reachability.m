// Proxy settings and reachability: the browser chooses proxies; reachability follows navigator.onLine
#include "Foundation/URLLoad.h"

int host_online(void);

id CFNetworkCopySystemProxySettings(void) {
  return [[NSDictionary alloc] initWithObjectsAndKeys:[NSNumber numberWithInt:0], @"HTTPEnable",
                                                      [NSNumber numberWithInt:0], @"HTTPSEnable", nil];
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

void fw_reachability_poll(void) {
  unsigned flags = reachFlags();
  for (FWReach *r in [[reaches copy] autorelease]) {
    if ((int)flags != r->_last) {
      r->_last = (int)flags;
      if (r->_cb) {
        r->_cb(r, flags, r->_info);
      }
    }
  }
}
