// ActionScript 3 methods that patch_avmglue.py makes native in its copy of AIR's classes, and the functions
// that do their work. native_methods.c binds the two.
#pragma once
#include <stdint.h>
#include <stddef.h>

// avmplus' GprMethodProc: argv[0] is the object, the arguments follow
typedef uintptr_t (*NativeFunction)(void *env, int32_t argc, uint32_t *argv);

#define THIS ((char *)argv[0])
#define UNDEFINED_ATOM 4  // what a method without a result returns

enum { LOCAL_CONNECTION_METHODS = 10, CONTEXT_MENU_METHODS = 38 };

// local_connection.c, context_menu_classes.c: in the order of LOCAL_CONNECTION and CONTEXT_MENU in
// patch_avmglue.py
extern const NativeFunction reflashed_local_connection_functions[LOCAL_CONNECTION_METHODS];
extern const NativeFunction reflashed_context_menu_functions[CONTEXT_MENU_METHODS];
