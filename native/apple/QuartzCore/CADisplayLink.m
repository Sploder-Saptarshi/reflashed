// CADisplayLink: fired from the page's requestAnimationFrame through fw_display_tick()
#include "UIKit/UIKit.h"

@interface CADisplayLink : NSObject {
@public
  id _target;
  SEL _sel;
  BOOL _paused, _added;
  NSInteger _interval, _fps;
  double _ts, _dur;
  NSInteger _count;
}
@end

static id links;

@implementation CADisplayLink

+ (id)displayLinkWithTarget:(id)t selector:(SEL)s {
  CADisplayLink *l = [[self alloc] init];
  l->_target = [t retain];
  l->_sel = s;
  l->_interval = 1;
  return [l autorelease];
}

- (void)dealloc {
  [_target release];
  [super dealloc];
}

- (void)addToRunLoop:(id)rl forMode:(id)m {
  (void)rl;
  (void)m;
  if (!links) {
    links = [[NSMutableArray alloc] init];
  }
  if (!_added) {
    [links addObject:self];
    _added = YES;
  }
}

- (void)removeFromRunLoop:(id)rl forMode:(id)m {
  [self invalidate];
  (void)rl;
  (void)m;
}

- (void)invalidate {
  if (_added) {
    _added = NO;
    [links removeObjectIdenticalTo:self];
  }
}

- (BOOL)isPaused {
  return _paused;
}

- (void)setPaused:(BOOL)p {
  _paused = p;
}

- (NSInteger)frameInterval {
  return _interval;
}

- (void)setFrameInterval:(NSInteger)i {
  _interval = i < 1 ? 1 : i;
}

- (NSInteger)preferredFramesPerSecond {
  return _fps;
}

- (void)setPreferredFramesPerSecond:(NSInteger)f {
  _fps = f;
  _interval = f > 0 && f < 60 ? (60 + f / 2) / f : 1;
}

- (double)timestamp {
  return _ts;
}

- (double)targetTimestamp {
  return _ts + _dur;
}

- (double)duration {
  return _dur;
}

- (void)fire:(double)now {
  if (_paused || (++_count % _interval)) {
    return;
  }
  _dur = _ts ? now - _ts : 1.0 / 60;
  _ts = now;
  fw_perform(_target, _sel, self, nil);
}

@end

// host calls this once per animation frame (seconds); returns how many display links are waiting
int fw_display_tick(double seconds) {
  if (!links || ![links count]) {
    return 0;
  }
  id pool = [[NSAutoreleasePool alloc] init];
  id copy = [links copy];
  for (CADisplayLink *l in copy) {
    if (l->_added) {
      [l fire:seconds];
    }
  }
  [copy release];
  [pool release];
  return (int)[links count];
}
