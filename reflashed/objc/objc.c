// Objective-C runtime for AIR's iOS code on wasm (Apple non-fragile ABI metadata, as clang emits it for
// armv7; 32-bit pointers, same layout on wasm32). Works with reflashed/retarget/passes/ObjcLower.cpp, which
// turns objc_msgSend into objc_msg_lookup + a typed indirect call and registers each module's classes.
#include <stdint.h>
#include <stddef.h>

size_t strlen(const char *);
int strcmp(const char *, const char *);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
void *memmove(void *, const void *, size_t);

void *malloc(size_t);
void *calloc(size_t, size_t);
void free(void *);
void *realloc(void *, size_t);
void host_objc_unrecognized(const char *cls, const char *sel, int meta);
void host_log(const char *s, int n);

typedef void *id;
typedef const char *SEL;
typedef void (*IMP)(void);

typedef struct {
  const char *name, *types;
  IMP imp;
} method_t;

typedef struct {
  uint32_t entsize, count;
  method_t m[];
} method_list;

typedef struct {
  int32_t *offset;
  const char *name, *type;
  uint32_t align_log2, size;
} ivar_t;

typedef struct {
  uint32_t entsize, count;
  ivar_t v[];
} ivar_list;

typedef struct {
  const char *name, *attrs;
} prop_t;

typedef struct {
  uint32_t entsize, count;
  prop_t p[];
} prop_list;

typedef struct {
  uint32_t flags, instanceStart, instanceSize;
  const uint8_t *ivarLayout;
  const char *name;
  method_list *methods;
  void *protocols;
  ivar_list *ivars;
  const uint8_t *weakIvarLayout;
  prop_list *props;
} class_ro;

typedef struct objc_class {
  struct objc_class *isa, *superclass;
  void *cache, *vtable;
  class_ro *ro;
} objc_class;

typedef objc_class *Class;

typedef struct {
  const char *name;
  Class cls;
  method_list *inst, *meta;
  void *protocols, *props;
} category_t;

struct objc_super {
  id receiver;
  Class cls;
};

#define RO_META 1
#define MAXCAT 16

// per-class runtime state, reached through class_t.cache once the class is set up
typedef struct cinfo {
  uint32_t magic;
  Class cls, nonmeta;
  int realized, initialized;
  uint32_t size;
  int ncat;
  method_list *cats[MAXCAT];
  uint32_t cmask;

  struct {
    SEL s;
    IMP i;
  } *cache;

  uint32_t cused;
} cinfo;

#define CMAGIC 0x6f626a63u

char _objc_empty_cache[16];
void *_objc_empty_vtable[4];

static Class *classes;
static int nclasses, capclasses;
static category_t **pending;
static int npending, cappending;

static void push(void ***arr, int *n, int *cap, void *v) {
  if (*n == *cap) {
    *cap = *cap ? *cap * 2 : 256;
    *arr = realloc(*arr, *cap * sizeof(void *));
  }
  (*arr)[(*n)++] = v;
}

static cinfo *info(Class c) {
  cinfo *ci = (cinfo *)c->cache;
  if (ci && ci != (cinfo *)_objc_empty_cache && ci->magic == CMAGIC) {
    return ci;
  }
  ci = calloc(1, sizeof(cinfo));
  ci->magic = CMAGIC;
  ci->cls = c;
  ci->cmask = 15;
  ci->cache = calloc(16, sizeof(*ci->cache));
  c->cache = ci;
  return ci;
}

static void flush(Class c) {
  cinfo *ci = info(c);
  memset(ci->cache, 0, (ci->cmask + 1) * sizeof(*ci->cache));
  ci->cused = 0;
}

static void flush_all(void) {
  for (int i = 0; i < nclasses; i++) {
    flush(classes[i]);
    flush(classes[i]->isa);
  }
}

static int is_meta(Class c) {
  return c->ro && (c->ro->flags & RO_META);
}

static void attach(Class c, method_list *ml) {
  if (!ml) {
    return;
  }
  cinfo *ci = info(c);
  if (ci->ncat < MAXCAT) {
    ci->cats[ci->ncat++] = ml;
  }
  flush_all();
}

