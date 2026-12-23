// UIKit for the browser: the app object and its lifecycle, views/windows/view controllers as a layout tree,
// screen and device facts from the host page, CALayer / CADisplayLink (requestAnimationFrame) and
// UIApplicationMain.
#include "fw.h"

typedef struct {
  CGFloat r, g, b, a;
} rgba;

// CSS width, height, devicePixelRatio of the player's element
void host_screen(float *wh_scale);
void host_fullscreen(int on);
void host_set_status(const char *what, int v);  // status bar / idle timer hints (no-ops in a page)
int host_open_url(const char *url);

@interface CALayer : NSObject {
@public
  CGRect _bounds;
  CGPoint _position, _anchor;
  CGFloat _scale;
  BOOL _opaque, _hidden;
  id _delegate, _sublayers, _superlayer, _props;
  CGAffineTransform _xform;
}
@end
@interface UIResponder : NSObject
@end
@interface UIView : UIResponder {
@public
  CALayer *_layer;
  id _subviews;
  UIView *_superview;
  id _bg;
  NSInteger _tag;
  NSUInteger _autoresize;
  BOOL _hidden, _userInteraction, _multiTouch, _opaqueV, _clips;
  CGAffineTransform _transform;
  id _gestures;
  CGFloat _alpha;
  id _controller;  // the view controller whose view this is (the next responder)
}
- (id)initWithFrame:(CGRect)f;
- (CGRect)frame;
- (CGRect)bounds;
- (void)setFrame:(CGRect)f;
- (id)window;
- (void)layoutSubviews;
- (void)resizeSubviewsFrom:(CGSize)old;
@end
@interface UIWindow : UIView {
@public
  id _root;
}
@end
@interface UIViewController : UIResponder {
@public
  UIView *_view;
  id _presented, _presenting, _nibName;
}
- (id)view;
- (void)loadView;
- (void)viewDidLoad;
@end
@interface UIApplication : UIResponder {
@public
  id _delegate, _windows, _keyWindow;
  BOOL _idle, _sbHidden;
  NSInteger _sbOrient, _badge;
}
@end

static CGRect R(CGFloat x, CGFloat y, CGFloat w, CGFloat h) {
  CGRect r = {{x, y}, {w, h}};
  return r;
}

static float scr[3];

static void screen(void) {
  host_screen(scr);
  if (scr[0] <= 0) {
    scr[0] = 1024;
    scr[1] = 768;
  }
  if (scr[2] <= 0) {
    scr[2] = 1;
  }
}

// ---- CALayer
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
  return R(_position.x - _bounds.size.width * _anchor.x, _position.y - _bounds.size.height * _anchor.y,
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

// ---- CADisplayLink: fired from the host's requestAnimationFrame through fw_display_tick()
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

// ---- UIColor
@interface UIColor : NSObject {
@public
  rgba _c;
}
@end
@implementation UIColor

+ (id)colorWithRed:(CGFloat)r green:(CGFloat)g blue:(CGFloat)b alpha:(CGFloat)a {
  UIColor *c = [[self alloc] init];
  c->_c = (rgba){r, g, b, a};
  return [c autorelease];
}

+ (id)colorWithWhite:(CGFloat)w alpha:(CGFloat)a {
  return [self colorWithRed:w green:w blue:w alpha:a];
}

+ (id)blackColor {
  return [self colorWithWhite:0 alpha:1];
}

+ (id)whiteColor {
  return [self colorWithWhite:1 alpha:1];
}

+ (id)grayColor {
  return [self colorWithWhite:0.5f alpha:1];
}

+ (id)clearColor {
  return [self colorWithWhite:0 alpha:0];
}

- (void *)CGColor {
  return &_c;
}

- (BOOL)getRed:(CGFloat *)r green:(CGFloat *)g blue:(CGFloat *)b alpha:(CGFloat *)a {
  if (r) {
    *r = _c.r;
  }
  if (g) {
    *g = _c.g;
  }
  if (b) {
    *b = _c.b;
  }
  if (a) {
    *a = _c.a;
  }
  return YES;
}

@end

// ---- UIResponder / UIView / UIWindow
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
  return [self initWithFrame:R(0, 0, 0, 0)];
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
  return [self initWithFrame:R(0, 0, 0, 0)];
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
  extern id fw_app;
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
  extern id fw_app;
  return ((UIApplication *)fw_app)->_keyWindow == self;
}

