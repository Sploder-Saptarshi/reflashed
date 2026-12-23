// The rest of UIKit: pasteboard (host clipboard), fonts, images, alerts (host dialogs), labels/image views,
// touches and gesture recognizers, storyboards.
#include "fw.h"

// UTF-8 text the page last saw on the clipboard; -1 none
int host_clipboard_get(char *buf, int n);
void host_clipboard_set(const char *utf8);
// buttons "\n"-separated; index pressed
int host_alert(const char *title, const char *msg, const char *buttons);
float host_text_width(const char *font, float size, const char *utf8);  // CSS font metrics
void host_text_input(int on);
void host_font_metrics(const char *font, float size, float *ascent_descent_line);
@interface UIView : NSObject
- (id)initWithFrame:(CGRect)f;
@end
@interface UIViewController : NSObject
- (id)initWithNibName:(id)n bundle:(id)b;
@end

// ---- UIPasteboard
@interface UIPasteboard : NSObject {
@public
  id _name, _items;
}
@end
@implementation UIPasteboard

+ (id)generalPasteboard {
  static UIPasteboard *p;
  if (!p) {
    p = [[self alloc] init];
    p->_name = @"com.apple.UIKit.pboard.general";
  }
  return p;
}

+ (id)pasteboardWithName:(id)n create:(BOOL)c {
  (void)c;
  UIPasteboard *p = [[[self alloc] init] autorelease];
  p->_name = [n copy];
  return p;
}

+ (id)pasteboardWithUniqueName {
  return [self pasteboardWithName:[[objc_lookUpClass("NSProcessInfo") performSelector:@selector(processInfo)]
                                      performSelector:@selector(globallyUniqueString)]
                           create:YES];
}

+ (void)removePasteboardWithName:(id)n {
  (void)n;
}

- (BOOL)isGeneral {
  return self == [UIPasteboard generalPasteboard];
}

- (id)string {
  if ([self isGeneral]) {
    char *b = malloc(1 << 20);
    int n = host_clipboard_get(b, 1 << 20);
    id r = n >= 0 ? fw_str(b) : nil;
    free(b);
    return r;
  }
  return [_items objectForKey:@"public.utf8-plain-text"];
}

- (void)setString:(id)s {
  if ([self isGeneral]) {
    host_clipboard_set(fw_utf8(s));
  }
  if (!_items) {
    _items = [[NSMutableDictionary alloc] init];
  }
  if (s) {
    [_items setObject:s forKey:@"public.utf8-plain-text"];
  } else {
    [_items removeAllObjects];
  }
}

- (id)valueForPasteboardType:(id)t {
  if ([t isEqual:@"public.utf8-plain-text"] || [t isEqual:@"public.text"] ||
      [t isEqual:@"public.plain-text"]) {
    return [self string];
  }
  return [_items objectForKey:t];
}

- (id)dataForPasteboardType:(id)t {
  id v = [self valueForPasteboardType:t];
  return [v isKindOfClass:objc_lookUpClass("NSString")] ? [v dataUsingEncoding:4] : v;
}

- (void)setValue:(id)v forPasteboardType:(id)t {
  if ([t hasPrefix:@"public.utf8"] || [t isEqual:@"public.text"]) {
    [self setString:v];
  } else {
    if (!_items) {
      _items = [[NSMutableDictionary alloc] init];
    }
    [_items setObject:v forKey:t];
  }
}

- (void)setData:(id)d forPasteboardType:(id)t {
  [self setValue:d forPasteboardType:t];
}

- (BOOL)containsPasteboardTypes:(id)types {
  for (id t in types) {
    if ([self valueForPasteboardType:t]) {
      return YES;
    }
  }
  return NO;
}

- (id)pasteboardTypes {
  return [self string] ? [NSArray arrayWithObjects:@"public.utf8-plain-text", nil] : [NSArray array];
}

- (BOOL)hasStrings {
  return [self string] != nil;
}

- (void)setItems:(id)items {
  (void)items;
  [_items removeAllObjects];
  if ([self isGeneral]) {
    host_clipboard_set("");
  }
}

- (id)name {
  return _name;
}

- (void)setPersistent:(BOOL)p {
  (void)p;
}

@end

// ---- UIFont (metrics from the page's text layout)
@interface UIFont : NSObject {
@public
  id _name;
  CGFloat _size;
}
@end
@implementation UIFont

