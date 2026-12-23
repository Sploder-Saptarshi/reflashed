// NSArray and NSMutableArray: one class of our own (FWArray) is behind both.
#include "frameworks.h"

@interface FWArrayEnumerator : NSEnumerator {
@public
  id _arr;
  NSUInteger _i;
  BOOL _rev;
}
@end

@interface FWArray : NSMutableArray {
@public
  id *_o;
  NSUInteger _n, _cap;
  unsigned long _mut;
}
@end

static Class arrayClass(void) {
  static Class c;
  if (!c) {
    c = objc_lookUpClass("FWArray");
  }
  return c;
}

@implementation NSArray

+ (id)alloc {
  return (self == (id)objc_lookUpClass("NSArray") || self == (id)objc_lookUpClass("NSMutableArray"))
             ? [arrayClass() alloc]
             : [super alloc];
}

+ (id)array {
  return [[[self alloc] init] autorelease];
}

+ (id)arrayWithCapacity:(NSUInteger)n {
  (void)n;
  return [self array];
}

+ (id)arrayWithObject:(id)o {
  id a = [self array];
  [a addObject:o];
  return a;
}

+ (id)arrayWithObjects:(id)first, ... {
  id a = [self array];
  va_list ap;
  va_start(ap, first);
  for (id o = first; o; o = va_arg(ap, id)) {
    [a addObject:o];
  }
  va_end(ap);
  return a;
}

- (id)initWithObjects:(id)first, ... {
  self = [self init];
  va_list ap;
  va_start(ap, first);
  for (id o = first; o; o = va_arg(ap, id)) {
    [self addObject:o];
  }
  va_end(ap);
  return self;
}

+ (id)arrayWithObjects:(const id *)objs count:(NSUInteger)n {
  id a = [self array];
  for (NSUInteger i = 0; i < n; i++) {
    [a addObject:objs[i]];
  }
  return a;
}

+ (id)arrayWithArray:(id)src {
  return [[[self alloc] initWithArray:src] autorelease];
}

- (id)initWithArray:(id)src {
  self = [self init];
  for (id o in src) {
    [self addObject:o];
  }
  return self;
}

- (id)initWithObjects:(const id *)objs count:(NSUInteger)n {
  self = [self init];
  for (NSUInteger i = 0; i < n; i++) {
    [self addObject:objs[i]];
  }
  return self;
}

- (id)initWithCapacity:(NSUInteger)n {
  (void)n;
  return [self init];
}

- (NSUInteger)count {
  return 0;
}

- (id)objectAtIndex:(NSUInteger)i {
  (void)i;
  return nil;
}

- (id)objectAtIndexedSubscript:(NSUInteger)i {
  return [self objectAtIndex:i];
}

- (id)firstObject {
  return [self count] ? [self objectAtIndex:0] : nil;
}

- (id)lastObject {
  NSUInteger n = [self count];
  return n ? [self objectAtIndex:n - 1] : nil;
}

- (NSUInteger)indexOfObject:(id)o {
  NSUInteger n = [self count];
  for (NSUInteger i = 0; i < n; i++) {
    if ([[self objectAtIndex:i] isEqual:o]) {
      return i;
    }
  }
  return NSNotFound;
}

- (NSUInteger)indexOfObjectIdenticalTo:(id)o {
  NSUInteger n = [self count];
  for (NSUInteger i = 0; i < n; i++) {
    if ([self objectAtIndex:i] == o) {
      return i;
    }
  }
  return NSNotFound;
}

- (BOOL)containsObject:(id)o {
  return [self indexOfObject:o] != NSNotFound;
}

- (id)objectEnumerator {
  FWArrayEnumerator *e = [[FWArrayEnumerator alloc] init];
  e->_arr = [self retain];
  return [e autorelease];
}

