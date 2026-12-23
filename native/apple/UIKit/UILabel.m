// The simple views that AIR puts on screen (launch image, labels)
#include "UIKit.h"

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
