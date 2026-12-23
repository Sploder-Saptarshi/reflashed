// NSObject, NSAutoreleasePool, the run-loop timer queue the rest of the framework schedules on.
#include "fw.h"

// Send a selector chosen at run time (performSelector:, target/action, timers, observers) with the argument
// count and return type its method was compiled with: wasm calls must match the callee's signature exactly,
// unlike ARM.
const char *objc_method_types(Class c, SEL sel);

// number of arguments after self and _cmd; *ret = return type code
static int encArgs(const char *t, char *ret) {
  int n = -1;
  const char *p = t;
  char r = 0;
  while (*p) {
    while (*p == 'r' || *p == 'n' || *p == 'N' || *p == 'o' || *p == 'O' || *p == 'R' || *p == 'V') {
      p++;
    }
    if (!*p) {
      break;
    }
    char c = *p;
    if (n < 0) {
      r = c;
    }
    if (c == '{' || c == '(' || c == '[') {
      char o = c, e = o == '{' ? '}' : o == '(' ? ')' : ']';
      int d = 0;
      do {
        if (*p == o) {
          d++;
        } else if (*p == e) {
          d--;
        }
        p++;
      } while (*p && d);
    } else if (c == '^') {
      p++;
      if (*p == '{') {
        int d = 0;
        do {
          if (*p == '{') {
            d++;
          } else if (*p == '}') {
            d--;
          }
          p++;
        } while (*p && d);
      } else if (*p) {
        p++;
      }
    } else {
      p++;
    }
    while (*p >= '0' && *p <= '9') {
      p++;
    }
    n++;
  }
  *ret = r;
  return n - 2;
}

id fw_perform(id self, SEL s, id a, id b) {
  if (!self) {
    return nil;
  }
  IMP f = objc_msg_lookup(self, s);
  const char *t = objc_method_types(object_getClass(self), s);
  char r = '@';
  int n = 2;
  if (t) {
    n = encArgs(t, &r);
  }
  if (n < 0) {
    n = 0;
  }
  if (n > 2) {
    n = 2;
  }
  switch (r) {
  case 'v':
    if (n == 0) {
      ((void (*)(id, SEL))f)(self, s);
    } else if (n == 1) {
      ((void (*)(id, SEL, id))f)(self, s, a);
    } else {
      ((void (*)(id, SEL, id, id))f)(self, s, a, b);
    }
    return nil;
  case 'q':
  case 'Q': {
    long long x = n == 0   ? ((long long (*)(id, SEL))f)(self, s)
                  : n == 1 ? ((long long (*)(id, SEL, id))f)(self, s, a)
                           : ((long long (*)(id, SEL, id, id))f)(self, s, a, b);
    return (id)(intptr_t)x;
  }
  case 'f': {
    float x = n == 0   ? ((float (*)(id, SEL))f)(self, s)
              : n == 1 ? ((float (*)(id, SEL, id))f)(self, s, a)
                       : ((float (*)(id, SEL, id, id))f)(self, s, a, b);
    return (id)(intptr_t)x;
  }
  case 'd': {
    double x = n == 0   ? ((double (*)(id, SEL))f)(self, s)
               : n == 1 ? ((double (*)(id, SEL, id))f)(self, s, a)
                        : ((double (*)(id, SEL, id, id))f)(self, s, a, b);
    return (id)(intptr_t)x;
  }
  case '{': {  // struct results come back through a hidden first pointer
    char buf[64];
    if (n == 0) {
      ((void (*)(void *, id, SEL))f)(buf, self, s);
    } else if (n == 1) {
      ((void (*)(void *, id, SEL, id))f)(buf, self, s, a);
    } else {
      ((void (*)(void *, id, SEL, id, id))f)(buf, self, s, a, b);
    }
    return nil;
  }
  default:  // objects, classes, pointers and integers up to 32 bits all travel as i32
    return n == 0   ? ((id(*)(id, SEL))f)(self, s)
           : n == 1 ? ((id(*)(id, SEL, id))f)(self, s, a)
                    : ((id(*)(id, SEL, id, id))f)(self, s, a, b);
  }
}

@implementation NSObject

+ (void)initialize {
}

+ (void)load {
}

+ (id)alloc {
  return class_createInstance((Class)self, 0);
}

+ (id)allocWithZone:(void *)z {
  (void)z;
  return [self alloc];
}

