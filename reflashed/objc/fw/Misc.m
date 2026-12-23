// Smaller system pieces: Core Animation time and 3D transforms, UIGraphics image contexts, libdispatch
// (queues run on the one browser thread, timers on the framework timer queue), the keychain (a property list
// in the app's Library), secure random bytes, and constants whose values the code depends on.
#include "fw.h"

double host_now(void);
void host_random(void *p, int n);  // crypto.getRandomValues
int fw_timer_add(double at, void (*fn)(void *), void *ctx);
int fw_timer_add_for(void *owner, double at, void (*fn)(void *), void *ctx);
void fw_timer_cancel(int id);
void *_Block_copy(const void *);
void _Block_release(const void *);
id fw_pool_push(void);
void fw_pool_pop(id);
id NSHomeDirectory(void);

// ---- Core Animation
double CACurrentMediaTime(void) {
  return host_now() / 1000.0;
}

typedef struct {
  CGFloat m[16];
} CATransform3D;

const CATransform3D CATransform3DIdentity = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};

CATransform3D CATransform3DScale(CATransform3D t, CGFloat sx, CGFloat sy, CGFloat sz) {
  for (int i = 0; i < 4; i++) {
    t.m[i] *= sx;
    t.m[4 + i] *= sy;
    t.m[8 + i] *= sz;
  }
  return t;
}

CATransform3D CATransform3DMakeScale(CGFloat sx, CGFloat sy, CGFloat sz) {
  return CATransform3DScale(CATransform3DIdentity, sx, sy, sz);
}

CATransform3D CATransform3DMakeTranslation(CGFloat x, CGFloat y, CGFloat z) {
  CATransform3D t = CATransform3DIdentity;
  t.m[12] = x;
  t.m[13] = y;
  t.m[14] = z;
  return t;
}

CATransform3D CATransform3DConcat(CATransform3D a, CATransform3D b) {
  CATransform3D r;
  for (int i = 0; i < 4; i++) {
    for (int j = 0; j < 4; j++) {
      CGFloat s = 0;
      for (int k = 0; k < 4; k++) {
        s += a.m[i * 4 + k] * b.m[k * 4 + j];
      }
      r.m[i * 4 + j] = s;
    }
  }
  return r;
}

BOOL CATransform3DIsIdentity(CATransform3D t) {
  return !memcmp(&t, &CATransform3DIdentity, sizeof t);
}

// ---- UIGraphics image contexts (a stack of CGBitmapContexts)
void *CGBitmapContextCreate(void *, size_t, size_t, size_t, size_t, void *, unsigned);
void *CGColorSpaceCreateDeviceRGB(void);
void CGContextRelease(void *);
void *CGBitmapContextCreateImage(void *);
void CGImageRelease(void *);
void CGContextTranslateCTM(void *, CGFloat, CGFloat);
void CGContextScaleCTM(void *, CGFloat, CGFloat);
static void *ctxStack[16];
static CGFloat scaleStack[16];
static int nctx;

void UIGraphicsBeginImageContextWithOptions(CGSize s, BOOL opaque, CGFloat scale) {
  (void)opaque;
  if (nctx >= 16) {
    return;
  }
  if (scale <= 0) {
    scale = 1;
  }
  size_t w = (size_t)(s.width * scale + 0.5f), h = (size_t)(s.height * scale + 0.5f);
  // premultiplied last
  void *c = CGBitmapContextCreate(0, w ? w : 1, h ? h : 1, 8, 0, CGColorSpaceCreateDeviceRGB(), 1);
  // UIKit coordinates: y down
  CGContextTranslateCTM(c, 0, h);
  CGContextScaleCTM(c, scale, -scale);
  scaleStack[nctx] = scale;
  ctxStack[nctx++] = c;
}

void UIGraphicsBeginImageContext(CGSize s) {
  UIGraphicsBeginImageContextWithOptions(s, NO, 1);
}

void *UIGraphicsGetCurrentContext(void) {
  return nctx ? ctxStack[nctx - 1] : 0;
}

id UIGraphicsGetImageFromCurrentImageContext(void) {
  if (!nctx) {
    return nil;
  }
  void *img = CGBitmapContextCreateImage(ctxStack[nctx - 1]);
  id u = [objc_lookUpClass("UIImage") imageWithCGImage:img scale:scaleStack[nctx - 1] orientation:0];
  CGImageRelease(img);
  return u;
}

