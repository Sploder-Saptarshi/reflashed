// Key-value coding: accessors first (scalars boxed and unboxed by the type encoding of the method), then
// instance variables.
#include "frameworks.h"

const char *objc_method_types(Class c, SEL sel);

typedef struct {
  int32_t *offset;
  const char *name, *type;
  uint32_t align_log2, size;
} *FWIvar;

FWIvar class_getInstanceVariable(Class c, const char *name);

// k-th type in an encoding ("v12@0:4@8"), skipping offsets and qualifiers
static const char *argType(const char *t, int k) {
  for (int i = 0; *t; i++) {
    while (*t == 'r' || *t == 'n' || *t == 'N' || *t == 'o' || *t == 'O' || *t == 'R' || *t == 'V') {
      t++;
    }
    if (i == k) {
      return t;
    }
    if (*t == '{' || *t == '(' || *t == '[') {
      char o = *t, c = o == '{' ? '}' : o == '(' ? ')' : ']';
      int d = 0;
      do {
        if (*t == o) {
          d++;
        } else if (*t == c) {
          d--;
        }
        t++;
      } while (*t && d);
    } else if (*t == '^') {
      t++;
      continue;
    } else {
      t++;
    }
    while (*t >= '0' && *t <= '9') {
      t++;
    }
  }
  return "@";
}

static id box(const char *t, const void *p) {
  Class N = objc_lookUpClass("NSNumber"), V = objc_lookUpClass("NSValue");
  switch (*t) {
  case '@':
  case '#': return *(id *)p;
  case 'c':
  case 'B': return [N numberWithBool:*(const signed char *)p != 0];
  case 'C': return [N numberWithUnsignedInt:*(const unsigned char *)p];
  case 's': return [N numberWithInt:*(const short *)p];
  case 'S': return [N numberWithUnsignedInt:*(const unsigned short *)p];
  case 'i':
  case 'l': return [N numberWithInt:*(const int *)p];
  case 'I':
  case 'L': return [N numberWithUnsignedInt:*(const unsigned *)p];
  case 'q': return [N numberWithLongLong:*(const long long *)p];
  case 'Q': return [N numberWithUnsignedLongLong:*(const unsigned long long *)p];
  case 'f': return [N numberWithFloat:*(const float *)p];
  case 'd': return [N numberWithDouble:*(const double *)p];
  case '{':
    if (!strncmp(t, "{CGRect", 7)) {
      return [V valueWithCGRect:*(const CGRect *)p];
    }
    if (!strncmp(t, "{CGPoint", 8)) {
      return [V valueWithCGPoint:*(const CGPoint *)p];
    }
    if (!strncmp(t, "{CGSize", 7)) {
      return [V valueWithCGSize:*(const CGSize *)p];
    }
  }
  return nil;
}

// returns the size written, 0 if the type is not handled
static int unbox(const char *t, id v, void *p) {
  switch (*t) {
  case '@':
  case '#': *(id *)p = v; return 4;
  case 'c':
  case 'B':
  case 'C': *(signed char *)p = (signed char)[v intValue]; return 1;
  case 's':
  case 'S': *(short *)p = (short)[v intValue]; return 2;
  case 'i':
  case 'l':
  case 'I':
  case 'L': *(int *)p = [v intValue]; return 4;
  case 'q':
  case 'Q': *(long long *)p = [v longLongValue]; return 8;
  case 'f': *(float *)p = [v floatValue]; return 4;
  case 'd': *(double *)p = [v doubleValue]; return 8;
  case '{':
    if (!strncmp(t, "{CGRect", 7)) {
      *(CGRect *)p = [v CGRectValue];
      return 16;
    }
    if (!strncmp(t, "{CGPoint", 8)) {
      *(CGPoint *)p = [v CGPointValue];
      return 8;
    }
    if (!strncmp(t, "{CGSize", 7)) {
      *(CGSize *)p = [v CGSizeValue];
      return 8;
    }
  }
  return 0;
}

@implementation NSObject (KVC)