- (id)screen {
  return [objc_lookUpClass("UIScreen") mainScreen];
}

- (id)window {
  return self;
}

- (id)nextResponder {
  extern id fw_app;
  return fw_app;
}

- (void)setWindowLevel:(CGFloat)l {
  (void)l;
}

@end

// ---- UIViewController
@implementation UIViewController

- (id)init {
  return [self initWithNibName:nil bundle:nil];
}

- (id)initWithNibName:(id)n bundle:(id)b {
  (void)b;
  _nibName = [n copy];
  return self;
}

- (id)initWithCoder:(id)c {
  (void)c;
  return [self init];
}

- (void)dealloc {
  if (_view) {
    _view->_controller = nil;
  }
  [_view release];
  [_nibName release];
  [_presented release];
  [super dealloc];
}

- (void)loadView {
  screen();
  _view = [[UIView alloc] initWithFrame:R(0, 0, scr[0], scr[1])];
}

- (id)view {
  if (!_view) {
    [self loadView];
    if (_view) {
      _view->_controller = self;
    }
    [self viewDidLoad];
  }
  return _view;
}

- (void)setView:(UIView *)v {
  [v retain];
  if (_view) {
    _view->_controller = nil;
  }
  [_view release];
  _view = v;
  if (v) {
    v->_controller = self;
  }
}

- (BOOL)isViewLoaded {
  return _view != nil;
}

- (void)viewDidLoad {
}

- (void)viewWillAppear:(BOOL)a {
  (void)a;
}

- (void)viewDidAppear:(BOOL)a {
  (void)a;
}

- (void)viewWillDisappear:(BOOL)a {
  (void)a;
}

- (void)viewDidDisappear:(BOOL)a {
  (void)a;
}

- (void)viewWillLayoutSubviews {
}

- (void)viewDidLayoutSubviews {
}

- (id)nextResponder {
  return [_view superview];
}

- (id)presentedViewController {
  return _presented;
}

- (id)presentingViewController {
  return _presenting;
}

- (void)presentViewController:(UIViewController *)vc animated:(BOOL)a completion:(void (^)(void))done {
  (void)a;
  [vc retain];
  [_presented release];
  _presented = vc;
  vc->_presenting = self;
  UIView *w = [[self view] window];
  if (w) {
    [[vc view] setFrame:[w bounds]];
    [w addSubview:[vc view]];
  }
  if (done) {
    done();
  }
}

- (void)dismissViewControllerAnimated:(BOOL)a completion:(void (^)(void))done {
  (void)a;
  UIViewController *vc = _presented ? _presented : self;
  [vc->_view removeFromSuperview];
  if (vc->_presenting) {
    UIViewController *p = vc->_presenting;
    vc->_presenting = nil;
    if (p->_presented == vc) {
      p->_presented = nil;
      [vc release];
    }
  }
  if (done) {
    done();
  }
}

- (NSUInteger)supportedInterfaceOrientations {
  return 30;
}

- (BOOL)shouldAutorotate {
  return YES;
}

- (BOOL)prefersStatusBarHidden {
  return YES;
}

- (void)setNeedsStatusBarAppearanceUpdate {
}

- (void)setNeedsUpdateOfScreenEdgesDeferringSystemGestures {
}

- (void)setEdgesForExtendedLayout:(NSUInteger)e {
  (void)e;
}

- (void)setModalPresentationStyle:(NSInteger)s {
  (void)s;
}

- (id)storyboard {
  return nil;
}

- (id)title {
  return nil;
}

- (void)setTitle:(id)t {
  (void)t;
}

+ (void)attemptRotationToDeviceOrientation {
}

@end

// ---- UIScreen / UIDevice
@interface UIScreen : NSObject
@end
@implementation UIScreen

+ (id)mainScreen {
  static id s;
  if (!s) {
    s = [[self alloc] init];
  }
  return s;
}

+ (id)screens {
  return [NSArray arrayWithObjects:[self mainScreen], nil];
}

- (CGRect)bounds {
  screen();
  return R(0, 0, scr[0], scr[1]);
}

- (CGRect)nativeBounds {
  screen();
  return R(0, 0, scr[0] * scr[2], scr[1] * scr[2]);
}

- (CGRect)applicationFrame {
  return [self bounds];
}

- (CGFloat)scale {
  screen();
  return scr[2];
}

- (CGFloat)nativeScale {
  return [self scale];
}

