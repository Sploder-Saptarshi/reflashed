// The Objective-C runtime for AIR's iOS code, and for our frameworks. The structures of the first part are
// Apple's (its non-fragile ABI), as clang writes them for armv7; wasm32's pointers have 32 bits too.
#pragma once
#include <stddef.h>
#include <stdint.h>

void *malloc(size_t);
void *calloc(size_t, size_t);
void *realloc(void *, size_t);
void free(void *);
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int strcmp(const char *, const char *);
size_t strlen(const char *);
int snprintf(char *, unsigned long, const char *, ...);

typedef void *id;
typedef const char
    *SEL;  // equal selectors have the same address, but for some made at run time (selectors.c)
typedef void (*IMP)(void);

typedef struct {
  const char *name, *types;
  IMP implementation;
} Method;

typedef struct {
  uint32_t entry_size_and_flags, count;
  Method first[];
} MethodList;

typedef struct {
  int32_t *offset;
  const char *name, *type;
  uint32_t log2_alignment, size;
} *Ivar;

typedef struct {
  uint32_t entry_size, count;
  char entries[];
} IvarList;

typedef struct {
  uint32_t flags, instance_start, instance_size;
  const uint8_t *ivar_layout;
  const char *name;
  MethodList *methods;
  void *protocols;
  IvarList *ivars;
  const uint8_t *weak_ivar_layout;
  void *properties;
} ClassData;

enum { CLASS_IS_META = 1 };

typedef struct objc_class {
  struct objc_class *isa, *superclass;
  void *cache;  // _objc_empty_cache, then its ClassState
  void *vtable;
  const ClassData *data;
} *Class;

typedef struct {
  const char *name;
  Class class;
  MethodList *instance_methods, *class_methods;
  void *protocols, *properties;
} Category;

struct objc_super {
  id receiver;
  Class class;
};

// What this runtime knows about a class (classes.c)

enum { MAX_CATEGORIES = 16 };

typedef struct {
  SEL selector;
  IMP implementation;
} CachedMethod;

typedef struct {
  uint32_t magic;
  Class instances_class;  // a metaclass's class
  _Bool is_realized, is_initialized;
  uint32_t instance_size;

  int category_count;
  MethodList *categories[MAX_CATEGORIES];  // the later ones count first

  CachedMethod *cache;  // a hash table (messages.c)
  uint32_t cache_mask, cache_used;
} ClassState;

enum { CLASS_STATE_MAGIC = 0x6f626a63 };

extern char _objc_empty_cache[];
ClassState *new_class_state(Class);

static inline ClassState *state_of(Class class) {
  ClassState *state = class->cache;
  if (state && (char *)state != _objc_empty_cache && state->magic == CLASS_STATE_MAGIC) {
    return state;
  }
  return new_class_state(class);
}

static inline _Bool is_metaclass(Class class) {
  return class->data && (class->data->flags & CLASS_IS_META);
}

// Lays out the instances and adds the categories
void realize_class(Class);

// messages.c
enum Match { BY_ADDRESS, BY_NAME };

Method *find_method(const MethodList *, SEL, enum Match);  // or 0
Method *find_own_method(Class, SEL, enum Match);  // the class's or its categories', not an inherited one
Method *find_any_method(Class, SEL);
void initialize_class(Class);  // +initialize
void clear_method_cache(Class);

IMP objc_msg_lookup(id receiver, SEL);

// selectors.c
void add_selectors(const MethodList *);
SEL sel_registerName(const char *name);

// A list that grows
typedef struct {
  void **items;
  int count, capacity;
} List;

static inline void append(List *list, void *item) {
  if (list->count == list->capacity) {
    list->capacity = list->capacity ? list->capacity * 2 : 256;
    list->items = realloc(list->items, list->capacity * sizeof(void *));
  }
  list->items[list->count++] = item;
}
