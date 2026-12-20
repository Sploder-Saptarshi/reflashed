// NSObject, NSAutoreleasePool, the run-loop timer queue the rest of the framework schedules on.
#include "fw.h"

@implementation NSObject
+ (void)initialize {}
+ (void)load {}
+ (id)alloc { return class_createInstance((Class)self, 0); }
+ (id)allocWithZone:(void *)z { (void)z; return [self alloc]; }
+ (id)new { return [[self alloc] init]; }
+ (Class)class { return (Class)self; }
+ (id)self { return self; }
+ (Class)superclass { return class_getSuperclass((Class)self); }
+ (BOOL)instancesRespondToSelector:(SEL)s { return class_respondsToSelector((Class)self, s); }
+ (BOOL)isSubclassOfClass:(Class)c { for (Class k = (Class)self; k; k = class_getSuperclass(k)) if (k == c) return YES; return NO; }
+ (id)description { return fw_str(class_getName((Class)self)); }
+ (BOOL)respondsToSelector:(SEL)s { return class_respondsToSelector(object_getClass(self), s); }
+ (id)retain { return self; }
+ (oneway void)release {}
+ (id)autorelease { return self; }
+ (BOOL)isKindOfClass:(Class)c { for (Class k = object_getClass(self); k; k = class_getSuperclass(k)) if (k == c) return YES; return NO; }
+ (BOOL)conformsToProtocol:(id)p { (void)p; return NO; }
- (id)init { return self; }
- (void)dealloc { object_dispose(self); }
- (id)retain { _objc_rootRetain(self); return self; }
- (oneway void)release { if (_objc_rootRelease(self)) [self dealloc]; }
- (id)autorelease { [NSAutoreleasePool addObject:self]; return self; }
- (NSUInteger)retainCount { return _objc_rootRetainCount(self); }
- (Class)class { return object_getClass(self); }
- (Class)superclass { return class_getSuperclass(object_getClass(self)); }
- (id)self { return self; }
- (BOOL)isKindOfClass:(Class)c { for (Class k = object_getClass(self); k; k = class_getSuperclass(k)) if (k == c) return YES; return NO; }
- (BOOL)isMemberOfClass:(Class)c { return object_getClass(self) == c; }
- (BOOL)respondsToSelector:(SEL)s { return class_respondsToSelector(object_getClass(self), s); }
- (BOOL)conformsToProtocol:(id)p { (void)p; return NO; }
- (BOOL)isEqual:(id)o { return self == o; }
- (NSUInteger)hash { return (NSUInteger)(uintptr_t)self >> 2; }
- (id)copy { return [(id)self copyWithZone:0]; }
- (id)mutableCopy { return [(id)self mutableCopyWithZone:0]; }
- (id)copyWithZone:(void *)z { (void)z; UNIMPL("copyWithZone:"); return [self retain]; }
- (id)mutableCopyWithZone:(void *)z { (void)z; UNIMPL("mutableCopyWithZone:"); return [self retain]; }
- (id)description { char b[96]; snprintf(b, sizeof b, "<%s: %p>", class_getName(object_getClass(self)), self); return fw_str(b); }
- (id)debugDescription { return [self description]; }
- (id)performSelector:(SEL)s { return ((id (*)(id, SEL))objc_msg_lookup(self, s))(self, s); }
- (id)performSelector:(SEL)s withObject:(id)a { return ((id (*)(id, SEL, id))objc_msg_lookup(self, s))(self, s, a); }
- (id)performSelector:(SEL)s withObject:(id)a withObject:(id)b { return ((id (*)(id, SEL, id, id))objc_msg_lookup(self, s))(self, s, a, b); }
- (void)performSelector:(SEL)s withObject:(id)a afterDelay:(NSTimeInterval)d
{
  extern void fw_perform_later(id target, SEL s, id arg, double delayMs);
  fw_perform_later(self, s, a, d * 1000.0);
}
- (void)performSelectorOnMainThread:(SEL)s withObject:(id)a waitUntilDone:(BOOL)w {
  // one thread: run now when waiting, else on the next turn of the run loop (as Apple does)
  extern void fw_perform_later(id target, SEL s, id arg, double delayMs);
  if (w) ((void (*)(id, SEL, id))objc_msg_lookup(self, s))(self, s, a); else fw_perform_later(self, s, a, 0);
}
- (void)doesNotRecognizeSelector:(SEL)s { host_objc_unimpl(class_getName(object_getClass(self)), sel_getName(s)); }
- (BOOL)isProxy { return NO; }
- (void *)zone { return 0; }
@end