- (id)valueForKey:(id)key {
  const char *k = fw_utf8(key);
  Class c = object_getClass(self);
  const char *names[3] = {k, 0, 0};
  char isk[128];
  snprintf(isk, sizeof isk, "is%c%s", k[0] >= 'a' && k[0] <= 'z' ? k[0] - 32 : k[0], k + 1);
  names[1] = isk;
  for (int i = 0; names[i]; i++) {
    SEL s = sel_registerName(names[i]);
    const char *ty = objc_method_types(c, s);
    if (!ty) {
      continue;
    }
    const char *r = argType(ty, 0);
    switch (*r) {
    case '@':
    case '#': return ((id(*)(id, SEL))objc_msg_lookup(self, s))(self, s);
    case 'c':
    case 'B':
    case 'C': {
      signed char x = ((signed char (*)(id, SEL))objc_msg_lookup(self, s))(self, s);
      return box(r, &x);
    }
    case 's':
    case 'S':
    case 'i':
    case 'l':
    case 'I':
    case 'L': {
      int x = ((int (*)(id, SEL))objc_msg_lookup(self, s))(self, s);
      return box(r, &x);
    }
    case 'q':
    case 'Q': {
      long long x = ((long long (*)(id, SEL))objc_msg_lookup(self, s))(self, s);
      return box(r, &x);
    }
    case 'f': {
      float x = ((float (*)(id, SEL))objc_msg_lookup(self, s))(self, s);
      return box(r, &x);
    }
    case 'd': {
      double x = ((double (*)(id, SEL))objc_msg_lookup(self, s))(self, s);
      return box(r, &x);
    }
    case '{':
      if (!strncmp(r, "{CGRect", 7)) {
        CGRect x = ((CGRect(*)(id, SEL))objc_msg_lookup(self, s))(self, s);
        return box(r, &x);
      }
      if (!strncmp(r, "{CGPoint", 8)) {
        CGPoint x = ((CGPoint(*)(id, SEL))objc_msg_lookup(self, s))(self, s);
        return box(r, &x);
      }
      if (!strncmp(r, "{CGSize", 7)) {
        CGSize x = ((CGSize(*)(id, SEL))objc_msg_lookup(self, s))(self, s);
        return box(r, &x);
      }
    }
  }
  char u[128];
  snprintf(u, sizeof u, "_%s", k);
  FWIvar v = class_getInstanceVariable(c, u);
  if (!v) {
    v = class_getInstanceVariable(c, k);
  }
  if (v) {
    return box(v->type, (char *)self + *v->offset);
  }
  return [self valueForUndefinedKey:key];
}

- (void)setValue:(id)val forKey:(id)key {
  const char *k = fw_utf8(key);
  Class c = object_getClass(self);
  char sn[128];
  snprintf(sn, sizeof sn, "set%c%s:", k[0] >= 'a' && k[0] <= 'z' ? k[0] - 32 : k[0], k + 1);
  SEL s = sel_registerName(sn);
  const char *ty = objc_method_types(c, s);
  if (ty) {
    const char *a = argType(ty, 3);  // return, self, _cmd, value
    IMP f = objc_msg_lookup(self, s);
    switch (*a) {
    case '@':
    case '#': ((void (*)(id, SEL, id))f)(self, s, val); return;
    case 'c':
    case 'B':
    case 'C': ((void (*)(id, SEL, signed char))f)(self, s, (signed char)[val intValue]); return;
    case 's':
    case 'S':
    case 'i':
    case 'l':
    case 'I':
    case 'L': ((void (*)(id, SEL, int))f)(self, s, [val intValue]); return;
    case 'q':
    case 'Q': ((void (*)(id, SEL, long long))f)(self, s, [val longLongValue]); return;
    case 'f': ((void (*)(id, SEL, float))f)(self, s, [val floatValue]); return;
    case 'd': ((void (*)(id, SEL, double))f)(self, s, [val doubleValue]); return;
    case '{':
      if (!strncmp(a, "{CGRect", 7)) {
        ((void (*)(id, SEL, CGRect))f)(self, s, [val CGRectValue]);
        return;
      }
      if (!strncmp(a, "{CGPoint", 8)) {
        ((void (*)(id, SEL, CGPoint))f)(self, s, [val CGPointValue]);
        return;
      }
      if (!strncmp(a, "{CGSize", 7)) {
        ((void (*)(id, SEL, CGSize))f)(self, s, [val CGSizeValue]);
        return;
      }
    }
  }
  char u[128];
  snprintf(u, sizeof u, "_%s", k);
  FWIvar v = class_getInstanceVariable(c, u);
  if (!v) {
    v = class_getInstanceVariable(c, k);
  }
  if (v) {
    char *p = (char *)self + *v->offset;
    if (*v->type == '@') {
      [val retain];
      [*(id *)p release];
      *(id *)p = val;
    } else {
      unbox(v->type, val, p);
    }
    return;
  }
  [self setValue:val forUndefinedKey:key];
}

- (id)valueForUndefinedKey:(id)key {
  NSLog(@"[%s valueForUndefinedKey:%@]: this class is not key value coding-compliant",
        class_getName(object_getClass(self)), key);
  return nil;
}

- (void)setValue:(id)v forUndefinedKey:(id)key {
  (void)v;
  NSLog(@"[%s setValue:forUndefinedKey:%@]: this class is not key value coding-compliant",
        class_getName(object_getClass(self)), key);
}

- (id)valueForKeyPath:(id)path {
  id o = self;
  for (id k in [path componentsSeparatedByString:@"."]) {
    o = [o valueForKey:k];
  }
  return o;
}

- (void)setValue:(id)v forKeyPath:(id)path {
  id ks = [path componentsSeparatedByString:@"."];
  id o = self;
  for (NSUInteger i = 0; i + 1 < [ks count]; i++) {
    o = [o valueForKey:[ks objectAtIndex:i]];
  }
  [o setValue:v forKey:[ks lastObject]];
}

- (void)setValuesForKeysWithDictionary:(id)d {
  for (id k in d) {
    [self setValue:[d objectForKey:k] forKey:k];
  }
}

@end