+ (id)new {
  return [[self alloc] init];
}

+ (Class)class {
  return (Class)self;
}

+ (id)self {
  return self;
}

+ (Class)superclass {
  return class_getSuperclass((Class)self);
}

+ (BOOL)instancesRespondToSelector:(SEL)s {
  return class_respondsToSelector((Class)self, s);
}

+ (BOOL)isSubclassOfClass:(Class)c {
  for (Class k = (Class)self; k; k = class_getSuperclass(k)) {
    if (k == c) {
      return YES;
    }
  }
  return NO;
}

+ (id)description {
  return fw_str(class_getName((Class)self));
}

+ (BOOL)respondsToSelector:(SEL)s {
  return class_respondsToSelector(object_getClass(self), s);
}

+ (id)retain {
  return self;
}

+ (oneway void)release {
}

+ (id)autorelease {
  return self;
}

+ (BOOL)isKindOfClass:(Class)c {
  for (Class k = object_getClass(self); k; k = class_getSuperclass(k)) {
    if (k == c) {
      return YES;
    }
  }
  return NO;
}

+ (BOOL)conformsToProtocol:(id)p {
  (void)p;
  return NO;
}

- (id)init {
  return self;
}

- (void)dealloc {
  object_dispose(self);
}

- (id)retain {
  _objc_rootRetain(self);
  return self;
}

- (oneway void)release {
  if (_objc_rootRelease(self)) {
    [self dealloc];
  }
}

- (id)autorelease {
  [NSAutoreleasePool addObject:self];
  return self;
}

- (NSUInteger)retainCount {
  return _objc_rootRetainCount(self);
}

- (Class)class {
  return object_getClass(self);
}

- (Class)superclass {
  return class_getSuperclass(object_getClass(self));
}

- (id)self {
  return self;
}

- (BOOL)isKindOfClass:(Class)c {
  for (Class k = object_getClass(self); k; k = class_getSuperclass(k)) {
    if (k == c) {
      return YES;
    }
  }
  return NO;
}

- (BOOL)isMemberOfClass:(Class)c {
  return object_getClass(self) == c;
}

- (BOOL)respondsToSelector:(SEL)s {
  return class_respondsToSelector(object_getClass(self), s);
}

- (BOOL)conformsToProtocol:(id)p {
  (void)p;
  return NO;
}

- (BOOL)isEqual:(id)o {
  return self == o;
}

- (NSUInteger)hash {
  return (NSUInteger)(uintptr_t)self >> 2;
}

- (id)copy {
  return [(id)self copyWithZone:0];
}

- (id)mutableCopy {
  return [(id)self mutableCopyWithZone:0];
}

- (id)copyWithZone:(void *)z {
  (void)z;
  UNIMPL("copyWithZone:");
  return [self retain];
}

- (id)mutableCopyWithZone:(void *)z {
  (void)z;
  UNIMPL("mutableCopyWithZone:");
  return [self retain];
}

- (id)description {
  char b[96];
  snprintf(b, sizeof b, "<%s: %p>", class_getName(object_getClass(self)), self);
  return fw_str(b);
}

- (id)debugDescription {
  return [self description];
}

- (id)performSelector:(SEL)s {
  return fw_perform(self, s, nil, nil);
}

- (id)performSelector:(SEL)s withObject:(id)a {
  return fw_perform(self, s, a, nil);
}

- (id)performSelector:(SEL)s withObject:(id)a withObject:(id)b {
  return fw_perform(self, s, a, b);
}

- (void)performSelector:(SEL)s withObject:(id)a afterDelay:(NSTimeInterval)d {
  extern void fw_perform_later(id target, SEL s, id arg, double delayMs);
  fw_perform_later(self, s, a, d * 1000.0);
}

- (void)performSelectorOnMainThread:(SEL)s withObject:(id)a waitUntilDone:(BOOL)w {
  // on the main thread itself: run now when waiting, else on the next turn of the run loop (as Apple does)
  extern void fw_perform_main(id target, SEL s, id arg, BOOL wait);
  if (w && fw_self() == fw_main()) {
    fw_perform(self, s, a, nil);
  } else {
    fw_perform_main(self, s, a, w);
  }
}

- (void)doesNotRecognizeSelector:(SEL)s {
  host_objc_unimpl(class_getName(object_getClass(self)), sel_getName(s));
}

