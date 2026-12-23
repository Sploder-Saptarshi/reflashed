// UITextField / UITextView: AIR's TextEditController (CTTextEditController) puts one over a Flash input text
// field when it gets focus, for the iOS soft keyboard. In the browser the keys go to the Flash text field
// itself (reflashed_key, CTPlayer::PostKeyboardEvent, as on the desktop player), so these keep their
// settings and stay out of sight.
#include "UIKit.h"

void host_text_input(int on);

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