void UIGraphicsEndImageContext(void) {
  if (nctx) {
    CGContextRelease(ctxStack[--nctx]);
  }
}

// saving to the photo album: the browser offers the PNG as a download
void host_save_image(const void *png, int n);
id fw_cgimage_png(void *img);

void UIImageWriteToSavedPhotosAlbum(id image, id target, SEL done, void *ctx) {
  id png = fw_cgimage_png([image CGImage]);
  if (png) {
    host_save_image([png bytes], (int)[png length]);
  }
  if (target && done) {
    ((void (*)(id, SEL, id, id, void *))objc_msg_lookup(target, done))(
        target, done, image,
        png ? nil
            : [objc_lookUpClass("NSError") errorWithDomain:@"ALAssetsLibraryErrorDomain"
                                                      code:-3301
                                                  userInfo:nil],
        ctx);
  }
}

// ---- libdispatch: every queue is served by the browser's one thread, in order, from the timer queue
// kind 0 queue, 1 timer source
typedef struct dobj {
  int kind, refs;
  id label;
  int suspended;
} dobj;

typedef struct dsrc {
  dobj o;
  void (^handler)(void);
  void (^cancel)(void);
  double start, interval;
  int timer, cancelled, armed;
} dsrc;

dobj _dispatch_main_q = {0, 1 << 30, nil, 0};
const int _dispatch_source_type_timer = 1;
static dobj gq[3] = {{0, 1 << 30}, {0, 1 << 30}, {0, 1 << 30}};

dobj *dispatch_get_global_queue(long prio, unsigned long flags) {
  (void)flags;
  return &gq[prio > 0 ? 0 : prio < 0 ? 2 : 1];
}

dobj *dispatch_get_main_queue(void) {
  return &_dispatch_main_q;
}

dobj *dispatch_queue_create(const char *label, void *attr) {
  (void)attr;
  dobj *q = calloc(1, sizeof *q);
  q->refs = 1;
  q->label = label ? [fw_str(label) retain] : nil;
  return q;
}

void dispatch_retain(dobj *o) {
  if (o) {
    o->refs++;
  }
}

void dispatch_release(dobj *o) {
  if (o && --o->refs == 0) {
    if (o->kind == 1) {
      dsrc *s = (dsrc *)o;
      if (s->timer) {
        fw_timer_cancel(s->timer);
      }
      if (s->handler) {
        _Block_release(s->handler);
      }
      if (s->cancel) {
        _Block_release(s->cancel);
      }
    }
    [o->label release];
    free(o);
  }
}

static void run_block(void *b) {
  id pool = fw_pool_push();
  ((void (^)(void))b)();
  fw_pool_pop(pool);
  _Block_release(b);
}

void dispatch_async(dobj *q, void (^b)(void)) {
  (void)q;
  fw_timer_add_for(fw_main(), host_now(), run_block, _Block_copy(b));
}

void dispatch_after(uint64_t when, dobj *q, void (^b)(void)) {
  (void)q;
  fw_timer_add_for(fw_main(), when / 1e6, run_block, _Block_copy(b));
}

void dispatch_sync(dobj *q, void (^b)(void)) {
  (void)q;
  b();
}

typedef void (*dfn)(void *);

typedef struct {
  dfn f;
  void *ctx;
} fcall;

static void run_f(void *p) {
  fcall *c = p;
  c->f(c->ctx);
  free(c);
}

void dispatch_async_f(dobj *q, void *ctx, dfn f) {
  (void)q;
  fcall *c = malloc(sizeof *c);
  c->f = f;
  c->ctx = ctx;
  fw_timer_add_for(fw_main(), host_now(), run_f, c);
}

void dispatch_sync_f(dobj *q, void *ctx, dfn f) {
  (void)q;
  f(ctx);
}

void dispatch_once(long *pred, void (^b)(void)) {
  if (*pred != ~0L) {
    *pred = ~0L;
    b();
  }
}

void dispatch_once_f(long *pred, void *ctx, dfn f) {
  if (*pred != ~0L) {
    *pred = ~0L;
    f(ctx);
  }
}