- (BOOL)isProxy {
  return NO;
}

- (void *)zone {
  return 0;
}

@end

// ---- autorelease pools (a stack; drained by NSRunLoop around each event and by -drain/-release)
@implementation NSAutoreleasePool {
  NSAutoreleasePool *_prev;
  id *_objs;
  NSUInteger _n, _cap;
}
static NSAutoreleasePool *top;  // the running thread's (platform/system/green.c)

+ (id)alloc {
  NSAutoreleasePool *p = [super alloc];
  return p;
}

- (id)init {
  _prev = top;
  top = self;
  return self;
}

+ (void)addObject:(id)o {
  // AIR code that runs before main's pool: give it one
  if (!top) {
    [[NSAutoreleasePool alloc] init];
  }
  NSAutoreleasePool *p = top;
  if (p->_n == p->_cap) {
    p->_cap = p->_cap ? p->_cap * 2 : 64;
    p->_objs = realloc(p->_objs, p->_cap * sizeof(id));
  }
  p->_objs[p->_n++] = o;
}

- (void)addObject:(id)o {
  [NSAutoreleasePool addObject:o];
}

- (void)emptyPool {
  while (_n) {  // releasing can autorelease more into this pool: loop until empty
    NSUInteger n = _n;
    id *objs = _objs;
    _objs = 0;
    _n = 0;
    _cap = 0;
    for (NSUInteger i = 0; i < n; i++) {
      [objs[i] release];
    }
    free(objs);
  }
}

- (void)drain {
  [self release];
}

- (oneway void)release {
  // popping a pool pops the ones pushed after it too
  while (top && top != self) {
    [top release];
  }
  [self emptyPool];
  if (top == self) {
    top = _prev;
  }
  free(_objs);
  [super dealloc];
}

- (id)retain {
  return self;
}

- (id)autorelease {
  return self;
}

@end

void *fw_pool_swap(void *p) {
  id was = top;
  top = p;
  return was;
}

id fw_pool_push(void) {
  return [[NSAutoreleasePool alloc] init];
}

void fw_pool_pop(id p) {
  [p release];
}

// ---- timer queue: fw_tick() (called by the host on every turn of its event loop) fires what is due
typedef struct ftimer {
  void *owner;
  double at;
  void (*fn)(void *);
  void *ctx;
  struct ftimer *next;
  int id;
} ftimer;

// in order of time; each belongs to the thread whose run loop fires it
static ftimer *timers;
static int timer_ids;
void host_wake_at(double ms);

int fw_timer_add_for(void *owner, double at, void (*fn)(void *), void *ctx) {
  ftimer *t = calloc(1, sizeof *t);
  t->owner = owner;
  t->at = at;
  t->fn = fn;
  t->ctx = ctx;
  t->id = ++timer_ids;
  ftimer **pp = &timers;
  while (*pp && (*pp)->at <= at) {
    pp = &(*pp)->next;
  }
  t->next = *pp;
  *pp = t;
  if (owner == fw_main()) {
    host_wake_at(at);
  } else {
    reflashed_loop_wake(owner);
  }
  return t->id;
}

int fw_timer_add(double at, void (*fn)(void *), void *ctx) {
  return fw_timer_add_for(fw_self(), at, fn, ctx);
}

void fw_timer_cancel(int id) {
  for (ftimer **pp = &timers; *pp; pp = &(*pp)->next) {
    if ((*pp)->id == id) {
      ftimer *t = *pp;
      *pp = t->next;
      free(t);
      return;
    }
  }
}

// a worker is gone: its timers will never be due
void fw_timers_drop(void *owner) {
  for (ftimer **pp = &timers; *pp;) {
    if ((*pp)->owner == owner) {
      ftimer *t = *pp;
      *pp = t->next;
      free(t);
    } else {
      pp = &(*pp)->next;
    }
  }
}

static ftimer **next_of(void *owner) {
  ftimer **pp = &timers;
  while (*pp && (*pp)->owner != owner) {
    pp = &(*pp)->next;
  }
  return pp;
}