static void attach_pending(Class c) {
  for (int i = 0; i < npending; i++) {
    category_t *k = pending[i];
    if (k && k->cls == c) {
      attach(c, k->inst);
      attach(c->isa, k->meta);
      pending[i] = 0;
    }
  }
}

static void realize(Class c) {
  if (!c) {
    return;
  }
  cinfo *ci = info(c);
  if (ci->realized) {
    return;
  }
  ci->realized = 1;
  Class s = c->superclass;
  if (s) {
    realize(s);
  }
  class_ro *ro = c->ro;
  uint32_t size = ro->instanceSize;
  if (s && !is_meta(c)) {
    uint32_t ss = info(s)->size;
    if (ss > ro->instanceStart) {  // superclass grew (ours differs from Apple's): slide the ivars
      uint32_t al = 1;
      if (ro->ivars) {
        for (uint32_t k = 0; k < ro->ivars->count; k++) {
          ivar_t *v = (ivar_t *)((char *)ro->ivars->v + k * ro->ivars->entsize);
          uint32_t a = 1u << (v->align_log2 == 0xffffffffu ? 2 : v->align_log2);
          if (a > al) {
            al = a;
          }
        }
      }
      uint32_t d = ss - ro->instanceStart;
      d = (d + al - 1) & ~(al - 1);
      if (ro->ivars) {
        for (uint32_t k = 0; k < ro->ivars->count; k++) {
          ivar_t *v = (ivar_t *)((char *)ro->ivars->v + k * ro->ivars->entsize);
          if (v->offset) {
            *v->offset += d;
          }
        }
      }
      size += d;
    }
  }
  ci->size = size;
  if (!is_meta(c)) {
    attach_pending(c);
    info(c->isa)->nonmeta = c;
    realize(c->isa);
  }
}

static IMP find(method_list *ml, SEL sel, int bystr) {
  if (!ml) {
    return 0;
  }
  for (uint32_t i = 0; i < ml->count; i++) {
    method_t *m = (method_t *)((char *)ml->m + i * (ml->entsize & ~3u));
    if (m->name == sel || (bystr && !strcmp(m->name, sel))) {
      return m->imp;
    }
  }
  return 0;
}

static IMP slow(Class c, SEL sel, int bystr) {
  for (Class k = c; k; k = k->superclass) {
    realize(k);
    cinfo *ci = info(k);
    for (int j = ci->ncat - 1; j >= 0; j--) {
      IMP i = find(ci->cats[j], sel, bystr);
      if (i) {
        return i;
      }
    }
    IMP i = find(k->ro->methods, sel, bystr);
    if (i) {
      return i;
    }
  }
  return 0;
}

static void initialize(Class c);

int objc_trace; /* set by the host: log each class/selector pair the first time it is sent */
int snprintf(char *, unsigned long, const char *, ...);

static IMP lookup(Class c, SEL sel) {
  cinfo *ci = info(c);
  if (!ci->realized) {
    realize(c);
  }
  if (!ci->initialized) {
    initialize(is_meta(c) ? ci->nonmeta : c);
  }
  uint32_t h = ((uint32_t)(uintptr_t)sel >> 2) & ci->cmask;
  for (;;) {
    if (ci->cache[h].s == sel) {
      return ci->cache[h].i;
    }
    if (!ci->cache[h].s) {
      break;
    }
    h = (h + 1) & ci->cmask;
  }
  IMP i = slow(c, sel, 0);
  // a selector made at run time (sel_registerName) can have another address
  if (!i) {
    i = slow(c, sel, 1);
  }
  if (!i) {
    host_objc_unrecognized(c->ro->name, sel, is_meta(c));
    return 0;
  }
  if (ci->cused * 4 >= (ci->cmask + 1) * 3) {  // grow
    uint32_t n = (ci->cmask + 1) * 2;
    void *old = ci->cache;
    uint32_t om = ci->cmask;
    ci->cache = calloc(n, sizeof(*ci->cache));
    ci->cmask = n - 1;
    ci->cused = 0;
    for (uint32_t k = 0; k <= om; k++) {
      SEL s = ((__typeof__(ci->cache))old)[k].s;
      if (!s) {
        continue;
      }
      uint32_t g = ((uint32_t)(uintptr_t)s >> 2) & ci->cmask;
      while (ci->cache[g].s) {
        g = (g + 1) & ci->cmask;
      }
      ci->cache[g] = ((__typeof__(ci->cache))old)[k];
      ci->cused++;
    }
    free(old);
    h = ((uint32_t)(uintptr_t)sel >> 2) & ci->cmask;
    while (ci->cache[h].s) {
      h = (h + 1) & ci->cmask;
    }
  }
  ci->cache[h].s = sel;
  ci->cache[h].i = i;
  ci->cused++;
  if (objc_trace) {
    char b[256];
    int n = snprintf(b, sizeof b, "[trace] %c[%s %s]", is_meta(c) ? '+' : '-', c->ro->name, sel);
    host_log(b, n);
  }
  return i;
}

