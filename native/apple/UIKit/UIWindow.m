#include "UIKit.h"

static UIApplication *application(void) {
  return (UIApplication *)fw_app;
}

@implementation UIWindow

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
  application()->_keyWindow = self;
  [self setHidden:NO];
  if (![application()->_windows containsObject:self]) {
    [application()->_windows addObject:self];
  }
}

- (void)makeKeyWindow {
  [self makeKeyAndVisible];
}

- (BOOL)isKeyWindow {
  return application()->_keyWindow == self;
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
