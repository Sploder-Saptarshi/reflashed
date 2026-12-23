// UIView animation blocks: views here change at once, so the changes apply immediately and the completion
// (block or delegate selector) runs on the next turn of the run loop, as it would once an animation ended
#include "UIKit.h"

static id animDelegate, animID;
static SEL animStop;
static void *animCtx;
static int animDepth;
static BOOL animEnabled = YES;

@interface FWAnimDone : NSObject {
@public
  void (^_done)(BOOL);
  id _del, _id;
  SEL _stop;
  void *_ctx;
}
@end

@implementation FWAnimDone

- (void)fire {
  if (_done) {
    _done(YES);
  }
  if (_del && _stop) {
    ((void (*)(id, SEL, id, id, void *))objc_msg_lookup(_del, _stop))(_del, _stop, _id,
                                                                      [NSNumber numberWithBool:YES], _ctx);
  }
}

- (void)dealloc {
  [_done release];
  [_del release];
  [_id release];
  [super dealloc];
}

@end

static void finishLater(void (^done)(BOOL), id del, SEL stop, id ident, void *ctx) {
  if (!done && !(del && stop)) {
    return;
  }
  FWAnimDone *d = [[[FWAnimDone alloc] init] autorelease];
  d->_done = [done copy];
  d->_del = [del retain];
  d->_stop = stop;
  d->_id = [ident retain];
  d->_ctx = ctx;
  [d performSelector:@selector(fire) withObject:nil afterDelay:0];
}

@implementation UIView (FWAnimations)

+ (void)beginAnimations:(id)ident context:(void *)ctx {
  if (animDepth++ == 0) {
    [animID release];
    animID = [ident retain];
    animCtx = ctx;
    animDelegate = nil;
    animStop = 0;
  }
}

+ (void)commitAnimations {
  if (animDepth > 0 && --animDepth == 0) {
    finishLater(nil, animDelegate, animStop, animID, animCtx);
  }
}

+ (void)setAnimationDelegate:(id)d {
  animDelegate = d;
}

+ (void)setAnimationDidStopSelector:(SEL)s {
  animStop = s;
}

+ (void)setAnimationWillStartSelector:(SEL)s {
  (void)s;
}

+ (void)setAnimationDuration:(double)d {
  (void)d;
}

+ (void)setAnimationDelay:(double)d {
  (void)d;
}

+ (void)setAnimationCurve:(NSInteger)c {
  (void)c;
}

+ (void)setAnimationBeginsFromCurrentState:(BOOL)b {
  (void)b;
}

+ (void)setAnimationTransition:(NSInteger)t forView:(id)v cache:(BOOL)c {
  (void)t;
  (void)v;
  (void)c;
}

+ (void)setAnimationsEnabled:(BOOL)e {
  animEnabled = e;
}

+ (BOOL)areAnimationsEnabled {
  return animEnabled;
}

+ (void)performWithoutAnimation:(void (^)(void))b {
  b();
}

+ (void)animateWithDuration:(double)d animations:(void (^)(void))a {
  (void)d;
  if (a) {
    a();
  }
}

+ (void)animateWithDuration:(double)d animations:(void (^)(void))a completion:(void (^)(BOOL))c {
  (void)d;
  if (a) {
    a();
  }
  finishLater(c, nil, 0, nil, 0);
}

+ (void)animateWithDuration:(double)d
                      delay:(double)dl
                    options:(NSUInteger)o
                 animations:(void (^)(void))a
                 completion:(void (^)(BOOL))c {
  (void)d;
  (void)dl;
  (void)o;
  if (a) {
    a();
  }
  finishLater(c, nil, 0, nil, 0);
}

+ (void)transitionWithView:(id)v
                  duration:(double)d
                   options:(NSUInteger)o
                animations:(void (^)(void))a
                completion:(void (^)(BOOL))c {
  (void)v;
  (void)d;
  (void)o;
  if (a) {
    a();
  }
  finishLater(c, nil, 0, nil, 0);
}

@end
