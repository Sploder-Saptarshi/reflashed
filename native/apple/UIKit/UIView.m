// UIResponder, UIView and UIWindow: a layout tree, as nothing but AIR's own view draws
#include "UIKit.h"

@implementation UIResponder

- (id)nextResponder {
  return nil;
}

- (BOOL)canBecomeFirstResponder {
  return NO;
}

- (BOOL)becomeFirstResponder {
  extern id fw_first_responder;
  if (![self canBecomeFirstResponder]) {
    return NO;
  }
  fw_first_responder = self;
  return YES;
}

- (BOOL)resignFirstResponder {
  extern id fw_first_responder;
  if (fw_first_responder == self) {
    fw_first_responder = nil;
  }
  return YES;
}

- (BOOL)isFirstResponder {
  extern id fw_first_responder;
  return fw_first_responder == self;
}

- (void)touchesBegan:(id)t withEvent:(id)e {
  (void)t;
  (void)e;
}

- (void)touchesMoved:(id)t withEvent:(id)e {
  (void)t;
  (void)e;
}

- (void)touchesEnded:(id)t withEvent:(id)e {
  (void)t;
  (void)e;
}

- (void)touchesCancelled:(id)t withEvent:(id)e {
  (void)t;
  (void)e;
}

@end

id fw_first_responder;

@implementation UIView

+ (Class)layerClass {
  return objc_lookUpClass("CALayer");
}

- (id)init {
  return [self initWithFrame:fw_rect(0, 0, 0, 0)];
}

- (id)initWithFrame:(CGRect)f {
  _layer = [[[[self class] layerClass] alloc] init];
  _layer->_delegate = self;
  _subviews = [[NSMutableArray alloc] init];
  _userInteraction = YES;
  _alpha = 1;
  _transform.a = _transform.d = 1;
  [self setFrame:f];
  return self;
}

- (id)initWithCoder:(id)c {
  (void)c;
  return [self initWithFrame:fw_rect(0, 0, 0, 0)];
}

- (void)dealloc {
  for (UIView *v in _subviews) {
    v->_superview = nil;
  }
  [_subviews release];
  _layer->_delegate = nil;
  [_layer release];
  [_bg release];
  [_gestures release];
  [super dealloc];
}

- (id)layer {
  return _layer;
}

- (CGRect)frame {
  return [_layer frame];
}

- (void)setFrame:(CGRect)f {
  CGSize old = _layer->_bounds.size;
  [_layer setFrame:f];
  _layer->_bounds.origin.x = _layer->_bounds.origin.y = 0;
  if (old.width != f.size.width || old.height != f.size.height) {
    [self resizeSubviewsFrom:old];
    [self setNeedsLayout];
  }
}

// UIKit's autoresizing: a subview's flexible margins and size (autoresizingMask) share the change in its
// superview's size in proportion to their current lengths (equally when those are all 0)
static void autoresize(CGFloat *o, CGFloat *l, CGFloat sup, CGFloat d, NSUInteger m, NSUInteger fo,
                       NSUInteger fl, NSUInteger fe) {
  CGFloat end = sup - *o - *l, w[3] = {(m & fo) ? *o : 0, (m & fl) ? *l : 0, (m & fe) ? end : 0};
  int n = !!(m & fo) + !!(m & fl) + !!(m & fe);
  if (!n) {
    return;
  }
  CGFloat t = w[0] + w[1] + w[2];
  CGFloat a = (m & fo) ? d * (t > 0 ? w[0] / t : 1.0f / n) : 0,
          b = (m & fl) ? d * (t > 0 ? w[1] / t : 1.0f / n) : 0;
  *o += a;
  *l += b;
  if (*l < 0) {
    *l = 0;
  }
}

- (void)resizeSubviewsFrom:(CGSize)old {
  CGSize nw = _layer->_bounds.size;
  NSUInteger n = [_subviews count];
  for (NSUInteger i = 0; i < n; i++) {
    UIView *v = [_subviews objectAtIndex:i];
    NSUInteger m = v->_autoresize;
    if (!m) {
      continue;
    }
    CGRect f = [v frame];
    autoresize(&f.origin.x, &f.size.width, old.width, nw.width - old.width, m, 1, 2, 4);
    autoresize(&f.origin.y, &f.size.height, old.height, nw.height - old.height, m, 8, 16, 32);
    [v setFrame:f];
  }
}

- (CGRect)bounds {
  return _layer->_bounds;
}