- (id)reverseObjectEnumerator {
  FWArrayEnumerator *e = [[FWArrayEnumerator alloc] init];
  e->_arr = [self retain];
  e->_rev = YES;
  e->_i = [self count];
  return [e autorelease];
}

- (id)componentsJoinedByString:(id)sep {
  id s = [NSMutableString string];
  NSUInteger n = [self count];
  for (NSUInteger i = 0; i < n; i++) {
    if (i) {
      [s appendString:sep];
    }
    [s appendString:[[self objectAtIndex:i] description]];
  }
  return s;
}

- (id)arrayByAddingObject:(id)o {
  id a = [NSMutableArray arrayWithArray:self];
  [a addObject:o];
  return a;
}

- (id)arrayByAddingObjectsFromArray:(id)o {
  id a = [NSMutableArray arrayWithArray:self];
  [a addObjectsFromArray:o];
  return a;
}

- (id)subarrayWithRange:(NSRange)r {
  id a = [NSMutableArray array];
  for (NSUInteger i = 0; i < r.length; i++) {
    [a addObject:[self objectAtIndex:r.location + i]];
  }
  return a;
}

- (id)sortedArrayUsingFunction:(NSInteger (*)(id, id, void *))cmp context:(void *)ctx {
  id a = [NSMutableArray arrayWithArray:self];
  [a sortUsingFunction:cmp context:ctx];
  return a;
}

- (id)sortedArrayUsingSelector:(SEL)s {
  id a = [NSMutableArray arrayWithArray:self];
  [a sortUsingSelector:s];
  return a;
}

- (void)makeObjectsPerformSelector:(SEL)s {
  for (id o in self) {
    [o performSelector:s];
  }
}

- (void)makeObjectsPerformSelector:(SEL)s withObject:(id)x {
  for (id o in self) {
    [o performSelector:s withObject:x];
  }
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [[FWArray alloc] initWithArray:self];
}

- (id)mutableCopyWithZone:(void *)z {
  (void)z;
  return [[FWArray alloc] initWithArray:self];
}

- (BOOL)isEqual:(id)o {
  if (o == self) {
    return YES;
  }
  if (![o isKindOfClass:objc_lookUpClass("NSArray")]) {
    return NO;
  }
  NSUInteger n = [self count];
  if (n != [o count]) {
    return NO;
  }
  for (NSUInteger i = 0; i < n; i++) {
    if (![[self objectAtIndex:i] isEqual:[o objectAtIndex:i]]) {
      return NO;
    }
  }
  return YES;
}

- (BOOL)isEqualToArray:(id)o {
  return [self isEqual:o];
}

- (NSUInteger)hash {
  return [self count];
}

- (id)description {
  return [NSString stringWithFormat:@"(%@)", [self componentsJoinedByString:@", "]];
}

- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)st
                                  objects:(id *)buf
                                    count:(NSUInteger)len {
  NSUInteger n = [self count];
  if (st->state == 0) {
    st->mutationsPtr = (unsigned long *)&st->extra[0];
    st->extra[0] = 0;
  }
  NSUInteger k = 0;
  while (st->state < n && k < len) {
    buf[k++] = [self objectAtIndex:st->state++];
  }
  st->itemsPtr = buf;
  return k;
}

- (BOOL)writeToFile:(id)p atomically:(BOOL)a {
  extern id fw_plist_xml(id);
  return [[fw_plist_xml(self) dataUsingEncoding:4] writeToFile:p atomically:a];
}

@end

@implementation NSMutableArray

+ (id)alloc {
  return self == (id)objc_lookUpClass("NSMutableArray") ? [arrayClass() alloc] : [super alloc];
}

- (void)addObjectsFromArray:(id)a {
  for (id o in a) {
    [self addObject:o];
  }
}

- (void)removeObject:(id)o {
  NSUInteger i;
  while ((i = [self indexOfObject:o]) != NSNotFound) {
    [self removeObjectAtIndex:i];
  }
}