+ (id)fontWithName:(id)n size:(CGFloat)s {
  UIFont *f = [[[self alloc] init] autorelease];
  f->_name = [n copy];
  f->_size = s;
  return f;
}

+ (id)systemFontOfSize:(CGFloat)s {
  return [self fontWithName:@"Helvetica" size:s];
}

+ (id)boldSystemFontOfSize:(CGFloat)s {
  return [self fontWithName:@"Helvetica-Bold" size:s];
}

+ (id)italicSystemFontOfSize:(CGFloat)s {
  return [self fontWithName:@"Helvetica-Oblique" size:s];
}

+ (id)familyNames {
  return [NSArray
      arrayWithObjects:@"Helvetica", @"Times New Roman", @"Courier", @"Arial", @"Georgia", @"Verdana", nil];
}

+ (id)fontNamesForFamilyName:(id)f {
  return [NSArray arrayWithObjects:f, nil];
}

+ (CGFloat)systemFontSize {
  return 14;
}

- (void)dealloc {
  [_name release];
  [super dealloc];
}

- (id)fontName {
  return _name;
}

- (id)familyName {
  return _name;
}

- (CGFloat)pointSize {
  return _size;
}

- (id)fontWithSize:(CGFloat)s {
  return [UIFont fontWithName:_name size:s];
}

- (CGFloat)ascender {
  float m[3];
  host_font_metrics(fw_utf8(_name), _size, m);
  return m[0];
}

- (CGFloat)descender {
  float m[3];
  host_font_metrics(fw_utf8(_name), _size, m);
  return -m[1];
}

- (CGFloat)lineHeight {
  float m[3];
  host_font_metrics(fw_utf8(_name), _size, m);
  return m[2];
}

- (CGFloat)capHeight {
  return _size * 0.7f;
}

- (CGFloat)xHeight {
  return _size * 0.5f;
}

- (CGFloat)leading {
  return 0;
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [self retain];
}

@end
@implementation NSString (UIKitSizing)

- (CGSize)sizeWithFont:(UIFont *)f {
  CGSize s = {host_text_width(fw_utf8(f->_name), f->_size, [self UTF8String]), [f lineHeight]};
  return s;
}

- (CGSize)sizeWithFont:(UIFont *)f constrainedToSize:(CGSize)max lineBreakMode:(NSInteger)m {
  (void)m;
  CGSize one = [self sizeWithFont:f];
  if (max.width <= 0 || one.width <= max.width) {
    return one;
  }
  int lines = (int)(one.width / max.width) + 1;
  CGSize r = {max.width, lines * one.height};
  if (max.height > 0 && r.height > max.height) {
    r.height = max.height;
  }
  return r;
}

- (CGSize)sizeWithAttributes:(id)a {
  id f = [a objectForKey:@"NSFont"];
  return [self sizeWithFont:f ? f : [UIFont systemFontOfSize:12]];
}

@end

// ---- UIImage (pixel data kept as RGBA; decoding goes through CGImage in CoreGraphics.m)
@interface UIImage : NSObject {
@public
  void *_cg;
  CGFloat _scale;
  NSInteger _orient;
}
@end
@implementation UIImage

+ (id)imageNamed:(id)n {
  id bundle = [objc_lookUpClass("NSBundle") performSelector:@selector(mainBundle)];
  id path = [bundle pathForResource:n ofType:[[n pathExtension] length] ? nil : @"png"];
  return path ? [self imageWithContentsOfFile:path] : nil;
}

+ (id)imageWithContentsOfFile:(id)p {
  return [[[self alloc] initWithContentsOfFile:p] autorelease];
}

+ (id)imageWithData:(id)d {
  return [[[self alloc] initWithData:d] autorelease];
}

+ (id)imageWithCGImage:(void *)cg {
  return [[[self alloc] initWithCGImage:cg] autorelease];
}

+ (id)imageWithCGImage:(void *)cg scale:(CGFloat)s orientation:(NSInteger)o {
  UIImage *i = [self imageWithCGImage:cg];
  i->_scale = s;
  i->_orient = o;
  return i;
}

