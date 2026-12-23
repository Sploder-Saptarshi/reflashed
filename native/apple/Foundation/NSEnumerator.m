#include "frameworks.h"

@implementation NSEnumerator

- (id)nextObject {
  return nil;
}

- (id)allObjects {
  id a = [NSMutableArray array];
  id o;
  while ((o = [self nextObject])) {
    [a addObject:o];
  }
  return a;
}

- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)st
                                  objects:(id *)buf
                                    count:(NSUInteger)len {
  if (st->state == 0) {
    st->mutationsPtr = (unsigned long *)&st->extra[0];
    st->state = 1;
  }
  NSUInteger k = 0;
  id o;
  while (k < len && (o = [self nextObject])) {
    buf[k++] = o;
  }
  st->itemsPtr = buf;
  return k;
}

@end