- (void)removeObjectIdenticalTo:(id)o {
  NSUInteger i;
  while ((i = [self indexOfObjectIdenticalTo:o]) != NSNotFound) {
    [self removeObjectAtIndex:i];
  }
}

- (void)removeLastObject {
  NSUInteger n = [self count];
  if (n) {
    [self removeObjectAtIndex:n - 1];
  }
}

- (void)removeAllObjects {
  while ([self count]) {
    [self removeLastObject];
  }
}

- (void)setObject:(id)o atIndexedSubscript:(NSUInteger)i {
  if (i == [self count]) {
    [self addObject:o];
  } else {
    [self replaceObjectAtIndex:i withObject:o];
  }
}

@end

@implementation FWArray

- (void)dealloc {
  for (NSUInteger i = 0; i < _n; i++) {
    [_o[i] release];
  }
  free(_o);
  [super dealloc];
}

- (NSUInteger)count {
  return _n;
}

- (id)objectAtIndex:(NSUInteger)i {
  if (i >= _n) {
    char b[64];
    snprintf(b, 64, "objectAtIndex: %u beyond count %u", i, _n);
    host_objc_unimpl("NSArray", b);
    return nil;
  }
  return _o[i];
}

- (void)insertObject:(id)o atIndex:(NSUInteger)i {
  if (!o) {
    host_objc_unimpl("NSMutableArray", "insert nil");
    return;
  }
  if (_n == _cap) {
    _cap = _cap ? _cap * 2 : 8;
    _o = realloc(_o, _cap * sizeof(id));
  }
  memmove(_o + i + 1, _o + i, (_n - i) * sizeof(id));
  _o[i] = [o retain];
  _n++;
  _mut++;
}

- (void)addObject:(id)o {
  [self insertObject:o atIndex:_n];
}

- (void)removeObjectAtIndex:(NSUInteger)i {
  if (i >= _n) {
    return;
  }
  id o = _o[i];
  memmove(_o + i, _o + i + 1, (_n - i - 1) * sizeof(id));
  _n--;
  _mut++;
  [o release];
}

- (void)replaceObjectAtIndex:(NSUInteger)i withObject:(id)o {
  if (i >= _n) {
    return;
  }
  [o retain];
  [_o[i] release];
  _o[i] = o;
  _mut++;
}

- (void)exchangeObjectAtIndex:(NSUInteger)a withObjectAtIndex:(NSUInteger)b {
  id t = _o[a];
  _o[a] = _o[b];
  _o[b] = t;
  _mut++;
}

- (void)sortUsingFunction:(NSInteger (*)(id, id, void *))cmp context:(void *)ctx {
  for (NSUInteger i = 1; i < _n; i++) {  // stable insertion sort (small arrays in practice)
    id x = _o[i];
    NSUInteger j = i;
    while (j > 0 && cmp(_o[j - 1], x, ctx) > 0) {
      _o[j] = _o[j - 1];
      j--;
    }
    _o[j] = x;
  }
  _mut++;
}

static NSInteger selcmp(id a, id b, void *s) {
  return ((NSInteger(*)(id, SEL, id))objc_msg_lookup(a, (SEL)s))(a, (SEL)s, b);
}

- (void)sortUsingSelector:(SEL)s {
  [self sortUsingFunction:selcmp context:(void *)s];
}

- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)st
                                  objects:(id *)buf
                                    count:(NSUInteger)len {
  (void)buf;
  (void)len;
  if (st->state) {
    return 0;
  }
  st->state = 1;
  st->itemsPtr = _o;
  st->mutationsPtr = &_mut;
  return _n;
}

@end

@implementation FWArrayEnumerator

- (id)nextObject {
  if (_rev) {
    return _i ? [_arr objectAtIndex:--_i] : nil;
  }
  return _i < [_arr count] ? [_arr objectAtIndex:_i++] : nil;
}

- (void)dealloc {
  [_arr release];
  [super dealloc];
}

@end