- (id)initWithData:(id)d {
  extern void *fw_cgimage_decode(const void *, unsigned);
  _cg = fw_cgimage_decode([d bytes], [d length]);
  _scale = 1;
  if (!_cg) {
    [self release];
    return nil;
  }
  return self;
}

- (id)initWithContentsOfFile:(id)p {
  id d = [NSData dataWithContentsOfFile:p];
  return d ? [self initWithData:d] : ([self release], nil);
}

- (id)initWithCGImage:(void *)cg {
  extern void *CGImageRetain(void *);
  _cg = CGImageRetain(cg);
  _scale = 1;
  return self;
}

- (void)dealloc {
  extern void CGImageRelease(void *);
  CGImageRelease(_cg);
  [super dealloc];
}

- (void *)CGImage {
  return _cg;
}

- (CGSize)size {
  extern size_t CGImageGetWidth(void *), CGImageGetHeight(void *);
  CGSize s = {_cg ? CGImageGetWidth(_cg) / _scale : 0, _cg ? CGImageGetHeight(_cg) / _scale : 0};
  return s;
}

- (CGFloat)scale {
  return _scale;
}

- (NSInteger)imageOrientation {
  return _orient;
}

@end

id UIImagePNGRepresentation(UIImage *i) {
  extern id fw_cgimage_png(void *);
  return i ? fw_cgimage_png(i->_cg) : nil;
}

id UIImageJPEGRepresentation(UIImage *i, CGFloat q) {
  (void)q;
  return UIImagePNGRepresentation(i);
}

// ---- alerts: the page's own dialog, answered synchronously
@interface UIAlertView : UIView {
@public
  id _title, _msg, _buttons, _delegate, _fields;
  NSInteger _cancel, _style;
}
@end
@implementation UIAlertView

- (id)initWithTitle:(id)t
              message:(id)m
             delegate:(id)d
    cancelButtonTitle:(id)c
    otherButtonTitles:(id)first, ... {
  self = [super initWithFrame:(CGRect){{0, 0}, {0, 0}}];
  _title = [t copy];
  _msg = [m copy];
  _delegate = d;
  _buttons = [[NSMutableArray alloc] init];
  _cancel = -1;
  if (c) {
    _cancel = 0;
    [_buttons addObject:c];
  }
  va_list ap;
  va_start(ap, first);
  for (id b = first; b; b = va_arg(ap, id)) {
    [_buttons addObject:b];
  }
  va_end(ap);
  return self;
}

- (void)dealloc {
  [_title release];
  [_msg release];
  [_buttons release];
  [_fields release];
  [super dealloc];
}

- (NSInteger)addButtonWithTitle:(id)t {
  [_buttons addObject:t];
  return [_buttons count] - 1;
}

- (NSInteger)cancelButtonIndex {
  return _cancel;
}

- (void)setCancelButtonIndex:(NSInteger)i {
  _cancel = i;
}

- (NSInteger)numberOfButtons {
  return [_buttons count];
}

- (void)setAlertViewStyle:(NSInteger)s {
  _style = s;
}

- (void)setMessage:(id)m {
  [m retain];
  [_msg release];
  _msg = m;
}

- (id)textFieldAtIndex:(NSInteger)i {
  (void)i;
  return nil;
}

- (void)show {
  int i = host_alert(fw_utf8(_title), fw_utf8(_msg), fw_utf8([_buttons componentsJoinedByString:@"\n"]));
  [self retain];
  if ([_delegate respondsToSelector:@selector(alertView:clickedButtonAtIndex:)]) {
    [_delegate alertView:self clickedButtonAtIndex:i];
  }
  if ([_delegate respondsToSelector:@selector(alertView:didDismissWithButtonIndex:)]) {
    [_delegate alertView:self didDismissWithButtonIndex:i];
  }
  [self release];
}

- (void)dismissWithClickedButtonIndex:(NSInteger)i animated:(BOOL)a {
  (void)i;
  (void)a;
}

@end
@interface UIAlertAction : NSObject {
@public
  id _title;
  NSInteger _style;
  void *_handler;
}
@end
@implementation UIAlertAction

+ (id)actionWithTitle:(id)t style:(NSInteger)s handler:(void (^)(id))h {
  UIAlertAction *a = [[[self alloc] init] autorelease];
  a->_title = [t copy];
  a->_style = s;
  a->_handler = h ? _Block_copy(h) : 0;
  return a;
}

