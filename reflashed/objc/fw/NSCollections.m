// NSArray / NSMutableArray, NSDictionary / NSMutableDictionary, NSSet / NSMutableSet, NSEnumerator, fast
// enumeration.
#include "fw.h"

typedef struct {
  unsigned long state;
  id *itemsPtr;
  unsigned long *mutationsPtr;
  unsigned long extra[5];
} NSFastEnumerationState;

@interface NSEnumerator : NSObject
- (id)nextObject;
- (id)allObjects;
@end
@interface FWArrayEnumerator : NSEnumerator {
@public
  id _arr;
  NSUInteger _i;
  BOOL _rev;
}
@end

// ---- arrays: one concrete class backs both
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

// ---- dictionaries: open-addressing hash, insertion order kept for enumeration
@interface FWDict : NSMutableDictionary {
@public
  id *_k, *_v;
  NSUInteger _n, _cap;
  int *_slot;
  NSUInteger _smask;
  unsigned long _mut;
  BOOL _retainKeys;
}
- (id)fwRetainKeys;
@end

static Class dictClass(void) {
  static Class c;
  if (!c) {
    c = objc_lookUpClass("FWDict");
  }
  return c;
}

@implementation NSDictionary

+ (id)alloc {
  return (self == (id)objc_lookUpClass("NSDictionary") || self == (id)objc_lookUpClass("NSMutableDictionary"))
             ? [dictClass() alloc]
             : [super alloc];
}

+ (id)dictionary {
  return [[[self alloc] init] autorelease];
}

+ (id)dictionaryWithCapacity:(NSUInteger)n {
  (void)n;
  return [self dictionary];
}

+ (id)dictionaryWithObject:(id)o forKey:(id)k {
  id d = [self dictionary];
  [d setObject:o forKey:k];
  return d;
}

+ (id)dictionaryWithObjects:(id)objs forKeys:(id)keys {
  id d = [self dictionary];
  NSUInteger n = [objs count];
  for (NSUInteger i = 0; i < n; i++) {
    [d setObject:[objs objectAtIndex:i] forKey:[keys objectAtIndex:i]];
  }
  return d;
}

+ (id)dictionaryWithObjects:(const id *)objs forKeys:(const id *)keys count:(NSUInteger)n {
  id d = [self dictionary];
  for (NSUInteger i = 0; i < n; i++) {
    [d setObject:objs[i] forKey:keys[i]];
  }
  return d;
}

+ (id)dictionaryWithObjectsAndKeys:(id)first, ... {
  id d = [self dictionary];
  va_list ap;
  va_start(ap, first);
  for (id o = first; o; o = va_arg(ap, id)) {
    id k = va_arg(ap, id);
    [d setObject:o forKey:k];
  }
  va_end(ap);
  return d;
}

- (id)initWithObjectsAndKeys:(id)first, ... {
  self = [self init];
  va_list ap;
  va_start(ap, first);
  for (id o = first; o; o = va_arg(ap, id)) {
    id k = va_arg(ap, id);
    [self setObject:o forKey:k];
  }
  va_end(ap);
  return self;
}

+ (id)dictionaryWithDictionary:(id)src {
  id d = [self dictionary];
  [d addEntriesFromDictionary:src];
  return d;
}

+ (id)dictionaryWithContentsOfFile:(id)path {
  extern id fw_plist_read_file(id);
  id r = fw_plist_read_file(path);
  return [r isKindOfClass:objc_lookUpClass("NSDictionary")] ? r : nil;
}

- (id)initWithDictionary:(id)src {
  self = [self init];
  [self addEntriesFromDictionary:src];
  return self;
}

- (id)initWithObjects:(const id *)objs forKeys:(const id *)keys count:(NSUInteger)n {
  self = [self init];
  for (NSUInteger i = 0; i < n; i++) {
    [self setObject:objs[i] forKey:keys[i]];
  }
  return self;
}

- (id)initWithCapacity:(NSUInteger)n {
  (void)n;
  return [self init];
}

- (id)objectForKeyedSubscript:(id)k {
  return [self objectForKey:k];
}

- (id)valueForKey:(id)k {
  return [self objectForKey:k];
}

- (id)objectsForKeys:(id)keys notFoundMarker:(id)m {
  id a = [NSMutableArray array];
  for (id k in keys) {
    id v = [self objectForKey:k];
    [a addObject:v ? v : m];
  }
  return a;
}

- (id)copyWithZone:(void *)z {
  (void)z;
  return [[dictClass() alloc] initWithDictionary:self];
}

- (id)mutableCopyWithZone:(void *)z {
  (void)z;
  return [[dictClass() alloc] initWithDictionary:self];
}

- (id)description {
  id s = [NSMutableString stringWithString:@"{"];
  for (id k in [self allKeys]) {
    [s appendFormat:@" %@ = %@;", k, [self objectForKey:k]];
  }
  [s appendString:@" }"];
  return s;
}

- (BOOL)writeToFile:(id)p atomically:(BOOL)a {
  extern id fw_plist_xml(id);
  return [[fw_plist_xml(self) dataUsingEncoding:4] writeToFile:p atomically:a];
}

