// A container keeps an array of its children for getChildAt, numChildren and the like. Whenever a child goes,
// AIR throws the array away and the next call walks the whole list of children again: clearing a container
// with 6000 of them by removeChildAt took a second. Here only the child's own entry leaves the array.
// DisplayList::RemoveParent, and SetParent when it moves a child, call this where they mark the array as old,
// just after they unlinked the child, so the rest of the array is what a new walk would give. SetParent
// itself adds a child that becomes the last one to the array. Test: tests/movies/src/kids (Kids.hx).
#include "../../air_names.h"
#include "../fields.h"

typedef struct {
  uint32_t check;  // the length ^ a secret
  void *items[];
} ListData;

typedef struct {
  ListData *data;
  void *gc;
  uint32_t length;
} ListImpl;

#define CHILDREN_LIST 8  // the array: its ListImpl

enum { IS_OLD = 2048 };  // SOBJECT_FLAGS: the array has to be made again

void *UnmanagedList_removeAt(ListImpl *list, uint32_t index);

// Its index, or -1. The first and the last children are what movies remove most
static int index_of(const ListImpl *list, const void *child) {
  void *const *items = list->data->items;
  if (items[0] == child) {
    return 0;
  }
  int index = (int)list->length - 1;
  while (index > 0 && items[index] != child) {
    index--;
  }
  return index > 0 ? index : -1;
}

// The parent's flags, to be stored; the caller counts the child off
uint32_t reflashed_child_gone(void *child, uint32_t flags) {
  void *parent = FIELD(child, SOBJECT_PARENT, void *);
  char *children = FIELD(parent, SOBJECT_CHILDREN, char *);
  if ((flags & IS_OLD) || !children) {
    return flags | IS_OLD;
  }
  ListImpl *list = (ListImpl *)(children + CHILDREN_LIST);
  if (!list->length || list->length != FIELD(parent, SOBJECT_CHILD_COUNT, uint32_t)) {
    return flags | IS_OLD;
  }
  int index = index_of(list, child);
  if (index < 0) {
    return flags | IS_OLD;
  }
  UnmanagedList_removeAt(list, index);
  return flags;
}