SEL sel_registerName(const char *s);

static void initialize(Class c) {
  if (!c) {
    return;
  }
  cinfo *ci = info(c), *mi = info(c->isa);
  if (ci->initialized) {
    return;
  }
  ci->initialized = mi->initialized = 1;  // set first: +initialize itself sends messages
  if (c->superclass) {
    initialize(c->superclass);
  }
  // +initialize runs only if this class (or a category on it) implements it, not inherited
  SEL s = sel_registerName("initialize");
  cinfo *m = info(c->isa);
  IMP i = 0;
  for (int j = m->ncat - 1; j >= 0 && !i; j--) {
    i = find(m->cats[j], s, 1);
  }
  if (!i) {
    i = find(c->isa->ro->methods, s, 1);
  }
  if (i) {
    ((void (*)(id, SEL))i)((id)c, s);
  }
}

// a nil receiver never reaches the IMP: the call site selects its zero-returning function instead
int snprintf(char *, unsigned long, const char *, ...);
const char *sel_getName(SEL s);
const char *class_getName(Class c);
// last lookups, for objc_debug_last
static Class dbg_cls[8];
static SEL dbg_sel[8];
static unsigned dbg_n;
extern int objc_trace;

IMP objc_msg_lookup(id obj, SEL sel) {
  if (obj) {
    dbg_cls[dbg_n & 7] = *(Class *)obj;
    dbg_sel[dbg_n++ & 7] = sel;
  }
  if (objc_trace == 2 && obj) {
    char b[256];
    Class c = *(Class *)obj;
    int n = snprintf(b, sizeof b, "[send] %c[%s %s]", is_meta(c) ? '+' : '-', c->ro->name, sel);
    host_log(b, n);
  } /* every send */
  return obj ? lookup(*(Class *)obj, sel) : 0;
}

void objc_debug_last(void) {  // the host calls this after a trap to say which messages were sent last
  char b[256];
  for (unsigned i = dbg_n > 8 ? dbg_n - 8 : 0; i < dbg_n; i++) {
    int n = snprintf(b, sizeof b, "  [%s %s]", dbg_cls[i & 7] ? class_getName(dbg_cls[i & 7]) : "?",
                     sel_getName(dbg_sel[i & 7]));
    host_log(b, n);
  }
}

IMP objc_msg_lookup_super2(struct objc_super *sup, SEL sel) {
  Class c = sup->cls->superclass;
  if (!c) {
    return 0;
  }
  return lookup(c, sel);
}

// ---- registration
static struct {
  const char *s;
} *selnames;

static int nselnames, capselnames;

static void add_selnames(method_list *ml) {
  if (!ml) {
    return;
  }
  for (uint32_t i = 0; i < ml->count; i++) {
    method_t *m = (method_t *)((char *)ml->m + i * (ml->entsize & ~3u));
    push((void ***)&selnames, &nselnames, &capselnames, (void *)m->name);
  }
}

static Class *loads;
static int nloads, caploads;

