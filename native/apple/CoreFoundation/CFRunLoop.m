// The local notification center and CFRunLoop
#include "CoreFoundation.h"

id CFNotificationCenterGetLocalCenter(void) {
  return [objc_lookUpClass("NSNotificationCenter") performSelector:@selector(defaultCenter)];
}

@interface FWCFObserver : NSObject {
@public
  void (*_cb)(id, const void *, id, const void *, id);
  const void *_obs;
}
@end

@implementation FWCFObserver

- (void)note:(id)n {
  _cb(CFNotificationCenterGetLocalCenter(), _obs, [n performSelector:@selector(name)],
      [n performSelector:@selector(object)], [n performSelector:@selector(userInfo)]);
}

@end

static id cfobservers;

void CFNotificationCenterAddObserver(id c, const void *obs,
                                     void (*cb)(id, const void *, id, const void *, id), id name,
                                     const void *obj, int behavior) {
  (void)behavior;
  FWCFObserver *o = [[FWCFObserver alloc] init];
  o->_cb = cb;
  o->_obs = obs;
  if (!cfobservers) {
    cfobservers = [[NSMutableArray alloc] init];
  }
  [cfobservers addObject:o];
  [o release];
  [c addObserver:o selector:@selector(note:) name:name object:(id)obj];
}

void CFNotificationCenterRemoveEveryObserver(id c, const void *obs) {
  for (NSInteger i = (NSInteger)[cfobservers count] - 1; i >= 0; i--) {
    FWCFObserver *o = [cfobservers objectAtIndex:i];
    if (o->_obs == obs) {
      [c removeObserver:o];
      [cfobservers removeObjectAtIndex:i];
    }
  }
}

void *CFRunLoopGetCurrent(void) {
  return fw_self();
}

id kCFRunLoopDefaultMode = @"kCFRunLoopDefaultMode", kCFRunLoopCommonModes = @"kCFRunLoopCommonModes";

// run loop sources: version-0 sources are signalled and then performed on the next turn of the loop
typedef struct {
  CFIndex version;
  void *info;
  const void *(*retain)(const void *);
  void (*release)(const void *);
  id (*desc)(const void *);
  BOOL (*equal)(const void *, const void *);
  unsigned (*hash)(const void *);
  void (*schedule)(void *, void *, id);
  void (*cancel)(void *, void *, id);
  void (*perform)(void *);
} CFRunLoopSourceContext;

@interface FWLoopSource : NSObject {
@public
  CFRunLoopSourceContext ctx;
  void *rl;
  int signalled, added, valid;
  FWLoopSource *next;
}
@end

@implementation FWLoopSource
@end

typedef FWLoopSource src_t;  // a run loop keeps what is added to it
static src_t *sources;

void CFRunLoopAddSource(void *rl, src_t *s, id mode) {
  (void)rl;
  (void)mode;
  if (!s || s->added) {
    return;
  }
  [s retain];
  s->added = 1;
  s->rl = rl;
  s->next = sources;
  sources = s;
  if (s->ctx.schedule) {
    s->ctx.schedule(s->ctx.info, rl, mode);
  }
}

void CFRunLoopRemoveSource(void *rl, src_t *s, id mode) {
  (void)rl;
  (void)mode;
  for (src_t **pp = &sources; *pp; pp = &(*pp)->next) {
    if (*pp == s) {
      *pp = s->next;
      s->added = 0;
      [s release];
      break;
    }
  }
}

// called from fw_loop_turn
void fw_run_sources(void) {
  void *self = fw_self();
  for (src_t *s = sources, *n; s; s = n) {
    [s retain];
    if (s->rl == self && s->signalled && s->valid) {
      s->signalled = 0;
      if (s->ctx.perform) {
        s->ctx.perform(s->ctx.info);
      }
    }
    n = s->next;
    [s release];
  }
}

