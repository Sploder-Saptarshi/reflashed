// Each function expression of ActionScript 3 that runs makes an object, whose `prototype` is another object
// with a hash table and a `constructor` in it. Hardly any script looks at it, and movies that make closures
// in every frame gave the collector twice as much to throw away. Here the prototype is made when something
// first asks for it: MethodEnv::newfunction only marks it as missing. ir-patches.txt has the places that can
// see the prototype of such a function: its getter, `new` and `instanceof`. Setting it overwrites the mark.
//
// The mark is the string "constructor", which AvmCore keeps: the collector may meet it in the field, it is
// counted as any other object there, and a script cannot set a prototype to a string.
#include "../../air_names.h"
#include "../fields.h"

#define OBJECT_VTABLE 8
#define CLOSURE_PROTOTYPE 16  // ScriptObject*
#define VTABLE_TRAITS 20
#define TRAITS_CORE 4
#define CORE_CONSTRUCTOR 592  // String*: AvmCore::kconstructor

enum { OBJECT_ATOM = 1, UNDEFINED_ATOM = 4 };

void GC_WriteBarrierRC(void *address, const void *value);
void ClassClosure_createVanillaPrototype(void *closure);
void ClassClosure_initPrototypeConstructor(void *closure);

static void *missing(const void *closure) {
  void *traits = FIELD(FIELD(closure, OBJECT_VTABLE, void *), VTABLE_TRAITS, void *);
  return FIELD(FIELD(traits, TRAITS_CORE, void *), CORE_CONSTRUCTOR, void *);
}

// In MethodEnv::newfunction, for createVanillaPrototype
void reflashed_prototype_later(void *closure) {
  GC_WriteBarrierRC((char *)closure + CLOSURE_PROTOTYPE, missing(closure));
}

// The prototype of a class or function, for instanceof; `new` calls it for a function before it reads the
// field
void *reflashed_prototype(void *closure) {
  void *prototype = FIELD(closure, CLOSURE_PROTOTYPE, void *);
  if (prototype != missing(closure)) {
    return prototype;
  }
  // The collector sees memory only, and the caller may have no more use for the closure
  void *volatile seen = closure;
  ClassClosure_createVanillaPrototype(closure);
  ClassClosure_initPrototypeConstructor(closure);
  return FIELD(seen, CLOSURE_PROTOTYPE, void *);
}

// The getter of Function
int reflashed_get_prototype(void *closure) {
  void *prototype = reflashed_prototype(closure);
  return prototype ? (int)prototype | OBJECT_ATOM : UNDEFINED_ATOM;
}
