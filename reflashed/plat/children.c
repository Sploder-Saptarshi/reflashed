// A container keeps an array of its children for getChildAt, numChildren and the like. Whenever a child goes,
// AIR throws the array away and the next call walks the whole list of children again: clearing a container
// with 6000 of them by removeChildAt took a second. Here only the child's own entry leaves the array.
// DisplayList::RemoveParent calls this where it marks the array as old, just after it unlinked the child, so
// the rest of the array is what a new walk would give. Test: tests/movies/src/kids (Kids.hx).
#include <stdint.h>

// avmplus::ListData; check: the length ^ a secret
typedef struct {
  uint32_t check;
  void *at[];
} entries;

// avmplus::ListImpl
typedef struct {
  entries *data;
  void *gc;
  uint32_t length;
} list;

extern void *_ZN7avmplus8ListImplIPNS_9UnmanagedENS_14DataListHelperIS2_Lm0EEEE8removeAtEj(list *l,
                                                                                           uint32_t i);

// SObject
enum { OLD = 2048, FLAGS = 36, ARRAY = 40, COUNT = 72 };

// the parent's flags, to be stored; the caller counts the child off
uint32_t air_child_gone(char *child, uint32_t flags) {
  char *parent = *(char **)(child + 12), *heap = *(char **)(parent + ARRAY);
  if (flags & OLD || !heap) {
    return flags | OLD;
  }
  list *l = (list *)(heap + 8);
  uint32_t n = l->length, i;
  if (!n || n != *(uint32_t *)(parent + COUNT)) {
    return flags | OLD;
  }
  void **at = l->data->at;
  if (at[0] == child) {
    i = 0;
  } else {
    for (i = n - 1; i && at[i] != child; i--)
      ;
    if (!i) {
      return flags | OLD;
    }
  }
  _ZN7avmplus8ListImplIPNS_9UnmanagedENS_14DataListHelperIS2_Lm0EEEE8removeAtEj(l, i);
  return flags;
}