// what a worker's run loop is made of (CTIsolateRunLoop): one observer of its entry and a repeating timer
int fw_timer_add(double, void (*)(void *), void *);
void fw_timers_drop(void *owner);
void reflashed_loop_run(void);
void reflashed_loop_stop(void *rl);

typedef struct {
  CFIndex version;
  void *info;
  const void *(*retain)(const void *);
  void (*release)(const void *);
  id (*desc)(const void *);
} CFRunLoopPartContext;
@class FWLoopPart;
typedef FWLoopPart part_t;

@interface FWLoopPart : NSObject {
@public
  void (*timer)(part_t *, void *), (*observe)(part_t *, unsigned, void *);
  void *info, *rl;
  unsigned acts;
  double every, at;
  part_t *next;
}
@end

@implementation FWLoopPart
@end

static part_t *parts;

static part_t *new_part(const CFRunLoopPartContext *context) {
  part_t *p = [FWLoopPart new];
  p->info = context ? context->info : 0;
  return p;
}

static void add_part(void *rl, part_t *p) {
  [p retain];
  p->rl = rl;
  p->next = parts;
  parts = p;
}

void *CFRunLoopObserverCreate(void *al, unsigned acts, BOOL repeats, CFIndex order,
                              void (*f)(part_t *, unsigned, void *), CFRunLoopPartContext *c) {
  (void)al;
  (void)repeats;
  (void)order;
  part_t *p = new_part(c);
  p->observe = f;
  p->acts = acts;
  return p;
}

void CFRunLoopAddObserver(void *rl, part_t *p, id mode) {
  (void)mode;
  add_part(rl, p);
}

void *CFRunLoopTimerCreate(void *al, double at, double every, unsigned flags, CFIndex order,
                           void (*f)(part_t *, void *), CFRunLoopPartContext *c) {
  (void)al;
  (void)flags;
  (void)order;
  part_t *p = new_part(c);
  p->timer = f;
  p->at = at;
  p->every = every * 1000;
  return p;
}

static void part_fire(void *c) {
  part_t *p = c;
  double now = host_now();
  // the next slot after now
  if (p->every > 0) {
    p->at += p->every;
    if (p->at <= now) {
      p->at = now + p->every;
    }
    fw_timer_add(p->at, part_fire, p);
  }
  p->timer(p, p->info);
}

double CFAbsoluteTimeGetCurrent(void);

void CFRunLoopAddTimer(void *rl, part_t *p, id mode) {
  (void)mode;
  add_part(rl, p);
  double ms = (p->at - CFAbsoluteTimeGetCurrent()) * 1000;
  p->at = host_now() + (ms > 0 ? ms : 0);
  fw_timer_add(p->at, part_fire, p);
}

void CFRunLoopStop(void *rl) {
  if (rl != fw_main()) {
    reflashed_loop_stop(rl);
  }
}

void CFRunLoopRun(void) {
  // the page's event loop is the main one
  void *rl = fw_self();
  if (rl == fw_main()) {
    return;
  }
  reflashed_loop_run();
}

// kCFRunLoopEntry
void fw_loop_entry(void) {
  for (part_t *p = parts; p; p = p->next) {
    if (p->rl == fw_self() && p->observe && p->acts & 1) {
      p->observe(p, 1, p->info);
    }
  }
}

// the thread ended (platform/threads/green_threads.c): what its loop still held
void fw_loop_drop(void *rl) {
  fw_timers_drop(rl);
  for (part_t **pp = &parts; *pp;) {
    if ((*pp)->rl == rl) {
      part_t *p = *pp;
      *pp = p->next;
      [p release];
    } else {
      pp = &(*pp)->next;
    }
  }
  for (src_t **pp = &sources; *pp;) {
    if ((*pp)->rl == rl) {
      src_t *s = *pp;
      s->added = 0;
      s->rl = 0;
      *pp = s->next;
      [s release];
    } else {
      pp = &(*pp)->next;
    }
  }
  fw_net_drop(rl);
}