void objc_register_module(Class *cl, int ncl, category_t **ca, int nca, Class *nl, int nnl, category_t **nc,
                          int nnc) {
  for (int i = 0; i < ncl; i++) {
    push((void ***)&classes, &nclasses, &capclasses, cl[i]);
    add_selnames(cl[i]->ro->methods);
    add_selnames(cl[i]->isa->ro->methods);
  }
  for (int i = 0; i < nnl; i++) {
    push((void ***)&loads, &nloads, &caploads, nl[i]);
  }
  for (int i = 0; i < nca; i++) {
    add_selnames(ca[i]->inst);
    add_selnames(ca[i]->meta);
    if (info(ca[i]->cls)->realized) {
      attach(ca[i]->cls, ca[i]->inst);
      attach(ca[i]->cls->isa, ca[i]->meta);
    } else {
      push((void ***)&pending, &npending, &cappending, ca[i]);
    }
  }
  (void)nc;
  (void)nnc;
}

// +load for classes that implement it (called once, after all modules registered)
void objc_run_loads(void) {
  SEL s = sel_registerName("load");
  for (int i = 0; i < nloads; i++) {
    realize(loads[i]);
    IMP m = find(loads[i]->isa->ro->methods, s, 1);
    if (m) {
      ((void (*)(id, SEL))m)((id)loads[i], s);
    }
  }
  nloads = 0;
}

// ---- selectors and classes by name
typedef struct {
  const char *k;
  void *v;
} kv;

static kv *seltab;
static uint32_t selmask, selused;

static uint32_t strhash(const char *s) {
  uint32_t h = 2166136261u;
  while (*s) {
    h ^= (uint8_t)*s++;
    h *= 16777619u;
  }
  return h;
}

SEL sel_registerName(const char *s) {
  if (!seltab) {
    selmask = 1023;
    seltab = calloc(selmask + 1, sizeof(kv));
  }
  uint32_t h = strhash(s) & selmask;
  while (seltab[h].k) {
    if (!strcmp(seltab[h].k, s)) {
      return seltab[h].v;
    }
    h = (h + 1) & selmask;
  }
  const char *p = 0;
  for (int i = 0; i < nselnames; i++) {
    if (!strcmp(selnames[i].s, s)) {
      p = selnames[i].s;
      break;
    }
  }
  if (!p) {
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    memcpy(d, s, n);
    p = d;
  }
  if (selused * 2 >= selmask) {
    kv *old = seltab;
    uint32_t om = selmask;
    selmask = selmask * 2 + 1;
    seltab = calloc(selmask + 1, sizeof(kv));
    selused = 0;
    for (uint32_t k = 0; k <= om; k++) {
      if (old[k].k) {
        uint32_t g = strhash(old[k].k) & selmask;
        while (seltab[g].k) {
          g = (g + 1) & selmask;
        }
        seltab[g] = old[k];
        selused++;
      }
    }
    free(old);
    h = strhash(s) & selmask;
    while (seltab[h].k) {
      h = (h + 1) & selmask;
    }
  }
  seltab[h].k = p;
  seltab[h].v = (void *)p;
  selused++;
  return p;
}

SEL sel_getUid(const char *s) {
  return sel_registerName(s);
}

const char *sel_getName(SEL s) {
  return s;
}

int sel_isEqual(SEL a, SEL b) {
  return a == b || !strcmp(a, b);
}

Class objc_lookUpClass(const char *name) {
  for (int i = 0; i < nclasses; i++) {
    if (!strcmp(classes[i]->ro->name, name)) {
      realize(classes[i]);
      return classes[i];
    }
  }
  return 0;
}

Class objc_getClass(const char *name) {
  return objc_lookUpClass(name);
}

Class objc_getMetaClass(const char *name) {
  Class c = objc_lookUpClass(name);
  return c ? c->isa : 0;
}

// ---- introspection used by Foundation
Class object_getClass(id o) {
  return o ? *(Class *)o : 0;
}

Class class_getSuperclass(Class c) {
  return c ? c->superclass : 0;
}

const char *class_getName(Class c) {
  return c ? c->ro->name : "nil";
}

int class_isMetaClass(Class c) {
  return c && is_meta(c);
}

size_t class_getInstanceSize(Class c) {
  realize(c);
  return info(c)->size;
}

int class_respondsToSelector(Class c, SEL s) {
  realize(c);
  return slow(c, s, 0) || slow(c, s, 1);
}

IMP class_getMethodImplementation(Class c, SEL s) {
  return lookup(c, s);
}

