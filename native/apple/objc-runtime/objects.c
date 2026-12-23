// Objects: making them, their reference counts and properties.
#include "runtime.h"

id class_createInstance(Class class, size_t extra_bytes) {
  realize_class(class);
  initialize_class(class);
  id object = calloc(1, state_of(class)->instance_size + extra_bytes);
  *(Class *)object = class;
  return object;
}

void object_dispose(id object) {
  free(object);
}

// Reference counts are not in the object, as with Apple: a hash table has those above 1

typedef struct {
  id object;
  int32_t extra_references;
} ReferenceCount;

#define FREED ((id)1)  // so that those after it are still found

static ReferenceCount *counts;
static uint32_t mask, used;

// The object's place in the table, or the free place for it
static ReferenceCount *place_of(id object) {
  uint32_t i = (uint32_t)(uintptr_t)object * 2654435761u & mask;
  while (counts[i].object && counts[i].object != object) {
    i = (i + 1) & mask;
  }
  return &counts[i];
}

static void resize(uint32_t size) {
  ReferenceCount *old = counts;
  uint32_t old_size = old ? mask + 1 : 0;
  mask = size - 1;
  counts = calloc(size, sizeof *counts);
  used = 0;
  for (uint32_t i = 0; i < old_size; i++) {
    if (old[i].object && old[i].extra_references) {
      *place_of(old[i].object) = old[i];
      used++;
    }
  }
  free(old);
}

static ReferenceCount *find_count(id object) {
  ReferenceCount *count = counts ? place_of(object) : 0;
  return count && count->object ? count : 0;
}

void _objc_rootRetain(id object) {
  if (!counts) {
    resize(4096);
  }
  ReferenceCount *count = place_of(object);
  if (!count->object) {
    if (used * 2 >= mask) {
      resize((mask + 1) * 2);
      count = place_of(object);
    }
    count->object = object;
    used++;
  }
  count->extra_references++;
}

// Whether that was the last reference
int _objc_rootRelease(id object) {
  ReferenceCount *count = find_count(object);
  if (count && count->extra_references) {
    count->extra_references--;
    return 0;
  }
  if (count) {
    count->object = FREED;
  }
  return 1;
}

uint32_t _objc_rootRetainCount(id object) {
  ReferenceCount *count = find_count(object);
  return 1 + (count ? count->extra_references : 0);
}

// Properties

static SEL retain, release, autorelease;

static id send(id receiver, SEL selector) {
  return receiver ? ((id(*)(id, SEL))objc_msg_lookup(receiver, selector))(receiver, selector) : 0;
}

static void find_selectors(void) {
  if (!retain) {
    retain = sel_registerName("retain");
    release = sel_registerName("release");
    autorelease = sel_registerName("autorelease");
  }
}

id objc_retain(id object) {
  find_selectors();
  return send(object, retain);
}

void objc_release(id object) {
  find_selectors();
  send(object, release);
}

id objc_getProperty(id self, SEL command, ptrdiff_t offset, int is_atomic) {
  (void)command;
  (void)is_atomic;
  id value = objc_retain(*(id *)((char *)self + offset));
  return send(value, autorelease);
}

void objc_setProperty_nonatomic(id self, SEL command, id value, ptrdiff_t offset) {
  (void)command;
  id *property = (id *)((char *)self + offset);
  id old = *property;
  *property = objc_retain(value);
  objc_release(old);
}

void objc_setProperty_atomic(id self, SEL command, id value, ptrdiff_t offset) {
  objc_setProperty_nonatomic(self, command, value, offset);
}

void objc_copyStruct(void *to, const void *from, ptrdiff_t size, int is_atomic, int has_strong) {
  (void)is_atomic;
  (void)has_strong;
  memmove(to, from, size);
}

// @synchronized: Objective-C runs on one thread

int objc_sync_enter(id object) {
  (void)object;
  return 0;
}

int objc_sync_exit(id object) {
  (void)object;
  return 0;
}

// A collection was changed in a for-in loop over it
void host_objc_mutation(void);

void objc_enumerationMutation(id object) {
  (void)object;
  host_objc_mutation();
}