@end

@implementation NSMutableDictionary

+ (id)alloc {
  return self == (id)objc_lookUpClass("NSMutableDictionary") ? [dictClass() alloc] : [super alloc];
}

- (void)addEntriesFromDictionary:(id)src {
  for (id k in [src allKeys]) {
    [self setObject:[src objectForKey:k] forKey:k];
  }
}

- (void)setObject:(id)o forKeyedSubscript:(id)k {
  if (o) {
    [self setObject:o forKey:k];
  } else {
    [self removeObjectForKey:k];
  }
}

- (void)setValue:(id)o forKey:(id)k {
  [self setObject:o forKeyedSubscript:k];
}

- (void)removeAllObjects {
  for (id k in [self allKeys]) {
    [self removeObjectForKey:k];
  }
}

- (void)removeObjectsForKeys:(id)keys {
  for (id k in keys) {
    [self removeObjectForKey:k];
  }
}

@end

@implementation FWDict

static void rehash(FWDict *d) {
  free(d->_slot);
  d->_smask = 15;
  while (d->_smask + 1 < d->_n * 2 + 8) {
    d->_smask = d->_smask * 2 + 1;
  }
  d->_slot = malloc((d->_smask + 1) * sizeof(int));
  memset(d->_slot, 0xff, (d->_smask + 1) * sizeof(int));
  for (NSUInteger i = 0; i < d->_n; i++) {
    NSUInteger h = [d->_k[i] hash] & d -> _smask;
    while (d->_slot[h] >= 0) {
      h = (h + 1) & d->_smask;
    }
    d->_slot[h] = (int)i;
  }
}

static long findKey(FWDict *d, id k) {
  if (!d->_slot) {
    return -1;
  }
  NSUInteger h = [k hash] & d -> _smask;
  while (d->_slot[h] != -1) {
    int i = d->_slot[h];
    if (i >= 0 && (d->_k[i] == k || [d->_k[i] isEqual:k])) {
      return i;
    }
    h = (h + 1) & d->_smask;
  }
  return -1;
}

// sets keep their members as keys: retained, not copied (NSSet only retains; members need not be NSCopying)
- (id)fwRetainKeys {
  _retainKeys = YES;
  return self;
}

- (void)dealloc {
  for (NSUInteger i = 0; i < _n; i++) {
    [_k[i] release];
    [_v[i] release];
  }
  free(_k);
  free(_v);
  free(_slot);
  [super dealloc];
}

- (NSUInteger)count {
  return _n;
}

- (id)objectForKey:(id)k {
  if (!k) {
    return nil;
  }
  long i = findKey(self, k);
  return i < 0 ? nil : _v[i];
}

- (void)setObject:(id)o forKey:(id)k {
  if (!o || !k) {
    host_objc_unimpl("NSMutableDictionary", "setObject:forKey: with nil");
    return;
  }
  long i = findKey(self, k);
  if (i >= 0) {
    [o retain];
    [_v[i] release];
    _v[i] = o;
    _mut++;
    return;
  }
  if (_n == _cap) {
    _cap = _cap ? _cap * 2 : 8;
    _k = realloc(_k, _cap * sizeof(id));
    _v = realloc(_v, _cap * sizeof(id));
  }
  _k[_n] = _retainKeys ? [k retain] : [k copy];
  _v[_n] = [o retain];
  _n++;
  _mut++;
  if (!_slot || _n * 2 > _smask) {
    rehash(self);
  } else {
    NSUInteger h = [_k[_n - 1] hash] & _smask;
    while (_slot[h] >= 0) {
      h = (h + 1) & _smask;
    }
    _slot[h] = (int)(_n - 1);
  }
}

- (void)removeObjectForKey:(id)k {
  long i = findKey(self, k);
  if (i < 0) {
    return;
  }
  id ok = _k[i], ov = _v[i];
  memmove(_k + i, _k + i + 1, (_n - i - 1) * sizeof(id));
  memmove(_v + i, _v + i + 1, (_n - i - 1) * sizeof(id));
  _n--;
  _mut++;
  rehash(self);
  [ok release];
  [ov release];
}

- (id)allKeys {
  return [NSArray arrayWithObjects:_k count:_n];
}

- (id)allValues {
  return [NSArray arrayWithObjects:_v count:_n];
}

- (id)keyEnumerator {
  return [[self allKeys] objectEnumerator];
}

- (id)objectEnumerator {
  return [[self allValues] objectEnumerator];
}

- (id)allKeysForObject:(id)o {
  id a = [NSMutableArray array];
  for (NSUInteger i = 0; i < _n; i++) {
    if ([_v[i] isEqual:o]) {
      [a addObject:_k[i]];
    }
  }
  return a;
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
  st->itemsPtr = _k;
  st->mutationsPtr = &_mut;
  return _n;
}

@end

// ---- sets (dictionary-backed)
@interface NSSet : NSObject {
@public
  id _d;
}
@end
@interface NSMutableSet : NSSet
@end
@implementation NSSet

- (id)init {
  _d = [[[NSMutableDictionary alloc] init] fwRetainKeys];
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