- (void)dealloc {
  [_title release];
  if (_handler) {
    _Block_release(_handler);
  }
  [super dealloc];
}

- (id)title {
  return _title;
}

@end
@interface UIAlertController : UIViewController {
@public
  id _title, _msg, _actions;
  NSInteger _style;
}
@end
@implementation UIAlertController

+ (id)alertControllerWithTitle:(id)t message:(id)m preferredStyle:(NSInteger)s {
  UIAlertController *c = [[[self alloc] initWithNibName:nil bundle:nil] autorelease];
  c->_title = [t copy];
  c->_msg = [m copy];
  c->_style = s;
  c->_actions = [[NSMutableArray alloc] init];
  return c;
}

- (void)dealloc {
  [_title release];
  [_msg release];
  [_actions release];
  [super dealloc];
}

- (void)addAction:(id)a {
  [_actions addObject:a];
}

- (id)actions {
  return _actions;
}

- (void)addTextFieldWithConfigurationHandler:(void (^)(id))h {
  (void)h;
}

- (id)textFields {
  return [NSArray array];
}

- (void)fw_present {
  id names = [NSMutableArray array];
  for (UIAlertAction *a in _actions) {
    [names addObject:a->_title ? a->_title : @""];
  }
  int i = host_alert(fw_utf8(_title), fw_utf8(_msg), fw_utf8([names componentsJoinedByString:@"\n"]));
  if (i >= 0 && i < (int)[_actions count]) {
    UIAlertAction *a = [_actions objectAtIndex:i];
    if (a->_handler) {
      ((void (^)(id))a->_handler)(a);
    }
  }
}

@end

// ---- touches and gesture recognizers (CTStageView builds its own from these)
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

// ---- simple views AIR puts on screen (launch image, labels)
@interface UIImageView : UIView {
@public
  id _image;
}
@end
@implementation UIImageView

- (id)initWithImage:(id)i {
  self = [super initWithFrame:(CGRect){{0, 0}, {0, 0}}];
  _image = [i retain];
  return self;
}

- (void)dealloc {
  [_image release];
  [super dealloc];
}

- (id)image {
  return _image;
}

- (void)setImage:(id)i {
  [i retain];
  [_image release];
  _image = i;
}

@end
@interface UILabel : UIView {
@public
  id _text, _font, _color;
  NSInteger _lines, _align;
}
@end
@implementation UILabel

- (void)dealloc {
  [_text release];
  [_font release];
  [_color release];
  [super dealloc];
}

- (id)text {
  return _text;
}

- (void)setText:(id)t {
  [_text release];
  _text = [t copy];
}

- (id)font {
  return _font;
}

- (void)setFont:(id)f {
  [f retain];
  [_font release];
  _font = f;
}

- (void)setTextColor:(id)c {
  [c retain];
  [_color release];
  _color = c;
}

- (void)setNumberOfLines:(NSInteger)n {
  _lines = n;
}

- (void)setTextAlignment:(NSInteger)a {
  _align = a;
}

- (void)setAdjustsFontSizeToFitWidth:(BOOL)b {
  (void)b;
}

- (void)setLineBreakMode:(NSInteger)m {
  (void)m;
}

@end

@interface UIStoryboard : NSObject {
@public
  id _name;
}
@end
@implementation UIStoryboard

+ (id)storyboardWithName:(id)n bundle:(id)b {
  (void)b;
  UIStoryboard *s = [[[self alloc] init] autorelease];
  s->_name = [n copy];
  return s;
}

- (id)instantiateInitialViewController {
  return [[[UIViewController alloc] initWithNibName:nil bundle:nil] autorelease];
}

- (id)instantiateViewControllerWithIdentifier:(id)i {
  (void)i;
  return [self instantiateInitialViewController];
}

@end

@interface UIScrollView : UIView {
@public
  CGPoint _off;
  CGSize _content;
}
@end
@implementation UIScrollView

- (CGPoint)contentOffset {
  return _off;
}

- (void)setContentOffset:(CGPoint)p {
  _off = p;
}

- (void)setContentOffset:(CGPoint)p animated:(BOOL)a {
  (void)a;
  _off = p;
}

- (CGSize)contentSize {
  return _content;
}

- (void)setContentSize:(CGSize)s {
  _content = s;
}