- (void)setBounds:(CGRect)b {
  CGSize old = _layer->_bounds.size;
  [_layer setBounds:b];
  if (old.width != b.size.width || old.height != b.size.height) {
    [self resizeSubviewsFrom:old];
    [self setNeedsLayout];
  }
}

- (CGPoint)center {
  return _layer->_position;
}

- (void)setCenter:(CGPoint)c {
  _layer->_position = c;
}

- (id)subviews {
  return [[_subviews copy] autorelease];
}

- (id)superview {
  return _superview;
}

- (id)window {
  UIView *v = self;
  while (v->_superview) {
    v = v->_superview;
  }
  return [v isKindOfClass:objc_lookUpClass("UIWindow")] ? v : nil;
}

- (id)nextResponder {
  return _controller ? _controller : _superview;
}

- (void)insertSubview:(UIView *)v atIndex:(NSInteger)i {
  if (!v) {
    return;
  }
  [v retain];
  [v removeFromSuperview];
  if (i > (NSInteger)[_subviews count]) {
    i = [_subviews count];
  }
  [_subviews insertObject:v atIndex:i];
  v->_superview = self;
  [_layer addSublayer:v->_layer];
  [v release];
  if ([v respondsToSelector:@selector(didMoveToSuperview)]) {
    [v didMoveToSuperview];
  }
  if ([v respondsToSelector:@selector(didMoveToWindow)]) {
    [v didMoveToWindow];
  }
}

- (void)addSubview:(UIView *)v {
  [self insertSubview:v atIndex:[_subviews count]];
}

- (void)bringSubviewToFront:(UIView *)v {
  [v retain];
  [_subviews removeObjectIdenticalTo:v];
  [_subviews addObject:v];
  [v release];
}

- (void)sendSubviewToBack:(UIView *)v {
  [v retain];
  [_subviews removeObjectIdenticalTo:v];
  [_subviews insertObject:v atIndex:0];
  [v release];
}

- (void)removeFromSuperview {
  UIView *s = _superview;
  if (!s) {
    return;
  }
  [self retain];
  _superview = nil;
  [s->_subviews removeObjectIdenticalTo:self];
  [_layer removeFromSuperlayer];
  if ([self respondsToSelector:@selector(didMoveToWindow)]) {
    [self didMoveToWindow];
  }
  [self autorelease];
}

- (void)didMoveToSuperview {
}

- (void)didMoveToWindow {
}

- (void)willMoveToSuperview:(id)v {
  (void)v;
}

- (void)setNeedsDisplay {
  [_layer setNeedsDisplay];
}

- (void)setNeedsLayout {
  [self layoutSubviews];
}

- (void)layoutIfNeeded {
}

- (void)layoutSubviews {
}

- (BOOL)isHidden {
  return _hidden;
}

- (void)setHidden:(BOOL)h {
  _hidden = h;
  _layer->_hidden = h;
}

- (NSInteger)tag {
  return _tag;
}

- (void)setTag:(NSInteger)t {
  _tag = t;
}

- (id)viewWithTag:(NSInteger)t {
  if (_tag == t) {
    return self;
  }
  for (UIView *v in _subviews) {
    id r = [v viewWithTag:t];
    if (r) {
      return r;
    }
  }
  return nil;
}

- (NSUInteger)autoresizingMask {
  return _autoresize;
}

- (void)setAutoresizingMask:(NSUInteger)m {
  _autoresize = m;
}

- (void)setAutoresizesSubviews:(BOOL)b {
  (void)b;
}

- (CGFloat)contentScaleFactor {
  return _layer->_scale;
}

- (void)setContentScaleFactor:(CGFloat)s {
  _layer->_scale = s;
}

- (BOOL)isUserInteractionEnabled {
  return _userInteraction;
}

- (void)setUserInteractionEnabled:(BOOL)b {
  _userInteraction = b;
}

- (BOOL)isMultipleTouchEnabled {
  return _multiTouch;
}

- (void)setMultipleTouchEnabled:(BOOL)b {
  _multiTouch = b;
}

- (void)setExclusiveTouch:(BOOL)b {
  (void)b;
}

- (CGAffineTransform)transform {
  return _transform;
}

- (void)setTransform:(CGAffineTransform)t {
  _transform = t;
}

- (id)backgroundColor {
  return _bg;
}

- (void)setBackgroundColor:(id)c {
  [c retain];
  [_bg release];
  _bg = c;
}

- (BOOL)isOpaque {
  return _opaqueV;
}

- (void)setOpaque:(BOOL)o {
  _opaqueV = o;
  _layer->_opaque = o;
}

- (BOOL)clipsToBounds {
  return _clips;
}

