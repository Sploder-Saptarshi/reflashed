// NSRunLoop and NSTimer: the page's event loop runs them (see fw_tick)
#include "frameworks.h"

extern int fw_timer_add(double at, void (*fn)(void *), void *ctx);
extern void fw_timer_cancel(int id);

@interface NSTimer : NSObject {
@public
  id _target, _info;
  SEL _sel;
  double _interval;
  BOOL _repeats, _valid;
  int _id;
  void *_block;
  double _fire;
}
@end

static void timer_fire(void *c);

@implementation NSTimer

+ (id)timerWithTimeInterval:(NSTimeInterval)t target:(id)tg selector:(SEL)s userInfo:(id)u repeats:(BOOL)r {
  NSTimer *x = [[self alloc] init];
  x->_target = [tg retain];
  x->_sel = s;
  x->_info = [u retain];
  x->_interval = t < 0.0001 ? 0.0001 : t;
  x->_repeats = r;
  x->_valid = YES;
  return [x autorelease];
}

+ (id)scheduledTimerWithTimeInterval:(NSTimeInterval)t
                              target:(id)tg
                            selector:(SEL)s
                            userInfo:(id)u
                             repeats:(BOOL)r {
  id x = [self timerWithTimeInterval:t target:tg selector:s userInfo:u repeats:r];
  [[objc_lookUpClass("NSRunLoop") currentRunLoop] addTimer:x forMode:nil];
  return x;
}

+ (id)timerWithTimeInterval:(NSTimeInterval)t repeats:(BOOL)r block:(void (^)(id))b {
  NSTimer *x = [self timerWithTimeInterval:t target:nil selector:0 userInfo:nil repeats:r];
  x->_block = _Block_copy(b);
  return x;
}

+ (id)scheduledTimerWithTimeInterval:(NSTimeInterval)t repeats:(BOOL)r block:(void (^)(id))b {
  id x = [self timerWithTimeInterval:t repeats:r block:b];
  [[objc_lookUpClass("NSRunLoop") currentRunLoop] addTimer:x forMode:nil];
  return x;
}

- (void)dealloc {
  [_target release];
  [_info release];
  if (_block) {
    _Block_release(_block);
  }
  [super dealloc];
}

- (void)schedule {
  if (_valid && !_id) {
    _fire = host_now() + _interval * 1000;
    [self retain];
    _id = fw_timer_add(_fire, timer_fire, self);
  }
}

- (void)fire {
  if (!_valid) {
    return;
  }
  if (_block) {
    ((void (^)(id))_block)(self);
  } else {
    fw_perform(_target, _sel, self, nil);
  }
}

- (void)invalidate {
  if (!_valid) {
    return;
  }
  _valid = NO;
  if (_id) {
    fw_timer_cancel(_id);
    _id = 0;
    [self release];
  }
}

- (BOOL)isValid {
  return _valid;
}

- (id)userInfo {
  return _info;
}

- (NSTimeInterval)timeInterval {
  return _interval;
}

- (id)fireDate {
  return [objc_lookUpClass("NSDate") dateWithTimeIntervalSinceNow:(_fire - host_now()) / 1000.0];
}

- (void)setFireDate:(id)d {
  double ms = [d timeIntervalSinceNow] * 1000;
  if (_id) {
    fw_timer_cancel(_id);
    _id = 0;
    [self release];
  }
  if (_valid) {
    _fire = host_now() + ms;
    [self retain];
    _id = fw_timer_add(_fire, timer_fire, self);
  }
}

- (void)setTolerance:(double)t {
  (void)t;
}

@end

static void timer_fire(void *c) {
  NSTimer *t = c;
  t->_id = 0;
  [t fire];
  if (t->_valid && t->_repeats) {  // next slot after now, as a repeating NSTimer skips missed fires
    double now = host_now();
    t->_fire += t->_interval * 1000;
    if (t->_fire < now) {
      t->_fire = now + t->_interval * 1000;
    }
    t->_id = fw_timer_add(t->_fire, timer_fire, t);
  } else {
    t->_valid = NO;
    [t release];
  }
}

@interface NSRunLoop : NSObject
@end

@implementation NSRunLoop

// one object: what is added goes to the calling thread's loop
+ (id)currentRunLoop {
  static id r;
  if (!r) {
    r = [[self alloc] init];
  }
  return r;
}

+ (id)mainRunLoop {
  return [self currentRunLoop];
}

- (void)addTimer:(NSTimer *)t forMode:(id)m {
  (void)m;
  [t schedule];
}

- (void)addPort:(id)p forMode:(id)m {
  (void)p;
  (void)m;
}

- (void)run {
  host_objc_unimpl("NSRunLoop", "run (the host event loop runs instead)");
}

- (BOOL)runMode:(id)m beforeDate:(id)d {
  (void)m;
  (void)d;
  extern double fw_tick(void);
  fw_tick();
  return YES;
}

- (void)runUntilDate:(id)d {
  (void)d;
  extern double fw_tick(void);
  fw_tick();
}

- (void *)getCFRunLoop {
  return fw_self();
}

- (id)currentMode {
  return @"kCFRunLoopDefaultMode";
}

@end
