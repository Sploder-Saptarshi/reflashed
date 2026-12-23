// Blocks, as Apple's Block ABI and clang lay them out.
#include "runtime.h"

id objc_retain(id);
void objc_release(id);

typedef struct {
  unsigned long reserved, size;
  void (*copy)(void *to, const void *from);
  void (*dispose)(const void *);
} BlockDescriptor;

typedef struct {
  void *isa;
  int flags, reserved;
  void (*invoke)(void *, ...);
  BlockDescriptor *descriptor;
} Block;

// A __block variable
typedef struct BlockVariable {
  void *isa;
  struct BlockVariable *forwarding;  // itself, or its copy on the heap
  int flags, size;
  void (*copy)(void *to, void *from);
  void (*dispose)(void *);
} BlockVariable;

// Flags of both. The lowest bit is not of the count, so that it goes in steps of 2
enum {
  REFERENCE_COUNT = 0xfffe,
  ONE_REFERENCE = 2,
  IS_ON_HEAP = 1 << 24,
  HAS_COPY_AND_DISPOSE = 1 << 25,
  IS_GLOBAL = 1 << 28,
};

// What a block has captured
enum {
  FIELD_OBJECT = 3,
  FIELD_BLOCK = 7,
  FIELD_VARIABLE = 8,
  FIELD_WEAK = 16,
  FIELD_OF_VARIABLE = 128,  // it is in a __block variable, which does not own it
  FIELD_KIND = FIELD_OBJECT | FIELD_BLOCK | FIELD_VARIABLE | FIELD_WEAK | FIELD_OF_VARIABLE,
};

// The classes of blocks
void *_NSConcreteStackBlock[32], *_NSConcreteMallocBlock[32], *_NSConcreteGlobalBlock[32];

// Whether that was the last reference
static _Bool drop_reference(int *flags) {
  *flags -= ONE_REFERENCE;
  return (*flags & REFERENCE_COUNT) == 0;
}

void *_Block_copy(const void *source) {
  Block *block = (Block *)source;
  if (!block || block->flags & IS_GLOBAL) {
    return block;
  }
  if (block->flags & IS_ON_HEAP) {
    block->flags += ONE_REFERENCE;
    return block;
  }
  size_t size = block->descriptor->size;
  Block *copy = memcpy(malloc(size), block, size);
  copy->flags = (block->flags & ~REFERENCE_COUNT) | IS_ON_HEAP | ONE_REFERENCE;
  copy->isa = _NSConcreteMallocBlock;
  if (block->flags & HAS_COPY_AND_DISPOSE) {
    block->descriptor->copy(copy, block);
  }
  return copy;
}

void _Block_release(const void *released) {
  Block *block = (Block *)released;
  if (!block || !(block->flags & IS_ON_HEAP) || !drop_reference(&block->flags)) {
    return;
  }
  if (block->flags & HAS_COPY_AND_DISPOSE) {
    block->descriptor->dispose(block);
  }
  free(block);
}

static BlockVariable *copy_variable(BlockVariable *variable) {
  variable = variable->forwarding;
  if (variable->flags & IS_ON_HEAP) {
    variable->flags += ONE_REFERENCE;
    return variable;
  }
  BlockVariable *copy = memcpy(malloc(variable->size), variable, variable->size);
  // the block's, and that of the function which has the variable on its stack
  copy->flags = (variable->flags & ~REFERENCE_COUNT) | IS_ON_HEAP | 2 * ONE_REFERENCE;
  copy->forwarding = copy;
  variable->forwarding = copy;
  if (variable->flags & HAS_COPY_AND_DISPOSE) {
    variable->copy(copy, variable);
  }
  return copy;
}

static void release_variable(BlockVariable *variable) {
  variable = variable->forwarding;
  if (!(variable->flags & IS_ON_HEAP) || !drop_reference(&variable->flags)) {
    return;
  }
  if (variable->flags & HAS_COPY_AND_DISPOSE) {
    variable->dispose(variable);
  }
  free(variable);
}

// Called by the copy and dispose functions that clang writes, for each captured value

void _Block_object_assign(void *to, const void *value, int flags) {
  const void *captured = value;
  switch (flags & FIELD_KIND) {
  case FIELD_OBJECT: objc_retain((id)value); break;
  case FIELD_BLOCK: captured = _Block_copy(value); break;
  case FIELD_VARIABLE:
  case FIELD_VARIABLE | FIELD_WEAK: captured = copy_variable((BlockVariable *)value); break;
  default: break;
  }
  *(const void **)to = captured;
}

void _Block_object_dispose(const void *value, int flags) {
  switch (flags & FIELD_KIND) {
  case FIELD_OBJECT: objc_release((id)value); break;
  case FIELD_BLOCK: _Block_release(value); break;
  case FIELD_VARIABLE:
  case FIELD_VARIABLE | FIELD_WEAK: release_variable((BlockVariable *)value); break;
  default: break;
  }
}