int class_isSubclass(Class c, Class of) {
  for (; c; c = c->superclass) {
    if (c == of) {
      return 1;
    }
  }
  return 0;
}

id class_createInstance(Class c, size_t extra) {
  realize(c);
  initialize(c);
  id o = calloc(1, info(c)->size + extra);
  *(Class *)o = c;
  return o;
}

void object_dispose(id o) {
  free(o);
}

// ---- retain counts (side table; Apple keeps them outside the object too)
typedef struct {
  id o;
  int32_t n;
} rc_t;

static rc_t *rct;
static uint32_t rcmask, rcused;

static rc_t *rcslot(id o, int make) {
  if (!rct) {
    rcmask = 4095;
    rct = calloc(rcmask + 1, sizeof(rc_t));
  }
  uint32_t h = ((uint32_t)(uintptr_t)o * 2654435761u) & rcmask;
  while (rct[h].o && rct[h].o != o) {
    h = (h + 1) & rcmask;
  }
  if (rct[h].o || !make) {
    return rct[h].o ? &rct[h] : 0;
  }
  if (rcused * 2 >= rcmask) {
    rc_t *old = rct;
    uint32_t om = rcmask;
    rcmask = rcmask * 2 + 1;
    rct = calloc(rcmask + 1, sizeof(rc_t));
    rcused = 0;
    for (uint32_t k = 0; k <= om; k++) {
      if (old[k].o && old[k].n) {
        rc_t *s = rcslot(old[k].o, 1);
        s->n = old[k].n;
      }
    }
    free(old);
    return rcslot(o, 1);
  }
  rct[h].o = o;
  rcused++;
  return &rct[h];
}

// extra references beyond the first (0 = retain count 1)
void _objc_rootRetain(id o) {
  rcslot(o, 1)->n++;
}

int _objc_rootRelease(id o) {  // 1 when the object should be deallocated
  rc_t *s = rcslot(o, 0);
  // tombstone keeps probing intact
  if (!s || s->n == 0) {
    if (s) {
      s->o = (id)1;
      s->n = 0;
    }
    return 1;
  }
  s->n--;
  return 0;
}

uint32_t _objc_rootRetainCount(id o) {
  rc_t *s = rcslot(o, 0);
  return 1 + (s ? s->n : 0);
}

// ---- properties
static SEL s_retain, s_release, s_copy, s_autorelease;

static void sels(void) {
  if (!s_retain) {
    s_retain = sel_registerName("retain");
    s_release = sel_registerName("release");
    s_copy = sel_registerName("copy");
    s_autorelease = sel_registerName("autorelease");
  }
}

static id send0(id o, SEL s) {
  if (!o) {
    return 0;
  }
  return ((id(*)(id, SEL))objc_msg_lookup(o, s))(o, s);
}

id objc_retain(id o) {
  sels();
  return send0(o, s_retain);
}

void objc_release(id o) {
  sels();
  send0(o, s_release);
}

id objc_autorelease(id o) {
  sels();
  return send0(o, s_autorelease);
}

id objc_getProperty(id self, SEL cmd, ptrdiff_t off, int atomic) {
  (void)cmd;
  (void)atomic;
  sels();
  id v = *(id *)((char *)self + off);
  return send0(send0(v, s_retain), s_autorelease);
}

static void setprop(id self, id v, ptrdiff_t off, int copy) {
  sels();
  id nv = copy ? send0(v, s_copy) : send0(v, s_retain);
  id *slot = (id *)((char *)self + off);
  id old = *slot;
  *slot = nv;
  send0(old, s_release);
}

void objc_setProperty_nonatomic(id self, SEL cmd, id v, ptrdiff_t off) {
  (void)cmd;
  setprop(self, v, off, 0);
}

void objc_setProperty_atomic(id self, SEL cmd, id v, ptrdiff_t off) {
  (void)cmd;
  setprop(self, v, off, 0);
}

void objc_setProperty_nonatomic_copy(id self, SEL cmd, id v, ptrdiff_t off) {
  (void)cmd;
  setprop(self, v, off, 1);
}

void objc_setProperty_atomic_copy(id self, SEL cmd, id v, ptrdiff_t off) {
  (void)cmd;
  setprop(self, v, off, 1);
}

