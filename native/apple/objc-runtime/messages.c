// Sending messages: from a class and a selector to the method. ObjcLower.cpp has turned objc_msgSend into
// objc_msg_lookup and a call of what it returns.
#include "runtime.h"

void host_objc_unrecognized(const char *class, const char *selector, int is_metaclass);
void host_log(const char *text, int length);

int objc_trace;  // set by the page. 1: logs the first message with each selector to each class. 2: all
                 // messages

static void log_message(const char *kind, Class class, SEL selector) {
  char line[256];
  int length = snprintf(line, sizeof line, "[%s] %c[%s %s]", kind, is_metaclass(class) ? '+' : '-',
                        class->data->name, selector);
  host_log(line, length);
}

// Finding methods

Method *find_method(const MethodList *methods, SEL selector, enum Match match) {
  if (!methods) {
    return 0;
  }
  uint32_t entry_size = methods->entry_size_and_flags & ~3u;
  for (uint32_t i = 0; i < methods->count; i++) {
    Method *method = (Method *)((char *)methods->first + i * entry_size);
    if (method->name == selector || (match == BY_NAME && !strcmp(method->name, selector))) {
      return method;
    }
  }
  return 0;
}

Method *find_own_method(Class class, SEL selector, enum Match match) {
  ClassState *state = state_of(class);
  for (int i = state->category_count - 1; i >= 0; i--) {
    Method *method = find_method(state->categories[i], selector, match);
    if (method) {
      return method;
    }
  }
  return find_method(class->data->methods, selector, match);
}

static Method *find_inherited_method(Class class, SEL selector, enum Match match) {
  for (; class; class = class->superclass) {
    realize_class(class);
    Method *method = find_own_method(class, selector, match);
    if (method) {
      return method;
    }
  }
  return 0;
}

Method *find_any_method(Class class, SEL selector) {
  Method *method = find_inherited_method(class, selector, BY_ADDRESS);
  return method ? method : find_inherited_method(class, selector, BY_NAME);
}

// Each class keeps the methods that were found, its superclasses' too

// Where the selector is in the cache, or the free place for it
static inline CachedMethod *cache_place(const ClassState *state, SEL selector) {
  uint32_t i = (uint32_t)(uintptr_t)selector >> 2 & state->cache_mask;
  while (state->cache[i].selector && state->cache[i].selector != selector) {
    i = (i + 1) & state->cache_mask;
  }
  return &state->cache[i];
}

static void grow_cache(ClassState *state) {
  CachedMethod *old = state->cache;
  uint32_t old_size = state->cache_mask + 1;
  state->cache = calloc(old_size * 2, sizeof *state->cache);
  state->cache_mask = old_size * 2 - 1;
  for (uint32_t i = 0; i < old_size; i++) {
    if (old[i].selector) {
      *cache_place(state, old[i].selector) = old[i];
    }
  }
  free(old);
}

void clear_method_cache(Class class) {
  ClassState *state = state_of(class);
  memset(state->cache, 0, (state->cache_mask + 1) * sizeof *state->cache);
  state->cache_used = 0;
}

static __attribute__((noinline)) IMP find_and_cache(Class class, SEL selector) {
  Method *method = find_any_method(class, selector);
  if (!method) {
    host_objc_unrecognized(class->data->name, selector, is_metaclass(class));
    return 0;
  }
  ClassState *state = state_of(class);
  if (state->cache_used * 4 >= (state->cache_mask + 1) * 3) {
    grow_cache(state);
  }
  *cache_place(state, selector) = (CachedMethod){selector, method->implementation};
  state->cache_used++;
  if (objc_trace) {
    log_message("trace", class, selector);
  }
  return method->implementation;
}

void initialize_class(Class class) {
  if (!class || state_of(class)->is_initialized) {
    return;
  }
  // first of all, as +initialize itself sends messages
  state_of(class)->is_initialized = state_of(class->isa)->is_initialized = 1;
  initialize_class(class->superclass);
  SEL initialize = sel_registerName("initialize");
  Method *method = find_own_method(class->isa, initialize, BY_NAME);
  if (method) {
    ((void (*)(id, SEL))method->implementation)((id) class, initialize);
  }
}

static inline IMP find_implementation(Class class, SEL selector) {
  ClassState *state = state_of(class);
  if (!state->is_realized) {
    realize_class(class);
  }
  if (!state->is_initialized) {
    initialize_class(is_metaclass(class) ? state->instances_class : class);
  }
  CachedMethod *cached = cache_place(state, selector);
  return cached->selector ? cached->implementation : find_and_cache(class, selector);
}

// The last messages, for objc_debug_last

enum { REMEMBERED = 8 };

static struct {
  Class class;
  SEL selector;
} last_messages[REMEMBERED];

static unsigned message_count;

// For nil the caller takes a function that returns zero in place of the method
IMP objc_msg_lookup(id receiver, SEL selector) {
  if (!receiver) {
    return 0;
  }
  Class class = *(Class *)receiver;
  last_messages[message_count % REMEMBERED].class = class;
  last_messages[message_count++ % REMEMBERED].selector = selector;
  if (objc_trace == 2) {
    log_message("send", class, selector);
  }
  return find_implementation(class, selector);
}

IMP objc_msg_lookup_super2(struct objc_super *super, SEL selector) {
  Class class = super->class->superclass;
  return class ? find_implementation(class, selector) : 0;
}

// From the page, after a wasm trap
void objc_debug_last(void) {
  for (unsigned i = message_count > REMEMBERED ? message_count - REMEMBERED : 0; i < message_count; i++) {
    char line[256];
    int length = snprintf(line, sizeof line, "  [%s %s]", last_messages[i % REMEMBERED].class->data->name,
                          last_messages[i % REMEMBERED].selector);
    host_log(line, length);
  }
}
