// NSSet and NSMutableSet, on a dictionary.
#include "frameworks.h"

@interface NSSet : NSObject {
@public
  id _d;
}
@end

@interface NSMutableSet : NSSet
@end

@implementation NSSet

- (id)init {
  _d = [(id)[[NSMutableDictionary alloc] init] fwRetainKeys];
  return self;
}

- (void)dealloc {
  [_d release];
  [super dealloc];
}

+ (id)set {
  return [[[self alloc] init] autorelease];
}

+ (id)setWithArray:(id)a {
  NSSet *s = [self set];
  for (id o in a) {
    [s->_d setObject:o forKey:o];
  }
  return s;
}

+ (id)setWithObject:(id)o {
  NSSet *s = [self set];
  [s->_d setObject:o forKey:o];
  return s;
}

+ (id)setWithObjects:(id)first, ... {
  NSSet *s = [self set];
  va_list ap;
  va_start(ap, first);
  for (id o = first; o; o = va_arg(ap, id)) {
    [s->_d setObject:o forKey:o];
  }
  va_end(ap);
  return s;
}

- (id)initWithArray:(id)a {
  self = [self init];
  for (id o in a) {
    [_d setObject:o forKey:o];
  }
  return self;
}

- (NSUInteger)count {
  return [_d count];
}

- (BOOL)containsObject:(id)o {
  return o && [_d objectForKey:o] != nil;
}

- (id)member:(id)o {
  return [_d objectForKey:o];
}

- (id)allObjects {
  return [_d allValues];
}

- (id)anyObject {
  id a = [_d allValues];
  return [a count] ? [a objectAtIndex:0] : nil;
}

- (id)objectEnumerator {
  return [[_d allValues] objectEnumerator];
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [[NSSet alloc] initWithArray:[self allObjects]];
}

- (id)mutableCopyWithZone:(void *)z {
  (void)z;
  return [[NSMutableSet alloc] initWithArray:[self allObjects]];
}

- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)st
                                  objects:(id *)buf
                                    count:(NSUInteger)len {
  return [_d countByEnumeratingWithState:st objects:buf count:len];
}

@end

@implementation NSMutableSet

+ (id)setWithCapacity:(NSUInteger)n {
  (void)n;
  return [self set];
}

- (id)initWithCapacity:(NSUInteger)n {
  (void)n;
  return [self init];
}

- (void)addObject:(id)o {
  if (o) {
    [_d setObject:o forKey:o];
  }
}

- (void)removeObject:(id)o {
  if (o) {
    [_d removeObjectForKey:o];
  }
}

- (void)removeAllObjects {
  [_d removeAllObjects];
}

- (void)addObjectsFromArray:(id)a {
  for (id o in a) {
    [self addObject:o];
  }
}

- (void)unionSet:(id)s {
  for (id o in s) {
    [self addObject:o];
  }
}

@end
