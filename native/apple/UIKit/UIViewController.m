// UIViewController
#include "UIKit.h"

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
  fw_screen_update();
  _view = [[UIView alloc] initWithFrame:fw_rect(0, 0, fw_screen_size[0], fw_screen_size[1])];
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
