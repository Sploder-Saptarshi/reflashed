// NSNotificationCenter (synchronous delivery, as Apple's default center)
#include "frameworks.h"

@interface NSNotification : NSObject {
@public
  id _name, _obj, _info;
}
@end

@implementation NSNotification

+ (id)notificationWithName:(id)n object:(id)o userInfo:(id)u {
  NSNotification *x = [[self alloc] init];
  x->_name = [n copy];
  x->_obj = [o retain];
  x->_info = [u retain];
  return [x autorelease];
}

+ (id)notificationWithName:(id)n object:(id)o {
  return [self notificationWithName:n object:o userInfo:nil];
}

- (void)dealloc {
  [_name release];
  [_obj release];
  [_info release];
  [super dealloc];
}

- (id)name {
  return _name;
}

- (id)object {
  return _obj;
}

- (id)userInfo {
  return _info;
}

@end

typedef struct {
  id observer;
  SEL sel;
  id name, obj;
  void *block;
} obs_t;

@interface NSNotificationCenter : NSObject {
  obs_t *_o;
  NSUInteger _n, _cap;
}
@end

@implementation NSNotificationCenter

+ (id)defaultCenter {
  static id c;
  if (!c) {
    c = [[self alloc] init];
  }
  return c;
}

- (void)addObserver:(id)o selector:(SEL)s name:(id)n object:(id)obj {
  if (_n == _cap) {
    _cap = _cap ? _cap * 2 : 32;
    _o = realloc(_o, _cap * sizeof(obs_t));
  }
  _o[_n++] = (obs_t){o, s, [n copy], obj, 0};
}

- (id)addObserverForName:(id)n object:(id)obj queue:(id)q usingBlock:(void (^)(id))b {
  (void)q;
  if (_n == _cap) {
    _cap = _cap ? _cap * 2 : 32;
    _o = realloc(_o, _cap * sizeof(obs_t));
  }
  id token = [[NSObject alloc] init];
  _o[_n++] = (obs_t){token, 0, [n copy], obj, _Block_copy(b)};
  return [token autorelease];
}

- (void)removeObserver:(id)o name:(id)n object:(id)obj {
  NSUInteger k = 0;
  for (NSUInteger i = 0; i < _n; i++) {
    BOOL match = _o[i].observer == o && (!n || [_o[i].name isEqual:n]) && (!obj || _o[i].obj == obj);
    if (match) {
      [_o[i].name release];
      if (_o[i].block) {
        _Block_release(_o[i].block);
      }
    } else {
      _o[k++] = _o[i];
    }
  }
  _n = k;
}

- (void)removeObserver:(id)o {
  [self removeObserver:o name:nil object:nil];
}

- (void)postNotification:(id)note {
  NSNotification *nt = note;
  NSUInteger n = _n;
  obs_t *copy = malloc(n * sizeof(obs_t) + 1);
  memcpy(copy, _o, n * sizeof(obs_t));
  for (NSUInteger i = 0; i < n; i++) {
    obs_t *ob = &copy[i];
    if (ob->name && ![ob->name isEqual:nt->_name]) {
      continue;
    }
    if (ob->obj && ob->obj != nt->_obj) {
      continue;
    }
    BOOL still = NO;
    for (NSUInteger j = 0; j < _n; j++) {
      if (_o[j].observer == ob->observer && _o[j].sel == ob->sel && _o[j].block == ob->block) {
        still = YES;
      }
    }
    if (!still) {
      continue;
    }
    if (ob->block) {
      ((void (^)(id))ob->block)(note);
    } else {
      fw_perform(ob->observer, ob->sel, note, nil);
    }
  }
  free(copy);
}

- (void)postNotificationName:(id)n object:(id)o userInfo:(id)u {
  [self postNotification:[NSNotification notificationWithName:n object:o userInfo:u]];
}

- (void)postNotificationName:(id)n object:(id)o {
  [self postNotificationName:n object:o userInfo:nil];
}

@end