// dispatch_time: nanoseconds on the page's monotonic clock; DISPATCH_TIME_NOW is 0, DISPATCH_TIME_FOREVER ~0
uint64_t dispatch_time(uint64_t when, int64_t delta) {
  if (when == ~0ULL) {
    return when;
  }
  double base = when ? (double)when : host_now() * 1e6;
  double t = base + (double)delta;
  return t < 1 ? 1 : (uint64_t)t;
}

dsrc *dispatch_source_create(const void *type, uintptr_t handle, unsigned long mask, dobj *q) {
  (void)handle;
  (void)mask;
  (void)q;
  if (type != &_dispatch_source_type_timer) {
    return 0;
  }
  dsrc *s = calloc(1, sizeof *s);
  s->o.kind = 1;
  s->o.refs = 1;
  s->o.suspended = 1;
  return s;
}

static void fire(void *p);

static void arm(dsrc *s, double at) {
  if (s->timer) {
    fw_timer_cancel(s->timer);
  }
  s->timer = fw_timer_add_for(fw_main(), at, fire, s);
  s->armed = 1;
}

static void fire(void *p) {
  dsrc *s = p;
  s->timer = 0;
  s->armed = 0;
  if (s->cancelled || s->o.suspended) {
    return;
  }
  if (s->interval > 0 && s->interval < 1e17) {
    double nx = s->start + s->interval;
    double now = host_now();
    while (nx <= now) {
      nx += s->interval;
    }
    s->start = nx;
    arm(s, nx);
  }
  if (s->handler) {
    id pool = fw_pool_push();
    s->handler();
    fw_pool_pop(pool);
  }
}

void dispatch_source_set_timer(dsrc *s, uint64_t start, uint64_t interval, uint64_t leeway) {
  (void)leeway;
  s->start = start == ~0ULL ? 1e300 : start / 1e6;
  s->interval = interval / 1e6;
  if (!s->o.suspended && !s->cancelled && s->start < 1e299) {
    arm(s, s->start);
  }
}

void dispatch_source_set_event_handler(dsrc *s, void (^h)(void)) {
  if (s->handler) {
    _Block_release(s->handler);
  }
  s->handler = h ? _Block_copy(h) : 0;
}

void dispatch_source_set_cancel_handler(dsrc *s, void (^h)(void)) {
  if (s->cancel) {
    _Block_release(s->cancel);
  }
  s->cancel = h ? _Block_copy(h) : 0;
}

void dispatch_resume(dobj *o) {
  if (!o->suspended) {
    return;
  }
  o->suspended--;
  if (o->kind == 1 && !o->suspended) {
    dsrc *s = (dsrc *)o;
    if (!s->cancelled && !s->armed && s->start < 1e299) {
      arm(s, s->start);
    }
  }
}

void dispatch_suspend(dobj *o) {
  o->suspended++;
}

void dispatch_source_cancel(dsrc *s) {
  if (s->cancelled) {
    return;
  }
  s->cancelled = 1;
  if (s->timer) {
    fw_timer_cancel(s->timer);
    s->timer = 0;
  }
  if (s->cancel) {
    void (^c)(void) = s->cancel;
    s->cancel = 0;
    dispatch_async(0, c);
    _Block_release(c);
  }
}

long dispatch_source_testcancel(dsrc *s) {
  return s->cancelled;
}

// ---- Security: random bytes and a generic-password keychain kept in Library/Keychain.plist
id const kSecClass = @"class", kSecClassGenericPassword = @"genp", kSecAttrAccount = @"acct",
         kSecAttrService = @"svce", kSecAttrLabel = @"labl", kSecAttrAccessible = @"pdmn",
         kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly = @"cku", kSecAttrAccessibleWhenUnlocked = @"ak",
         kSecValueData = @"v_Data", kSecReturnData = @"r_Data", kSecReturnAttributes = @"r_Attributes",
         kSecMatchLimit = @"m_Limit", kSecMatchLimitOne = @"m_LimitOne";
const void *const kSecRandomDefault = 0;

int SecRandomCopyBytes(const void *rnd, size_t n, void *out) {
  (void)rnd;
  for (size_t i = 0; i < n; i += 65536) {
    host_random((char *)out + i, (int)(n - i < 65536 ? n - i : 65536));
  }
  return 0;
}

static id kcPath(void) {
  return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Keychain.plist"];
}

