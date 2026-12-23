// Selectors by name. A selector is the address of its name, which all modules share (ObjcLower.cpp), so that
// the names of methods are looked through before a new one is made.
#include "runtime.h"

static List method_names;

void add_selectors(const MethodList *methods) {
  if (!methods) {
    return;
  }
  uint32_t entry_size = methods->entry_size_and_flags & ~3u;
  for (uint32_t i = 0; i < methods->count; i++) {
    append(&method_names, (void *)((Method *)((char *)methods->first + i * entry_size))->name);
  }
}

static SEL find_method_name(const char *name) {
  for (int i = 0; i < method_names.count; i++) {
    if (!strcmp(method_names.items[i], name)) {
      return method_names.items[i];
    }
  }
  return 0;
}

static SEL copy_name(const char *name) {
  size_t size = strlen(name) + 1;
  return memcpy(malloc(size), name, size);
}

// A hash table of those that were asked for
static SEL *registered;
static uint32_t mask, used;

static uint32_t hash(const char *name) {  // FNV-1a
  uint32_t value = 2166136261u;
  while (*name) {
    value ^= (uint8_t)*name++;
    value *= 16777619u;
  }
  return value;
}

// Where the name is, or the free place for it
static SEL *place_of(const char *name) {
  uint32_t i = hash(name) & mask;
  while (registered[i] && strcmp(registered[i], name) != 0) {
    i = (i + 1) & mask;
  }
  return &registered[i];
}

static void resize(uint32_t size) {
  SEL *old = registered;
  uint32_t old_size = old ? mask + 1 : 0;
  mask = size - 1;
  registered = calloc(size, sizeof *registered);
  for (uint32_t i = 0; i < old_size; i++) {
    if (old[i]) {
      *place_of(old[i]) = old[i];
    }
  }
  free(old);
}

SEL sel_registerName(const char *name) {
  if (!registered) {
    resize(1024);
  }
  SEL *place = place_of(name);
  if (*place) {
    return *place;
  }
  if (used * 2 >= mask) {
    resize((mask + 1) * 2);
    place = place_of(name);
  }
  used++;
  *place = find_method_name(name);
  if (!*place) {
    *place = copy_name(name);
  }
  return *place;
}

const char *sel_getName(SEL selector) {
  return selector;
}