// ---- autorelease pools (a stack; drained by NSRunLoop around each event and by -drain/-release)
@implementation NSAutoreleasePool {
  NSAutoreleasePool *_prev; id *_objs; NSUInteger _n, _cap;
}
static NSAutoreleasePool *top;
+ (id)alloc { NSAutoreleasePool *p = [super alloc]; return p; }
- (id)init { _prev = top; top = self; return self; }
+ (void)addObject:(id)o {
  if (!top) { [[NSAutoreleasePool alloc] init]; }   // AIR code that runs before main's pool: give it one
  NSAutoreleasePool *p = top;
  if (p->_n == p->_cap) { p->_cap = p->_cap ? p->_cap * 2 : 64; p->_objs = realloc(p->_objs, p->_cap * sizeof(id)); }
  p->_objs[p->_n++] = o;
}
- (void)addObject:(id)o { [NSAutoreleasePool addObject:o]; }
- (void)emptyPool {
  while (_n) {   // releasing can autorelease more into this pool: loop until empty
    NSUInteger n = _n; id *objs = _objs; _objs = 0; _n = 0; _cap = 0;
    for (NSUInteger i = 0; i < n; i++) [objs[i] release];
    free(objs);
  }
}
- (void)drain { [self release]; }
- (oneway void)release {
  // popping a pool pops the ones pushed after it too
  while (top && top != self) [top release];
  [self emptyPool];
  if (top == self) top = _prev;
  free(_objs);
  [super dealloc];
}
- (id)retain { return self; }
- (id)autorelease { return self; }
@end

id fw_pool_push(void) { return [[NSAutoreleasePool alloc] init]; }
void fw_pool_pop(id p) { [p release]; }

// ---- timer queue: fw_tick() (called by the host on every turn of its event loop) fires what is due
typedef struct ftimer { double at; void (*fn)(void *); void *ctx; struct ftimer *next; int id; } ftimer;
static ftimer *timers; static int timer_ids;
void host_wake_at(double ms);
int fw_timer_add(double at, void (*fn)(void *), void *ctx) {
  ftimer *t = calloc(1, sizeof *t); t->at = at; t->fn = fn; t->ctx = ctx; t->id = ++timer_ids;
  ftimer **pp = &timers; while (*pp && (*pp)->at <= at) pp = &(*pp)->next;
  t->next = *pp; *pp = t;
  host_wake_at(timers->at);
  return t->id;
}
void fw_timer_cancel(int id) {
  for (ftimer **pp = &timers; *pp; pp = &(*pp)->next) if ((*pp)->id == id) { ftimer *t = *pp; *pp = t->next; free(t); return; }
}
// returns ms of the next timer (or -1)
double fw_tick(void) {
  double now = host_now();
  int guard = 0;
  while (timers && timers->at <= now && guard++ < 1000) {
    ftimer *t = timers; timers = t->next;
    id pool = fw_pool_push();
    if (t->fn) t->fn(t->ctx);
    fw_pool_pop(pool);
    free(t);
  }
  extern void fw_run_sources(void);
  id pool = fw_pool_push(); fw_run_sources(); { extern void fw_net_poll(void) __attribute__((weak)); if (fw_net_poll) fw_net_poll(); } fw_pool_pop(pool);
  return timers ? timers->at : -1;
}

typedef struct { id target; SEL s; id arg; } later_t;
static void later_fire(void *c) {
  later_t *l = c;
  ((void (*)(id, SEL, id))objc_msg_lookup(l->target, l->s))(l->target, l->s, l->arg);
  [l->target release]; [l->arg release]; free(l);
}
void fw_perform_later(id target, SEL s, id arg, double delayMs) {
  later_t *l = malloc(sizeof *l); l->target = [target retain]; l->s = s; l->arg = [arg retain];
  fw_timer_add(host_now() + delayMs, later_fire, l);
}

void NSLogv(id fmt, va_list ap) {
  id s = [[NSString alloc] initWithFormat:fmt arguments:ap];
  const char *u = [s UTF8String]; host_log(u, (int)strlen(u));
  [s release];
}
void NSLog(id fmt, ...) { va_list ap; va_start(ap, fmt); NSLogv(fmt, ap); va_end(ap); }