static id kcItems(void) {
  static id items;
  if (items) {
    return items;
  }
  id a = [NSArray arrayWithContentsOfFile:kcPath()];
  items = [[NSMutableArray alloc] init];
  for (id d in a) {
    [items addObject:[[d mutableCopy] autorelease]];
  }
  return items;
}

static void kcSave(void) {
  [[objc_lookUpClass("NSFileManager") defaultManager]
            createDirectoryAtPath:[kcPath() stringByDeletingLastPathComponent]
      withIntermediateDirectories:YES
                       attributes:nil
                            error:nil];
  [kcItems() writeToFile:kcPath() atomically:YES];
}

static BOOL kcMatch(id item, id q) {
  id keys[4] = {kSecClass, kSecAttrAccount, kSecAttrService, kSecAttrLabel};
  for (int i = 0; i < 4; i++) {
    id k = keys[i];
    {
      id v = [q objectForKey:k];
      if (v && ![v isEqual:[item objectForKey:k]]) {
        return NO;
      }
    }
  }
  return YES;
}

int SecItemCopyMatching(id q, id *result) {
  for (id it in kcItems()) {
    if (kcMatch(it, q)) {
      if (result) {
        if ([[q objectForKey:kSecReturnAttributes] boolValue]) {
          id d = [it mutableCopy];
          if (![[q objectForKey:kSecReturnData] boolValue]) {
            [d removeObjectForKey:kSecValueData];
          }
          *result = d;
        } else if ([[q objectForKey:kSecReturnData] boolValue]) {
          *result = [[it objectForKey:kSecValueData] retain];
        } else {
          *result = nil;
        }
      }
      return 0;
    }
  }
  if (result) {
    *result = nil;
  }
  return -25300;  // errSecItemNotFound
}

int SecItemAdd(id attrs, id *result) {
  for (id it in kcItems()) {
    if (kcMatch(it, attrs)) {
      return -25299;  // errSecDuplicateItem
    }
  }
  id it = [[attrs mutableCopy] autorelease];
  for (id k in [it allKeys]) {
    if ([k hasPrefix:@"r_"] || [k hasPrefix:@"m_"]) {
      [it removeObjectForKey:k];
    }
  }
  [kcItems() addObject:it];
  kcSave();
  if (result) {
    *result = nil;
  }
  return 0;
}

int SecItemUpdate(id q, id changes) {
  BOOL any = NO;
  for (id it in kcItems()) {
    if (kcMatch(it, q)) {
      [it addEntriesFromDictionary:changes];
      any = YES;
    }
  }
  if (!any) {
    return -25300;
  }
  kcSave();
  return 0;
}

int SecItemDelete(id q) {
  id keep = [NSMutableArray array];
  BOOL any = NO;
  for (id it in kcItems()) {
    if (kcMatch(it, q)) {
      any = YES;
    } else {
      [keep addObject:it];
    }
  }
  if (!any) {
    return -25300;
  }
  [kcItems() setArray:keep];
  kcSave();
  return 0;
}

// ---- constants
const NSUInteger UIBackgroundTaskInvalid = 0;
const double kCLLocationAccuracyBestForNavigation = -2, kCLLocationAccuracyBest = -1,
             kCLLocationAccuracyNearestTenMeters = 10, kCLLocationAccuracyHundredMeters = 100,
             kCLLocationAccuracyKilometer = 1000, kCLLocationAccuracyThreeKilometers = 3000;
const unsigned char in6addr_any[16];

// CoreMotion: a computer has no motion sensors, so nothing is ever delivered (flash.sensors.Accelerometer
// stays muted)
@interface CMMotionManager : NSObject
@end
@implementation CMMotionManager

- (void)setAccelerometerUpdateInterval:(double)s {
  (void)s;
}

- (void)setDeviceMotionUpdateInterval:(double)s {
  (void)s;
}

- (void)startAccelerometerUpdatesToQueue:(id)q withHandler:(id)h {
  (void)q;
  (void)h;
}

- (void)startDeviceMotionUpdatesToQueue:(id)q withHandler:(id)h {
  (void)q;
  (void)h;
}

- (void)stopAccelerometerUpdates {
}

- (void)stopDeviceMotionUpdates {
}

- (BOOL)isAccelerometerAvailable {
  return NO;
}

- (BOOL)isDeviceMotionAvailable {
  return NO;
}

@end
