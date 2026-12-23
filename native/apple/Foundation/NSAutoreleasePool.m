// NSAutoreleasePool: a stack of pools, drained by NSRunLoop around each event and by -drain and -release.
#include "frameworks.h"

@implementation NSAutoreleasePool {
  NSAutoreleasePool *_prev;
  id *_objs;
  NSUInteger _n, _cap;
}
static NSAutoreleasePool *top;  // the running thread's (platform/system/worker_threads.c)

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
