// NSObject, and fw_perform for selectors that are chosen at run time.
#include "frameworks.h"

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

Class NSClassFromString(id s) {
  return s ? objc_lookUpClass(fw_utf8(s)) : Nil;
}

SEL NSSelectorFromString(id s) {
  return s ? sel_registerName(fw_utf8(s)) : 0;
}
