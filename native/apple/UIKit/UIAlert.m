// Alerts: the page's own dialog, answered synchronously
#include "UIKit.h"

// buttons "\n"-separated; index pressed
int host_alert(const char *title, const char *msg, const char *buttons);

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