- (void)setScrollEnabled:(BOOL)b {
  (void)b;
}

- (void)setContentInset:(UIEdgeInsets)i {
  (void)i;
}

- (void)setContentInsetAdjustmentBehavior:(NSInteger)b {
  (void)b;
}

- (void)setBounces:(BOOL)b {
  (void)b;
}

- (void)setShowsHorizontalScrollIndicator:(BOOL)b {
  (void)b;
}

- (void)setShowsVerticalScrollIndicator:(BOOL)b {
  (void)b;
}

- (void)setDelegate:(id)d {
  (void)d;
}

@end

// ---- UIView animation blocks: views here change at once, so the changes apply immediately and the
// completion (block or delegate selector) runs on the next turn of the run loop, as it would once an
// animation ended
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

// ---- UITextField / UITextView: AIR's TextEditController (CTTextEditController) puts one over a Flash input
// text field when it gets focus, for the iOS soft keyboard. In the browser the keys go to the Flash text
// field itself (reflashed_key, CTPlayer::PostKeyboardEvent, as on the desktop player), so these keep their
// settings and stay out of sight.
@interface UITextField : UIView {
@public
  id _text, _delegate, _font, _color;
  NSRange _sel;
}
@end
@implementation UITextField

- (void)dealloc {
  [_text release];
  [_font release];
  [_color release];
  [super dealloc];
}

- (BOOL)canBecomeFirstResponder {
  return YES;
}

// a Flash text field takes text: the page needs an editable element of its own for input methods and phone
// keyboards (src/player/input/input-method.ts)
- (BOOL)becomeFirstResponder {
  host_text_input(1);
  return [super becomeFirstResponder];
}

- (BOOL)resignFirstResponder {
  extern id fw_first_responder;
  if (fw_first_responder == self) {
    host_text_input(0);
  }
  return [super resignFirstResponder];
}

- (id)text {
  return _text ? _text : @"";
}

- (void)setText:(id)t {
  [t retain];
  [_text release];
  _text = t;
  _sel.location = [t length];
  _sel.length = 0;
}

- (id)delegate {
  return _delegate;
}

- (void)setDelegate:(id)d {
  _delegate = d;
}

- (id)font {
  return _font;
}

- (void)setFont:(id)f {
  [f retain];
  [_font release];
  _font = f;
}

- (id)textColor {
  return _color;
}

- (void)setTextColor:(id)c {
  [c retain];
  [_color release];
  _color = c;
}

- (NSRange)selectedRange {
  return _sel;
}

- (void)setSelectedRange:(NSRange)r {
  _sel = r;
}

- (void)selectAll:(id)s {
  (void)s;
  _sel.location = 0;
  _sel.length = [_text length];
}

- (void)setTextAlignment:(NSInteger)a {
  (void)a;
}

- (void)setBorderStyle:(NSInteger)a {
  (void)a;
}

- (void)setClearButtonMode:(NSInteger)a {
  (void)a;
}

- (void)setAutocapitalizationType:(NSInteger)a {
  (void)a;
}

- (void)setAutocorrectionType:(NSInteger)a {
  (void)a;
}

- (void)setKeyboardType:(NSInteger)a {
  (void)a;
}

- (void)setKeyboardAppearance:(NSInteger)a {
  (void)a;
}

- (void)setReturnKeyType:(NSInteger)a {
  (void)a;
}

- (void)setSecureTextEntry:(BOOL)a {
  (void)a;
}

- (void)setScrollEnabled:(BOOL)a {
  (void)a;
}

- (void)addTarget:(id)t action:(SEL)a forControlEvents:(NSUInteger)e {
  (void)t;
  (void)a;
  (void)e;
}

- (void)scrollRangeToVisible:(NSRange)r {
  (void)r;
}

- (UIEdgeInsets)contentInset {
  UIEdgeInsets z = {0, 0, 0, 0};
  return z;
}

- (void)setContentInset:(UIEdgeInsets)i {
  (void)i;
}

- (CGPoint)contentOffset {
  CGPoint z = {0, 0};
  return z;
}

- (void)setContentOffset:(CGPoint)p animated:(BOOL)a {
  (void)p;
  (void)a;
}

- (CGSize)contentSize {
  return [self bounds].size;
}

@end
@interface UITextView : UITextField
@end
@implementation UITextView
@end
