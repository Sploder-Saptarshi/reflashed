// Classes and their categories. native/retarget/passes/ObjcLower.cpp has each module register its own.
#include "runtime.h"

char _objc_empty_cache[16];
void *_objc_empty_vtable[4];

static List classes, pending_categories, classes_with_load;

ClassState *new_class_state(Class class) {
  ClassState *state = calloc(1, sizeof *state);
  state->magic = CLASS_STATE_MAGIC;
  state->cache_mask = 15;
  state->cache = calloc(state->cache_mask + 1, sizeof *state->cache);
  class->cache = state;
  return state;
}

// Categories

static void add_methods(Class class, MethodList *methods) {
  if (!methods) {
    return;
  }
  ClassState *state = state_of(class);
  if (state->category_count < MAX_CATEGORIES) {
    state->categories[state->category_count++] = methods;
  }
  // subclasses have inherited methods in their caches
  for (int i = 0; i < classes.count; i++) {
    Class other = classes.items[i];
    clear_method_cache(other);
    clear_method_cache(other->isa);
  }
}

static void add_category(const Category *category) {
  add_methods(category->class, category->instance_methods);
  add_methods(category->class->isa, category->class_methods);
}

static void add_pending_categories(Class class) {
  for (int i = 0; i < pending_categories.count; i++) {
    Category *category = pending_categories.items[i];
    if (category && category->class == class) {
      add_category(category);
      pending_categories.items[i] = 0;
    }
  }
}

// Instance variables

static inline Ivar ivar_at(const IvarList *ivars, uint32_t index) {
  return (Ivar)(ivars->entries + index * ivars->entry_size);
}

// Moves the class's variables up when its superclass is bigger than the one it was compiled with, as ours can
// be. Returns by how much
static uint32_t slide_ivars(const ClassData *data, uint32_t superclass_size) {
  if (superclass_size <= data->instance_start) {
    return 0;
  }
  uint32_t count = data->ivars ? data->ivars->count : 0;
  uint32_t alignment = 1;
  for (uint32_t i = 0; i < count; i++) {
    uint32_t log2_alignment = ivar_at(data->ivars, i)->log2_alignment;
    uint32_t wanted = 1u << (log2_alignment == UINT32_MAX ? 2 : log2_alignment);
    if (wanted > alignment) {
      alignment = wanted;
    }
  }

  uint32_t distance = (superclass_size - data->instance_start + alignment - 1) & ~(alignment - 1);
  for (uint32_t i = 0; i < count; i++) {
    Ivar ivar = ivar_at(data->ivars, i);
    if (ivar->offset) {
      *ivar->offset += distance;
    }
  }
  return distance;
}

void realize_class(Class class) {
  if (!class) {
    return;
  }
  ClassState *state = state_of(class);
  if (state->is_realized) {
    return;
  }
  state->is_realized = 1;
  realize_class(class->superclass);
  state->instance_size = class->data->instance_size;
  if (is_metaclass(class)) {
    return;
  }
  if (class->superclass) {
    state->instance_size += slide_ivars(class->data, state_of(class->superclass)->instance_size);
  }
  add_pending_categories(class);
  state_of(class->isa)->instances_class = class;
  realize_class(class->isa);
}

// Registration

void objc_register_module(Class *new_classes, int class_count, Category **categories, int category_count,
                          Class *with_load, int with_load_count, Category **categories_with_load,
                          int categories_with_load_count) {
  for (int i = 0; i < class_count; i++) {
    append(&classes, new_classes[i]);
    add_selectors(new_classes[i]->data->methods);
    add_selectors(new_classes[i]->isa->data->methods);
  }
  for (int i = 0; i < with_load_count; i++) {
    append(&classes_with_load, with_load[i]);
  }
  for (int i = 0; i < category_count; i++) {
    add_selectors(categories[i]->instance_methods);
    add_selectors(categories[i]->class_methods);
    if (state_of(categories[i]->class)->is_realized) {
      add_category(categories[i]);
    } else {
      append(&pending_categories, categories[i]);
    }
  }
  // +load of categories is not called
  (void)categories_with_load;
  (void)categories_with_load_count;
}

// From the page, once all modules are registered: +load of the classes that have it
void objc_run_loads(void) {
  SEL load = sel_registerName("load");
  for (int i = 0; i < classes_with_load.count; i++) {
    Class class = classes_with_load.items[i];
    realize_class(class);
    Method *method = find_method(class->isa->data->methods, load, BY_NAME);
    if (method) {
      ((void (*)(id, SEL))method->implementation)((id) class, load);
    }
  }
  classes_with_load.count = 0;
}

// Questions about classes

Class objc_lookUpClass(const char *name) {
  for (int i = 0; i < classes.count; i++) {
    Class class = classes.items[i];
    if (!strcmp(class->data->name, name)) {
      realize_class(class);
      return class;
    }
  }
  return 0;
}

Class object_getClass(id object) {
  return object ? *(Class *)object : 0;
}

Class class_getSuperclass(Class class) {
  return class ? class->superclass : 0;
}

const char *class_getName(Class class) {
  return class ? class->data->name : "nil";
}

int class_respondsToSelector(Class class, SEL selector) {
  return find_any_method(class, selector) != 0;
}

// How a method's arguments and result are encoded: key-value coding needs it for numbers
const char *objc_method_types(Class class, SEL selector) {
  Method *method = find_any_method(class, selector);
  return method ? method->types : 0;
}

// By name, for the outlets of a nib and key-value coding
Ivar class_getInstanceVariable(Class class, const char *name) {
  for (; class; class = class->superclass) {
    realize_class(class);
    const IvarList *ivars = class->data->ivars;
    for (uint32_t i = 0; ivars && i < ivars->count; i++) {
      Ivar ivar = ivar_at(ivars, i);
      if (!strcmp(ivar->name, name)) {
        return ivar;
      }
    }
  }
  return 0;
}
