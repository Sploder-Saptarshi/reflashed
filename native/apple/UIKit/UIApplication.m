// UIApplication, its life cycle and UIApplicationMain
#include "UIKit.h"

void host_fullscreen(int on);
int host_open_url(const char *url);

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
  return fw_rect(0, 0, 0, 0);
}

// AIR's full screen (platform/page/full_screen.c)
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
  fw_screen_update();
  UIWindow *win = [[UIWindow alloc] initWithFrame:fw_rect(0, 0, fw_screen_size[0], fw_screen_size[1])];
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
  UIApplication *a = fw_app;
  float density = fw_screen_size[2];
  fw_screen_update();
  if (!a) {
    return;
  }
  CGRect b = fw_rect(0, 0, fw_screen_size[0], fw_screen_size[1]);
  NSArray *ws = a->_windows;
  NSUInteger n = [ws count];
  for (NSUInteger i = 0; i < n; i++) {
    UIWindow *w = [ws objectAtIndex:i];
    [w setFrame:b];
    UIViewController *vc = [w rootViewController];
    if (vc && vc->_view) {
      [vc->_view setFrame:b];
    }
    // the page's zoom, or another screen: AIR gives its view the scale only once
    if (fw_screen_size[2] != density) {
      [w rescaleTo:fw_screen_size[2]];
    }
  }
}

const NSUInteger UIBackgroundTaskInvalid = 0;
