// setjmp and longjmp, as LLVM 18 compiles them to wasm exceptions.
#include "c_library.h"

typedef struct {
  uint32_t id, label;
} SjEntry;

static uint32_t setjmp_id, temp_ret0;

uint32_t getTempRet0(void) {
  return temp_ret0;
}

SjEntry *saveSetjmp(uint32_t *env, uint32_t label, SjEntry *table, uint32_t size) {
  setjmp_id++;
  *env = setjmp_id;
  for (uint32_t i = 0; i < size; i++) {
    if (table[i].id == 0) {
      table[i].id = setjmp_id;
      table[i].label = label;
      table[i + 1].id = 0;
      temp_ret0 = size;
      return table;
    }
  }
  size *= 2;
  table = realloc(table, sizeof(SjEntry) * (size + 1));
  setjmp_id--;
  table = saveSetjmp(env, label, table, size);
  temp_ret0 = size;
  return table;
}

uint32_t testSetjmp(uint32_t id, SjEntry *table, uint32_t size) {
  for (uint32_t i = 0; i < size && table[i].id; i++) {
    if (table[i].id == id) {
      return table[i].label;
    }
  }
  return 0;
}

struct WasmLongjmpArgs {
  void *env;
  int val;
};
static struct WasmLongjmpArgs lj_args;

void __wasm_longjmp(void *env, int val) {
  lj_args.env = env;
  lj_args.val = val ? val : 1;
  __builtin_wasm_throw(1, &lj_args);
}

void longjmp(void *env, int val) {
  __wasm_longjmp(env, val);
}