- (NSInteger)maximumFramesPerSecond {
  return 60;
}

- (id)currentMode {
  return nil;
}

- (CGFloat)brightness {
  return 1;
}

@end

@interface UIDevice : NSObject {
@public
  NSInteger _orient;
  BOOL _gen;
}
@end
@implementation UIDevice

+ (id)currentDevice {
  static id d;
  if (!d) {
    d = [[self alloc] init];
  }
  return d;
}

- (id)systemVersion {
  return @"12.0";
}

- (id)systemName {
  return @"iOS";
}

- (id)model {
  return @"iPad";
}

- (id)localizedModel {
  return @"iPad";
}

- (id)name {
  return @"Browser";
}

// pad: AIR picks desktop-like defaults
- (NSInteger)userInterfaceIdiom {
  return 1;
}

// landscape
- (NSInteger)orientation {
  return _orient ? _orient : 3;
}

- (void)beginGeneratingDeviceOrientationNotifications {
  _gen = YES;
}

- (void)endGeneratingDeviceOrientationNotifications {
  _gen = NO;
}

- (BOOL)isGeneratingDeviceOrientationNotifications {
  return _gen;
}

- (BOOL)isMultitaskingSupported {
  return YES;
}

- (BOOL)isBatteryMonitoringEnabled {
  return NO;
}

- (void)setBatteryMonitoringEnabled:(BOOL)b {
  (void)b;
}

- (float)batteryLevel {
  return -1;
}

- (NSInteger)batteryState {
  return 0;
}

- (id)identifierForVendor {
  return nil;
}

- (void)setProximityMonitoringEnabled:(BOOL)b {
  (void)b;
}

@end

// ---- UIApplication and UIApplicationMain
id fw_app;
@implementation UIApplication

+ (id)sharedApplication {
  return fw_app;
}

- (id)init {
  fw_app = self;
  _windows = [[NSMutableArray alloc] init];
  return self;
}

- (id)delegate {
  return _delegate;
}

- (void)setDelegate:(id)d {
  _delegate = d;
}

- (id)keyWindow {
  return _keyWindow;
}

- (id)windows {
  return _windows;
}

- (NSInteger)applicationState {
  return 0;
}

// interface landscape right: the device held landscape left (3)
- (NSInteger)statusBarOrientation {
  return _sbOrient ? _sbOrient : 4;
}

- (void)setStatusBarOrientation:(NSInteger)o {
  _sbOrient = o;
}

- (void)setStatusBarOrientation:(NSInteger)o animated:(BOOL)a {
  (void)a;
  _sbOrient = o;
}

- (double)statusBarOrientationAnimationDuration {
  return 0.3;
}

- (CGRect)statusBarFrame {
  return R(0, 0, 0, 0);
}

// AIR's full screen (platform/page/fullscreen.c)
- (BOOL)isStatusBarHidden {
  return _sbHidden;
}

- (void)setStatusBarHidden:(BOOL)h {
  [self setStatusBarHidden:h withAnimation:0];
}

- (void)setStatusBarHidden:(BOOL)h withAnimation:(NSInteger)a {
  (void)a;
  if (_sbHidden != h) {
    _sbHidden = h;
    host_fullscreen(h);
  }
}

- (void)setStatusBarStyle:(NSInteger)s {
  (void)s;
}

- (BOOL)isIdleTimerDisabled {
  return _idle;
}

- (void)setIdleTimerDisabled:(BOOL)d {
  _idle = d;
  host_set_status("idle", d);
}

- (NSInteger)applicationIconBadgeNumber {
  return _badge;
}

- (void)setApplicationIconBadgeNumber:(NSInteger)n {
  _badge = n;
}

- (BOOL)openURL:(id)u {
  return host_open_url(fw_utf8([u absoluteString])) != 0;
}

- (void)openURL:(id)u options:(id)o completionHandler:(void (^)(BOOL))h {
  (void)o;
  BOOL r = [self openURL:u];
  if (h) {
    h(r);
  }
}

- (BOOL)canOpenURL:(id)u {
  (void)u;
  return YES;
}

- (void)registerForRemoteNotifications {
}

- (void)registerForRemoteNotificationTypes:(NSUInteger)t {
  (void)t;
}

- (void)registerUserNotificationSettings:(id)s {
  (void)s;
}

- (void)unregisterForRemoteNotifications {
}