// one turn of the calling thread's run loop; returns ms of its next timer (or -1)
double fw_loop_turn(void) {
  void *self = fw_self();
  BOOL mainloop = self == fw_main();
  ftimer **pp;
  double now = host_now();
  int guard = 0;
  while (*(pp = next_of(self)) && (*pp)->at <= now && guard++ < 1000) {
    ftimer *t = *pp;
    *pp = t->next;
    id pool = fw_pool_push();
    if (t->fn) {
      t->fn(t->ctx);
    }
    fw_pool_pop(pool);
    free(t);
  }
  extern void fw_run_sources(void);
  id pool = fw_pool_push();
  fw_run_sources();
  {
    extern void fw_net_poll(void) __attribute__((weak));
    if (fw_net_poll) {
      fw_net_poll();
    }
  }
  {
    extern void fw_audio_poll(void) __attribute__((weak));
    if (mainloop && fw_audio_poll) {
      fw_audio_poll();
    }
  }
  fw_pool_pop(pool);
  ftimer *t = *next_of(self);
  double at = t ? t->at : -1;
  extern BOOL fw_net_busy(void) __attribute__((weak));
  if (!mainloop && fw_net_busy && fw_net_busy()) {
    double soon = host_now() + 4;
    if (at < 0 || soon < at) {
      at = soon;
    }
  }
  return at;
}

// when the main thread's next timer is due (the host asks between frames, once there are workers)
double fw_next_timer(void) {
  ftimer *t = *next_of(fw_main());
  return t ? t->at : 1e300;
}

// called by the host on every turn of its event loop
double fw_tick(void) {
  // the player's background threads (platform/system/threads.c)
  extern void reflashed_threads_run(void);
  reflashed_threads_run();
  return fw_loop_turn();
}

typedef struct {
  id target;
  SEL s;
  id arg;
  BOOL *done;
} later_t;

static void later_fire(void *c) {
  later_t *l = c;
  fw_perform(l->target, l->s, l->arg, nil);
  [l->target release];
  [l->arg release];
  if (l->done) {
    *l->done = YES;
  }
  free(l);
}

void fw_perform_later(id target, SEL s, id arg, double delayMs) {
  later_t *l = calloc(1, sizeof *l);
  l->target = [target retain];
  l->s = s;
  l->arg = [arg retain];
  fw_timer_add(host_now() + delayMs, later_fire, l);
}

void fw_perform_main(id target, SEL s, id arg, BOOL wait) {
  later_t *l = calloc(1, sizeof *l);
  l->target = [target retain];
  l->s = s;
  l->arg = [arg retain];
  BOOL done = NO;
  if (wait) {
    l->done = &done;
  }
  fw_timer_add_for(fw_main(), host_now(), later_fire, l);
  while (wait && !*(volatile BOOL *)&done) {
    extern int usleep(unsigned);
    usleep(1000);
  }
}

void NSLogv(id fmt, va_list ap) {
  id s = [[NSString alloc] initWithFormat:fmt arguments:ap];
  const char *u = [s UTF8String];
  host_log(u, (int)strlen(u));
  [s release];
}

void NSLog(id fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  NSLogv(fmt, ap);
  va_end(ap);
}

// ---- key-value coding: accessors first (scalars boxed and unboxed by the method's type encoding), then
// ivars
const char *objc_method_types(Class c, SEL sel);

typedef struct {
  int32_t *offset;
  const char *name, *type;
  uint32_t align_log2, size;
} *FWIvar;

FWIvar class_getInstanceVariable(Class c, const char *name);

// k-th type in an encoding ("v12@0:4@8"), skipping offsets and qualifiers
static const char *argType(const char *t, int k) {
  for (int i = 0; *t; i++) {
    while (*t == 'r' || *t == 'n' || *t == 'N' || *t == 'o' || *t == 'O' || *t == 'R' || *t == 'V') {
      t++;
    }
    if (i == k) {
      return t;
    }
    if (*t == '{' || *t == '(' || *t == '[') {
      char o = *t, c = o == '{' ? '}' : o == '(' ? ')' : ']';
      int d = 0;
      do {
        if (*t == o) {
          d++;
        } else if (*t == c) {
          d--;
        }
        t++;
      } while (*t && d);
    } else if (*t == '^') {
      t++;
      continue;
    } else {
      t++;
    }
    while (*t >= '0' && *t <= '9') {
      t++;
    }
  }
  return "@";
}

