// The C++ runtime: static objects, new and delete, and the exceptions of libc++, which end the program (the
// player is built without them).
#include "c-library.h"
#include "../air-names.h"

void *__dso_handle = 0;

int __cxa_atexit(void (*f)(void *), void *a, void *d) {
  (void)f;
  (void)a;
  (void)d;
  return 0;
}

void __cxa_pure_virtual(void) {
  host_abort(5);
}

void std_terminate(void) {
  host_abort(6);
} /* std::terminate() */

const char std_nothrow = 0; /* std::nothrow */

void *operator_new(size_t n) {
  return malloc(n);
} /* operator new(unsigned long) */

void *operator_newArray(size_t n) {
  return malloc(n);
}

void *operator_new_nothrow(size_t n, const void *t) {
  (void)t;
  return malloc(n);
}

void *operator_newArray_nothrow(size_t n, const void *t) {
  (void)t;
  return malloc(n);
}

void operator_delete(void *p) {
  free(p);
}

void operator_deleteArray(void *p) {
  free(p);
}

int __cxa_guard_acquire(int64_t *g) {
  return !*(char *)g;
}

void __cxa_guard_release(int64_t *g) {
  *(char *)g = 1;
}

static void die(const char *what) {
  host_write(2, what, (int)strlen(what));
  host_write(2, "\n", 1);
  __builtin_trap();
}

// const member functions: they take this; ARM C++ ABI constructors and destructors return this
void std___1___vector_base_common___throw_length_error(const void *self) {
  (void)self;
  die("vector: length_error");
}

void std___1___vector_base_common___throw_out_of_range(const void *self) {
  (void)self;
  die("vector: out_of_range");
}

typedef struct {
  void *vptr;
  const char *msg;
} logic_error_;

logic_error_ *std_logic_error_constructBase(logic_error_ *e, const char *m) {
  e->msg = m;
  return e;
}

logic_error_ *std_length_error_destroy(logic_error_ *e) {
  return e;
}

void *__cxa_allocate_exception(size_t n) {
  return malloc(n + 16);
}

void __cxa_throw(void *obj, void *type, void (*dtor)(void *)) {
  (void)type;
  (void)dtor;
  logic_error_ *e = obj;
  die(e && e->msg ? e->msg : "C++ exception thrown");
}

/* Defining _initialize makes wasm-ld build a reactor: static constructors run once, from the host, and are
 * not re-run around every exported call (the default "command" wrappers did that). */
extern void __wasm_call_ctors(void);

__attribute__((export_name("_initialize"))) void _initialize(void) {
  __wasm_call_ctors();
}