void objc_setProperty(id self, SEL cmd, ptrdiff_t off, id v, int atomic, signed char copy) {
  (void)cmd;
  (void)atomic;
  setprop(self, v, off, copy);
}

void objc_copyStruct(void *dst, const void *src, ptrdiff_t size, int atomic, int strong) {
  (void)atomic;
  (void)strong;
  memmove(dst, src, size);
}

// single wasm thread for ObjC code: @synchronized has nothing to exclude
int objc_sync_enter(id o) {
  (void)o;
  return 0;
}

int objc_sync_exit(id o) {
  (void)o;
  return 0;
}

void host_objc_mutation(void);

void objc_enumerationMutation(id o) {
  (void)o;
  host_objc_mutation();
}

// ---- blocks (Block ABI, clang's layout)
struct Block_descriptor {
  unsigned long reserved, size;
  void (*copy)(void *, const void *);
  void (*dispose)(const void *);
};

struct Block_layout {
  void *isa;
  int flags, reserved;
  void (*invoke)(void *, ...);
  struct Block_descriptor *desc;
};

struct Block_byref {
  void *isa;
  struct Block_byref *forwarding;
  int flags, size;
  void (*keep)(void *, void *);
  void (*destroy)(void *);
};

enum {
  BLOCK_REFCOUNT_MASK = 0xfffe,
  BLOCK_NEEDS_FREE = 1 << 24,
  BLOCK_HAS_COPY_DISPOSE = 1 << 25,
  BLOCK_IS_GLOBAL = 1 << 28,
  BLOCK_FIELD_IS_OBJECT = 3,
  BLOCK_FIELD_IS_BLOCK = 7,
  BLOCK_FIELD_IS_BYREF = 8,
  BLOCK_FIELD_IS_WEAK = 16,
  BLOCK_BYREF_CALLER = 128
};

// The block isa words; blocks/Blocks.m gives them class structures that answer copy/retain/release.
void *_NSConcreteStackBlock[32], *_NSConcreteMallocBlock[32], *_NSConcreteGlobalBlock[32];

void *_Block_copy(const void *arg) {
  struct Block_layout *b = (struct Block_layout *)arg;
  if (!b) {
    return 0;
  }
  if (b->flags & BLOCK_NEEDS_FREE) {
    b->flags += 2;
    return b;
  }
  if (b->flags & BLOCK_IS_GLOBAL) {
    return b;
  }
  struct Block_layout *n = malloc(b->desc->size);
  memcpy(n, b, b->desc->size);
  n->flags &= ~BLOCK_REFCOUNT_MASK;
  n->flags |= BLOCK_NEEDS_FREE | 2;
  n->isa = _NSConcreteMallocBlock;
  if (b->flags & BLOCK_HAS_COPY_DISPOSE) {
    b->desc->copy(n, b);
  }
  return n;
}

void _Block_release(const void *arg) {
  struct Block_layout *b = (struct Block_layout *)arg;
  if (!b || !(b->flags & BLOCK_NEEDS_FREE)) {
    return;
  }
  if (((b->flags -= 2) & BLOCK_REFCOUNT_MASK) == 0) {
    if (b->flags & BLOCK_HAS_COPY_DISPOSE) {
      b->desc->dispose(b);
    }
    free(b);
  }
}

void _Block_object_assign(void *dst, const void *obj, int flags) {
  switch (flags & (BLOCK_FIELD_IS_OBJECT | BLOCK_FIELD_IS_BLOCK | BLOCK_FIELD_IS_BYREF | BLOCK_FIELD_IS_WEAK |
                   BLOCK_BYREF_CALLER)) {
  case BLOCK_FIELD_IS_OBJECT:
    objc_retain((id)obj);
    *(const void **)dst = obj;
    break;
  case BLOCK_FIELD_IS_BLOCK: *(void **)dst = _Block_copy(obj); break;
  case BLOCK_FIELD_IS_BYREF:
  case BLOCK_FIELD_IS_BYREF | BLOCK_FIELD_IS_WEAK: {
    struct Block_byref *src = ((struct Block_byref *)obj)->forwarding;
    if (!(src->flags & BLOCK_NEEDS_FREE)) {
      struct Block_byref *c = malloc(src->size);
      memcpy(c, src, src->size);
      // one ref for the heap, one for the caller
      c->flags = (src->flags & ~BLOCK_REFCOUNT_MASK) | BLOCK_NEEDS_FREE | 4;
      c->forwarding = c;
      src->forwarding = c;
      if (src->flags & BLOCK_HAS_COPY_DISPOSE) {
        src->keep(c, src);
      }
      *(void **)dst = c;
    } else {
      src->flags += 2;
      *(void **)dst = src;
    }
    break;
  }
  // weak / caller-owned: plain copy
  default: *(const void **)dst = obj; break;
  }
}

