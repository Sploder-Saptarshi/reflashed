// CALayer, CAEAGLLayer and CATransaction
#include "UIKit/UIKit.h"

@implementation CALayer

+ (id)layer {
  return [[[self alloc] init] autorelease];
}

- (id)init {
  _scale = 1;
  _anchor.x = _anchor.y = 0.5f;
  _xform.a = _xform.d = 1;
  return self;
}

- (void)dealloc {
  [_sublayers release];
  [_props release];
  [super dealloc];
}

- (CGRect)bounds {
  return _bounds;
}

- (void)setBounds:(CGRect)b {
  _bounds = b;
}

- (CGPoint)position {
  return _position;
}

- (void)setPosition:(CGPoint)p {
  _position = p;
}

- (CGPoint)anchorPoint {
  return _anchor;
}

- (void)setAnchorPoint:(CGPoint)p {
  _anchor = p;
}

- (CGRect)frame {
  return fw_rect(_position.x - _bounds.size.width * _anchor.x, _position.y - _bounds.size.height * _anchor.y,
                 _bounds.size.width, _bounds.size.height);
}

- (void)setFrame:(CGRect)f {
  _bounds.size = f.size;
  _position.x = f.origin.x + f.size.width * _anchor.x;
  _position.y = f.origin.y + f.size.height * _anchor.y;
}

- (CGFloat)contentsScale {
  return _scale;
}

- (void)setContentsScale:(CGFloat)s {
  _scale = s;
}

- (BOOL)isOpaque {
  return _opaque;
}

- (void)setOpaque:(BOOL)o {
  _opaque = o;
}

- (BOOL)isHidden {
  return _hidden;
}

- (void)setHidden:(BOOL)h {
  _hidden = h;
}

- (id)delegate {
  return _delegate;
}

- (void)setDelegate:(id)d {
  _delegate = d;
}

- (id)sublayers {
  return _sublayers;
}

- (id)superlayer {
  return _superlayer;
}

- (void)addSublayer:(id)l {
  if (!_sublayers) {
    _sublayers = [[NSMutableArray alloc] init];
  }
  [_sublayers addObject:l];
  ((CALayer *)l)->_superlayer = self;
}

- (void)removeFromSuperlayer {
  if (_superlayer) {
    CALayer *s = _superlayer;
    _superlayer = nil;
    [s->_sublayers removeObject:self];
  }
}

- (void)setNeedsDisplay {
  if ([_delegate respondsToSelector:@selector(displayLayer:)]) {
    [_delegate performSelector:@selector(displayLayer:) withObject:self];
  }
}

- (void)setNeedsLayout {
}

- (void)setValue:(id)v forKey:(id)k {
  if (!_props) {
    _props = [[NSMutableDictionary alloc] init];
  }
  [_props setObject:v forKeyedSubscript:k];
}

- (id)valueForKey:(id)k {
  return [_props objectForKey:k];
}

- (CGAffineTransform)affineTransform {
  return _xform;
}

- (void)setAffineTransform:(CGAffineTransform)t {
  _xform = t;
}

- (void)setBorderWidth:(CGFloat)w {
  (void)w;
}

- (void)setMasksToBounds:(BOOL)m {
  (void)m;
}

- (void)setContents:(id)c {
  (void)c;
}

- (void)setBackgroundColor:(void *)c {
  (void)c;
}

@end

@interface CAEAGLLayer : CALayer {
@public
  id _drawable;
}
@end

@implementation CAEAGLLayer

- (id)drawableProperties {
  return _drawable;
}

- (void)setDrawableProperties:(id)p {
  [p retain];
  [_drawable release];
  _drawable = p;
}

- (void)dealloc {
  [_drawable release];
  [super dealloc];
}

@end

@interface CATransaction : NSObject
@end

// layers here change at once (nothing is animated), so a transaction only keeps its values, nested per
// begin/commit
static id txStack;

@implementation CATransaction

+ (id)top {
  if (!txStack) {
    txStack = [[NSMutableArray alloc] initWithObjects:[NSMutableDictionary dictionary], nil];
  }
  return [txStack lastObject];
}

+ (void)begin {
  [self top];
  [txStack addObject:[[[self top] mutableCopy] autorelease]];
}

+ (void)commit {
  if ([txStack count] > 1) {
    [txStack removeLastObject];
  }
}

+ (void)flush {
}

+ (void)setValue:(id)v forKey:(id)k {
  if (v) {
    [[self top] setObject:v forKey:k];
  } else {
    [[self top] removeObjectForKey:k];
  }
}

+ (id)valueForKey:(id)k {
  return [[self top] objectForKey:k];
}

+ (void)setDisableActions:(BOOL)d {
  [self setValue:[NSNumber numberWithBool:d] forKey:@"disableActions"];
}

+ (BOOL)disableActions {
  return [[self valueForKey:@"disableActions"] boolValue];
}

+ (void)setAnimationDuration:(double)d {
  [self setValue:[NSNumber numberWithDouble:d] forKey:@"animationDuration"];
}

+ (double)animationDuration {
  id v = [self valueForKey:@"animationDuration"];
  return v ? [v doubleValue] : 0.25;
}

+ (void)setCompletionBlock:(void (^)(void))b {
  if (b) {
    b();
  }
}

@end
