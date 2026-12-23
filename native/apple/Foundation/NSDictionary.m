// NSDictionary and NSMutableDictionary: a hash table with open addressing, enumerated in the order of
// insertion.
#include "frameworks.h"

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