void _Block_object_dispose(const void *obj, int flags) {
  switch (flags & (BLOCK_FIELD_IS_OBJECT | BLOCK_FIELD_IS_BLOCK | BLOCK_FIELD_IS_BYREF | BLOCK_FIELD_IS_WEAK |
                   BLOCK_BYREF_CALLER)) {
  case BLOCK_FIELD_IS_OBJECT: objc_release((id)obj); break;
  case BLOCK_FIELD_IS_BLOCK: _Block_release(obj); break;
  case BLOCK_FIELD_IS_BYREF:
  case BLOCK_FIELD_IS_BYREF | BLOCK_FIELD_IS_WEAK: {
    struct Block_byref *b = ((struct Block_byref *)obj)->forwarding;
    if ((b->flags & BLOCK_NEEDS_FREE) && ((b->flags -= 2) & BLOCK_REFCOUNT_MASK) == 0) {
      if (b->flags & BLOCK_HAS_COPY_DISPOSE) {
        b->destroy(b);
      }
      free(b);
    }
    break;
  }
  default: break;
  }
}

// ---- ivars by name (nib outlet connections, KVC on plain ivars)
typedef struct {
  int32_t *offset;
  const char *name, *type;
  uint32_t align_log2, size;
} *Ivar;

Ivar class_getInstanceVariable(Class c, const char *name) {
  for (; c; c = c->superclass) {
    realize(c);
    ivar_list *l = c->ro->ivars;
    if (!l) {
      continue;
    }
    for (uint32_t k = 0; k < l->count; k++) {
      ivar_t *v = (ivar_t *)((char *)l->v + k * l->entsize);
      if (!strcmp(v->name, name)) {
        return (Ivar)v;
      }
    }
  }
  return 0;
}

ptrdiff_t ivar_getOffset(Ivar v) {
  return v && v->offset ? *v->offset : 0;
}

const char *ivar_getName(Ivar v) {
  return v ? v->name : 0;
}

const char *ivar_getTypeEncoding(Ivar v) {
  return v ? v->type : 0;
}

id object_getIvar(id o, Ivar v) {
  return o && v ? *(id *)((char *)o + *v->offset) : 0;
}

void object_setIvar(id o, Ivar v, id val) {
  if (o && v) {
    *(id *)((char *)o + *v->offset) = val;
  }
}

Ivar object_setInstanceVariable(id o, const char *name, void *val) {
  Ivar v = class_getInstanceVariable(*(Class *)o, name);
  object_setIvar(o, v, val);
  return v;
}

// ---- method type encodings (key-value coding unboxes scalars by them)
static method_t *findm(method_list *ml, SEL sel) {
  if (!ml) {
    return 0;
  }
  for (uint32_t i = 0; i < ml->count; i++) {
    method_t *m = (method_t *)((char *)ml->m + i * (ml->entsize & ~3u));
    if (m->name == sel || !strcmp(m->name, sel)) {
      return m;
    }
  }
  return 0;
}

const char *objc_method_types(Class c, SEL sel) {
  for (Class k = c; k; k = k->superclass) {
    realize(k);
    cinfo *ci = info(k);
    method_t *m;
    for (int j = ci->ncat - 1; j >= 0; j--) {
      if ((m = findm(ci->cats[j], sel))) {
        return m->types;
      }
    }
    if ((m = findm(k->ro->methods, sel))) {
      return m->types;
    }
  }
  return 0;
}