- (NSUInteger)beginBackgroundTaskWithExpirationHandler:(void (^)(void))h {
  (void)h;
  return 1;
}

- (void)endBackgroundTask:(NSUInteger)t {
  (void)t;
}

- (double)backgroundTimeRemaining {
  return 1e9;
}

- (void)beginReceivingRemoteControlEvents {
}

- (void)endReceivingRemoteControlEvents {
}

- (BOOL)isNetworkActivityIndicatorVisible {
  return NO;
}

- (void)setNetworkActivityIndicatorVisible:(BOOL)v {
  (void)v;
}

- (NSUInteger)supportedInterfaceOrientationsForWindow:(id)w {
  (void)w;
  return 30;
}

- (void)sendEvent:(id)e {
  (void)e;
}

@end

// MainWindow.nib, as the SDK ships it: a UIWindow, a CTStandaloneViewController, and the CTAppController
// delegate with outlets _contentWindow and _standaloneViewController.
extern void fw_main_boot(void);
extern int fw_set_ivar_obj(id o, const char *name, id v);

int UIApplicationMain(int argc, char **argv, id principal, id delegateName) {
  (void)argc;
  (void)argv;
  id pool = [[NSAutoreleasePool alloc] init];
  Class pc = principal ? objc_lookUpClass(fw_utf8(principal)) : objc_lookUpClass("UIApplication");
  if (!pc) {
    pc = objc_lookUpClass("UIApplication");
  }
  UIApplication *app = [[pc alloc] init];
  Class dc = delegateName ? objc_lookUpClass(fw_utf8(delegateName)) : objc_lookUpClass("CTAppController");
  id delegate = [[dc alloc] init];
  [app setDelegate:delegate];
  screen();
  UIWindow *win = [[UIWindow alloc] initWithFrame:R(0, 0, scr[0], scr[1])];
  Class vcc = objc_lookUpClass("CTStandaloneViewController");
  id vc = vcc ? [[vcc alloc] initWithNibName:nil bundle:nil] : nil;
  fw_set_ivar_obj(delegate, "_contentWindow", win);
  if (vc) {
    fw_set_ivar_obj(delegate, "_standaloneViewController", vc);
  }
  [pool release];
  pool = [[NSAutoreleasePool alloc] init];
  id opts = [NSDictionary dictionary];
  if ([delegate respondsToSelector:@selector(application:willFinishLaunchingWithOptions:)]) {
    [delegate application:app willFinishLaunchingWithOptions:opts];
  }
  if ([delegate respondsToSelector:@selector(application:didFinishLaunchingWithOptions:)]) {
    [delegate application:app didFinishLaunchingWithOptions:opts];
  } else if ([delegate respondsToSelector:@selector(applicationDidFinishLaunching:)]) {
    [delegate applicationDidFinishLaunching:app];
  }
  if ([delegate respondsToSelector:@selector(applicationDidBecomeActive:)]) {
    [delegate applicationDidBecomeActive:app];
  }
  [pool release];
  return 0;  // the run loop is the host's event loop: main returns, timers and frames keep calling in
}

typedef struct {
  int32_t *offset;
  const char *name, *type;
  uint32_t align_log2, size;
} *Ivar;

Ivar class_getInstanceVariable(Class c, const char *name);

int fw_set_ivar_obj(id o, const char *name, id v) {
  Ivar iv = class_getInstanceVariable(object_getClass(o), name);
  if (!iv) {
    return 0;
  }
  id *slot = (id *)((char *)o + *iv->offset);
  [v retain];
  [*slot release];
  *slot = v;
  return 1;
}

// ---- the player's element changed size (exported; the host updates what host_screen reports first): every
// window takes the new screen bounds and its root view follows, which runs AIR's layout (CTStageView resizes
// its drawable and the stage gets RESIZE), as a rotation or split-screen change does on iOS
void fw_resize(void) {
  extern id fw_app;
  UIApplication *a = fw_app;
  screen();
  if (!a) {
    return;
  }
  CGRect b = R(0, 0, scr[0], scr[1]);
  NSArray *ws = a->_windows;
  NSUInteger n = [ws count];
  for (NSUInteger i = 0; i < n; i++) {
    UIWindow *w = [ws objectAtIndex:i];
    [w setFrame:b];
    UIViewController *vc = [w rootViewController];
    if (vc && vc->_view) {
      [vc->_view setFrame:b];
    }
  }
}
