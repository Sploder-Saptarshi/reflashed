// NSThread, for the page's thread and those of workers (platform/system/worker_threads.c), and locks
#include "frameworks.h"

@interface NSThread : NSObject {
@public
  id _dict, _name;
}
@end

@implementation NSThread
static NSThread *mainOne;

static NSThread *threadObject(void) {
  NSThread *t = [[NSThread alloc] init];
  t->_dict = [[NSMutableDictionary alloc] init];
  return t;
}

+ (id)mainThread {
  if (!mainOne) {
    mainOne = threadObject();
  }
  return mainOne;
}

+ (id)currentThread {
  if (fw_self() == fw_main()) {
    return [self mainThread];
  }
  void **t = reflashed_thread_ns();
  if (!*t) {
    *t = threadObject();
  }
  return *t;
}

+ (BOOL)isMainThread {
  return fw_self() == fw_main();
}

- (BOOL)isMainThread {
  return self == mainOne;
}

+ (BOOL)isMultiThreaded {
  return NO;
}

+ (void)sleepForTimeInterval:(NSTimeInterval)t {
  extern int usleep(unsigned);
  usleep((unsigned)(t * 1e6));
}

+ (void)detachNewThreadSelector:(SEL)s toTarget:(id)t withObject:(id)o {
  [t performSelector:s withObject:o afterDelay:0];
}

- (id)threadDictionary {
  return _dict;
}

- (id)name {
  return _name;
}

- (void)setName:(id)n {
  [n retain];
  [_name release];
  _name = n;
}

- (BOOL)isExecuting {
  return YES;
}

- (BOOL)isFinished {
  return NO;
}

- (void)setThreadPriority:(double)p {
  (void)p;
}

- (void)setStackSize:(NSUInteger)s {
  (void)s;
}

@end

@interface NSLock : NSObject
@end

@implementation NSLock

- (void)lock {
}

- (void)unlock {
}

- (BOOL)tryLock {
  return YES;
}

- (BOOL)lockBeforeDate:(id)d {
  (void)d;
  return YES;
}

- (void)setName:(id)n {
  (void)n;
}

@end

@interface NSRecursiveLock : NSLock
@end

@implementation NSRecursiveLock
@end

@interface NSCondition : NSLock
@end

@implementation NSCondition

- (void)wait {
}

- (BOOL)waitUntilDate:(id)d {
  (void)d;
  return NO;
}

- (void)signal {
}

- (void)broadcast {
}

@end