static id box(const char *t, const void *p) {
  Class N = objc_lookUpClass("NSNumber"), V = objc_lookUpClass("NSValue");
  switch (*t) {
  case '@':
  case '#': return *(id *)p;
  case 'c':
  case 'B': return [N numberWithBool:*(const signed char *)p != 0];
  case 'C': return [N numberWithUnsignedInt:*(const unsigned char *)p];
  case 's': return [N numberWithInt:*(const short *)p];
  case 'S': return [N numberWithUnsignedInt:*(const unsigned short *)p];
  case 'i':
  case 'l': return [N numberWithInt:*(const int *)p];
  case 'I':
  case 'L': return [N numberWithUnsignedInt:*(const unsigned *)p];
  case 'q': return [N numberWithLongLong:*(const long long *)p];
  case 'Q': return [N numberWithUnsignedLongLong:*(const unsigned long long *)p];
  case 'f': return [N numberWithFloat:*(const float *)p];
  case 'd': return [N numberWithDouble:*(const double *)p];
  case '{':
    if (!strncmp(t, "{CGRect", 7)) {
      return [V valueWithCGRect:*(const CGRect *)p];
    }
    if (!strncmp(t, "{CGPoint", 8)) {
      return [V valueWithCGPoint:*(const CGPoint *)p];
    }
    if (!strncmp(t, "{CGSize", 7)) {
      return [V valueWithCGSize:*(const CGSize *)p];
    }
  }
  return nil;
}

// returns the size written, 0 if the type is not handled
static int unbox(const char *t, id v, void *p) {
  switch (*t) {
  case '@':
  case '#': *(id *)p = v; return 4;
  case 'c':
  case 'B':
  case 'C': *(signed char *)p = (signed char)[v intValue]; return 1;
  case 's':
  case 'S': *(short *)p = (short)[v intValue]; return 2;
  case 'i':
  case 'l':
  case 'I':
  case 'L': *(int *)p = [v intValue]; return 4;
  case 'q':
  case 'Q': *(long long *)p = [v longLongValue]; return 8;
  case 'f': *(float *)p = [v floatValue]; return 4;
  case 'd': *(double *)p = [v doubleValue]; return 8;
  case '{':
    if (!strncmp(t, "{CGRect", 7)) {
      *(CGRect *)p = [v CGRectValue];
      return 16;
    }
    if (!strncmp(t, "{CGPoint", 8)) {
      *(CGPoint *)p = [v CGPointValue];
      return 8;
    }
    if (!strncmp(t, "{CGSize", 7)) {
      *(CGSize *)p = [v CGSizeValue];
      return 8;
    }
  }
  return 0;
}
@implementation NSObject (KVC)

- (id)valueForKey:(id)key {
  const char *k = fw_utf8(key);
  Class c = object_getClass(self);
  const char *names[3] = {k, 0, 0};
  char isk[128];
  snprintf(isk, sizeof isk, "is%c%s", k[0] >= 'a' && k[0] <= 'z' ? k[0] - 32 : k[0], k + 1);
  names[1] = isk;
  for (int i = 0; names[i]; i++) {
    SEL s = sel_registerName(names[i]);
    const char *ty = objc_method_types(c, s);
    if (!ty) {
      continue;
    }
    const char *r = argType(ty, 0);
    switch (*r) {
    case '@':
    case '#': return ((id(*)(id, SEL))objc_msg_lookup(self, s))(self, s);
    case 'c':
    case 'B':
    case 'C': {
      signed char x = ((signed char (*)(id, SEL))objc_msg_lookup(self, s))(self, s);
      return box(r, &x);
    }
    case 's':
    case 'S':
    case 'i':
    case 'l':
    case 'I':
    case 'L': {
      int x = ((int (*)(id, SEL))objc_msg_lookup(self, s))(self, s);
      return box(r, &x);
    }
    case 'q':
    case 'Q': {
      long long x = ((long long (*)(id, SEL))objc_msg_lookup(self, s))(self, s);
      return box(r, &x);
    }
    case 'f': {
      float x = ((float (*)(id, SEL))objc_msg_lookup(self, s))(self, s);
      return box(r, &x);
    }
    case 'd': {
      double x = ((double (*)(id, SEL))objc_msg_lookup(self, s))(self, s);
      return box(r, &x);
    }
    case '{':
      if (!strncmp(r, "{CGRect", 7)) {
        CGRect x = ((CGRect(*)(id, SEL))objc_msg_lookup(self, s))(self, s);
        return box(r, &x);
      }
      if (!strncmp(r, "{CGPoint", 8)) {
        CGPoint x = ((CGPoint(*)(id, SEL))objc_msg_lookup(self, s))(self, s);
        return box(r, &x);
      }
      if (!strncmp(r, "{CGSize", 7)) {
        CGSize x = ((CGSize(*)(id, SEL))objc_msg_lookup(self, s))(self, s);
        return box(r, &x);
      }
    }
  }
  char u[128];
  snprintf(u, sizeof u, "_%s", k);
  FWIvar v = class_getInstanceVariable(c, u);
  if (!v) {
    v = class_getInstanceVariable(c, k);
  }
  if (v) {
    return box(v->type, (char *)self + *v->offset);
  }
  return [self valueForUndefinedKey:key];
}

