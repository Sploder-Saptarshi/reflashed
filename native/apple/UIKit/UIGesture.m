// Touches and gesture recognizers (CTStageView builds its own from these)
#include "frameworks.h"

@interface UITouch : NSObject {
@public
  CGPoint _p, _prev;
  NSInteger _phase, _taps;
  double _ts;
  id _view;
  CGFloat _force;
}
@end

@implementation UITouch

- (CGPoint)locationInView:(id)v {
  return [v convertPoint:_p fromView:nil];
}

- (CGPoint)previousLocationInView:(id)v {
  return [v convertPoint:_prev fromView:nil];
}

- (NSInteger)phase {
  return _phase;
}

- (NSInteger)tapCount {
  return _taps;
}

- (double)timestamp {
  return _ts;
}

- (id)view {
  return _view;
}

- (id)window {
  return [_view window];
}

- (CGFloat)force {
  return _force;
}

- (CGFloat)maximumPossibleForce {
  return 1;
}

- (CGFloat)majorRadius {
  return 10;
}

- (NSInteger)type {
  return 0;
}

@end

@interface UIEvent : NSObject {
@public
  id _touches;
  double _ts;
}
@end

@implementation UIEvent

- (id)allTouches {
  return _touches;
}

- (id)touchesForView:(id)v {
  (void)v;
  return _touches;
}

- (double)timestamp {
  return _ts;
}

- (NSInteger)type {
  return 0;
}

@end

@interface UIGestureRecognizer : NSObject {
@public
  id _target;
  SEL _action;
  id _view, _delegate;
  NSInteger _state;
  BOOL _enabled, _cancels, _delays;
  NSUInteger _taps, _touches;
}
@end

@implementation UIGestureRecognizer

- (id)initWithTarget:(id)t action:(SEL)a {
  _target = t;
  _action = a;
  _enabled = YES;
  _taps = 1;
  _touches = 1;
  return self;
}

- (void)addTarget:(id)t action:(SEL)a {
  _target = t;
  _action = a;
}

- (id)view {
  return _view;
}

- (NSInteger)state {
  return _state;
}

- (BOOL)isEnabled {
  return _enabled;
}

- (void)setEnabled:(BOOL)e {
  _enabled = e;
}

- (void)setDelegate:(id)d {
  _delegate = d;
}

- (id)delegate {
  return _delegate;
}

- (void)setCancelsTouchesInView:(BOOL)c {
  _cancels = c;
}

- (void)setDelaysTouchesBegan:(BOOL)d {
  _delays = d;
}

- (void)setDelaysTouchesEnded:(BOOL)d {
  (void)d;
}

- (void)setNumberOfTapsRequired:(NSUInteger)n {
  _taps = n;
}

- (void)setNumberOfTouchesRequired:(NSUInteger)n {
  _touches = n;
}

- (NSUInteger)numberOfTouches {
  return _touches;
}

- (CGPoint)locationInView:(id)v {
  (void)v;
  CGPoint p = {0, 0};
  return p;
}

- (void)requireGestureRecognizerToFail:(id)g {
  (void)g;
}

@end

@interface UITapGestureRecognizer : UIGestureRecognizer
@end

@implementation UITapGestureRecognizer
@end

@interface UIPinchGestureRecognizer : UIGestureRecognizer
@end

@implementation UIPinchGestureRecognizer

- (CGFloat)scale {
  return 1;
}

- (CGFloat)velocity {
  return 0;
}

@end

@interface UIRotationGestureRecognizer : UIGestureRecognizer
@end

@implementation UIRotationGestureRecognizer

- (CGFloat)rotation {
  return 0;
}

@end

@interface UIPanGestureRecognizer : UIGestureRecognizer
@end

@implementation UIPanGestureRecognizer

- (CGPoint)translationInView:(id)v {
  (void)v;
  CGPoint p = {0, 0};
  return p;
}

- (void)setMinimumNumberOfTouches:(NSUInteger)n {
  (void)n;
}

- (void)setMaximumNumberOfTouches:(NSUInteger)n {
  (void)n;
}

@end

@interface UISwipeGestureRecognizer : UIGestureRecognizer
@end

@implementation UISwipeGestureRecognizer

- (void)setDirection:(NSUInteger)d {
  (void)d;
}

- (NSUInteger)direction {
  return 0;
}

@end

@interface UILongPressGestureRecognizer : UIGestureRecognizer
@end

@implementation UILongPressGestureRecognizer

- (void)setMinimumPressDuration:(double)d {
  (void)d;
}

@end