- (void)setClipsToBounds:(BOOL)c {
  _clips = c;
}

- (CGFloat)alpha {
  return _alpha;
}

- (void)setAlpha:(CGFloat)a {
  _alpha = a;
}

- (void)setContentMode:(NSInteger)m {
  (void)m;
}

- (id)gestureRecognizers {
  return _gestures;
}

- (void)addGestureRecognizer:(id)g {
  if (!_gestures) {
    _gestures = [[NSMutableArray alloc] init];
  }
  [_gestures addObject:g];
}

- (void)removeGestureRecognizer:(id)g {
  [_gestures removeObjectIdenticalTo:g];
}

- (BOOL)endEditing:(BOOL)f {
  (void)f;
  extern id fw_first_responder;
  [fw_first_responder resignFirstResponder];
  return YES;
}

- (CGPoint)toWindow:(CGPoint)p {
  for (UIView *v = self; v; v = v->_superview) {
    CGRect f = [v frame];
    if (!v->_superview) {
      break;
    }
    p.x += f.origin.x - v->_layer->_bounds.origin.x;
    p.y += f.origin.y - v->_layer->_bounds.origin.y;
  }
  return p;
}

- (CGPoint)convertPoint:(CGPoint)p toView:(UIView *)v {
  CGPoint w = [self toWindow:p];
  if (!v) {
    return w;
  }
  CGPoint o = [v toWindow:(CGPoint){0, 0}];
  w.x -= o.x;
  w.y -= o.y;
  return w;
}

- (CGPoint)convertPoint:(CGPoint)p fromView:(UIView *)v {
  CGPoint w = v ? [v toWindow:p] : p;
  CGPoint o = [self toWindow:(CGPoint){0, 0}];
  w.x -= o.x;
  w.y -= o.y;
  return w;
}

- (CGRect)convertRect:(CGRect)r toView:(UIView *)v {
  r.origin = [self convertPoint:r.origin toView:v];
  return r;
}

- (CGRect)convertRect:(CGRect)r fromView:(UIView *)v {
  r.origin = [self convertPoint:r.origin fromView:v];
  return r;
}

- (BOOL)pointInside:(CGPoint)p withEvent:(id)e {
  (void)e;
  CGRect b = [self bounds];
  return p.x >= b.origin.x && p.y >= b.origin.y && p.x < b.origin.x + b.size.width &&
         p.y < b.origin.y + b.size.height;
}

- (id)hitTest:(CGPoint)p withEvent:(id)e {
  if (_hidden || !_userInteraction || _alpha < 0.01f || ![self pointInside:p withEvent:e]) {
    return nil;
  }
  for (NSInteger i = (NSInteger)[_subviews count] - 1; i >= 0; i--) {
    UIView *v = [_subviews objectAtIndex:i];
    CGPoint q = [v convertPoint:p fromView:self];
    id h = [v hitTest:q withEvent:e];
    if (h) {
      return h;
    }
  }
  return self;
}

- (BOOL)drawViewHierarchyInRect:(CGRect)r afterScreenUpdates:(BOOL)u {
  (void)r;
  (void)u;
  return NO;
}

- (void)sizeToFit {
}

@end

@implementation UIWindow

- (id)initWithFrame:(CGRect)f {
  self = [super initWithFrame:f];
  return self;
}

- (void)dealloc {
  [_root release];
  [super dealloc];
}

- (id)rootViewController {
  return _root;
}

- (void)setRootViewController:(UIViewController *)vc {
  if (vc == _root) {
    return;
  }
  [((UIViewController *)_root)->_view removeFromSuperview];
  [vc retain];
  [_root release];
  _root = vc;
  if (vc) {
    UIView *v = [vc view];
    [v setFrame:[self bounds]];
    [self addSubview:v];
  }
}

- (void)makeKeyAndVisible {
  ((UIApplication *)fw_app)->_keyWindow = self;
  [self setHidden:NO];
  if (![((UIApplication *)fw_app)->_windows containsObject:self]) {
    [((UIApplication *)fw_app)->_windows addObject:self];
  }
}

- (void)makeKeyWindow {
  [self makeKeyAndVisible];
}

- (BOOL)isKeyWindow {
  return ((UIApplication *)fw_app)->_keyWindow == self;
}

- (id)fw_screen_update {
  return [objc_lookUpClass("UIScreen") mainScreen];
}

- (id)window {
  return self;
}

- (id)nextResponder {
  return fw_app;
}

- (void)setWindowLevel:(CGFloat)l {
  (void)l;
}

@end