- (void)setValue:(id)val forKey:(id)key {
  const char *k = fw_utf8(key);
  Class c = object_getClass(self);
  char sn[128];
  snprintf(sn, sizeof sn, "set%c%s:", k[0] >= 'a' && k[0] <= 'z' ? k[0] - 32 : k[0], k + 1);
  SEL s = sel_registerName(sn);
  const char *ty = objc_method_types(c, s);
  if (ty) {
    const char *a = argType(ty, 3);  // return, self, _cmd, value
    IMP f = objc_msg_lookup(self, s);
    switch (*a) {
    case '@':
    case '#': ((void (*)(id, SEL, id))f)(self, s, val); return;
    case 'c':
    case 'B':
    case 'C': ((void (*)(id, SEL, signed char))f)(self, s, (signed char)[val intValue]); return;
    case 's':
    case 'S':
    case 'i':
    case 'l':
    case 'I':
    case 'L': ((void (*)(id, SEL, int))f)(self, s, [val intValue]); return;
    case 'q':
    case 'Q': ((void (*)(id, SEL, long long))f)(self, s, [val longLongValue]); return;
    case 'f': ((void (*)(id, SEL, float))f)(self, s, [val floatValue]); return;
    case 'd': ((void (*)(id, SEL, double))f)(self, s, [val doubleValue]); return;
    case '{':
      if (!strncmp(a, "{CGRect", 7)) {
        ((void (*)(id, SEL, CGRect))f)(self, s, [val CGRectValue]);
        return;
      }
      if (!strncmp(a, "{CGPoint", 8)) {
        ((void (*)(id, SEL, CGPoint))f)(self, s, [val CGPointValue]);
        return;
      }
      if (!strncmp(a, "{CGSize", 7)) {
        ((void (*)(id, SEL, CGSize))f)(self, s, [val CGSizeValue]);
        return;
      }
    }
  }
  char u[128];
  snprintf(u, sizeof u, "_%s", k);
  FWIvar v = class_getInstanceVariable(c, u);
  if (!v) {
    v = class_getInstanceVariable(c, k);
  }
  if (v) {
    char *p = (char *)self + *v->offset;
    if (*v->type == '@') {
      [val retain];
      [*(id *)p release];
      *(id *)p = val;
    } else {
      unbox(v->type, val, p);
    }
    return;
  }
  [self setValue:val forUndefinedKey:key];
}

- (id)valueForUndefinedKey:(id)key {
  NSLog(@"[%s valueForUndefinedKey:%@]: this class is not key value coding-compliant",
        class_getName(object_getClass(self)), key);
  return nil;
}

- (void)setValue:(id)v forUndefinedKey:(id)key {
  (void)v;
  NSLog(@"[%s setValue:forUndefinedKey:%@]: this class is not key value coding-compliant",
        class_getName(object_getClass(self)), key);
}

- (id)valueForKeyPath:(id)path {
  id o = self;
  for (id k in [path componentsSeparatedByString:@"."]) {
    o = [o valueForKey:k];
  }
  return o;
}

- (void)setValue:(id)v forKeyPath:(id)path {
  id ks = [path componentsSeparatedByString:@"."];
  id o = self;
  for (NSUInteger i = 0; i + 1 < [ks count]; i++) {
    o = [o valueForKey:[ks objectAtIndex:i]];
  }
  [o setValue:v forKey:[ks lastObject]];
}

- (void)setValuesForKeysWithDictionary:(id)d {
  for (id k in d) {
    [self setValue:[d objectForKey:k] forKey:k];
  }
}

@end
