// Calls that compiled code cannot make itself: of interface methods (AIR has no interface method tables), of
// methods that return a Number, and into the interpreter.
#include "jit.h"

using namespace avmplus;

namespace avmplus {
struct IfaceSite {
  VTable *vt;
  MethodEnv *env;
  MethodInfo *im;
  IfaceSite *next;
};

static IfaceSite *sites = NULL;

void *reflashed_jit_newIfaceSite(MethodInfo *m) {
  IfaceSite *s = new (PoolObject::codeMgr->allocator) IfaceSite();
  s->vt = NULL;
  s->env = NULL;
  s->im = m;
  s->next = sites;
  sites = s;
  return s;
}

// JIT calls to a method that returns a Number (CodegenLIR, REFLASHED_JIT): a new MethodEnv's entry is
// BaseExecMgr::delegateInvoke, which returns an Atom; in wasm an indirect call must match the callee's type,
// so resolve the entry first (as delegateInvoke does), then call it as a Number-returning function. The back
// end writes this out where it is called (MethodCompiler::callForNumber).
double reflashed_jit_dcall(MethodEnv *env, int32_t argc, uint32_t *ap) {
  if (env->_implGPR == BaseExecMgr::delegateInvoke) {
    resolveNumberMethod(env);
  }
  return (*env->_implFPR)(env, argc, ap);
}

void resolveNumberMethod(MethodEnv *env) {
  env->_implGPR = env->method->_implGPR;
}

// Find the receiver's implementation of interface method im: look the interface method's name up in the
// interface's bindings, then the same name and namespace in the receiver's traits.
MethodEnv *reflashed_jit_iface(VTable *vtable, void *site) {
  IfaceSite *s = (IfaceSite *)site;
  if (s->vt == vtable) {
    return s->env;
  }
  reflashed_jit_stats[3]++;
  MethodInfo *im = s->im;
  Traits *itraits = im->declaringTraits();
  TraitsBindingsp itb = itraits->getTraitsBindings();
  StTraitsBindingsIterator iter(itb);
  while (iter.next()) {
    Binding b = iter.value();
    if (!AvmCore::isMethodBinding(b) && !AvmCore::isAccessorBinding(b)) {
      continue;
    }
    int id = -1;
    if (AvmCore::isMethodBinding(b) && itb->getMethod(AvmCore::bindingToMethodId(b)) == im) {
      id = 0;
    } else if (AvmCore::hasGetterBinding(b) && itb->getMethod(AvmCore::bindingToGetterId(b)) == im) {
      id = 1;
    } else if (AvmCore::hasSetterBinding(b) && itb->getMethod(AvmCore::bindingToSetterId(b)) == im) {
      id = 2;
    }
    if (id < 0) {
      continue;
    }
    Binding cb = vtable->traits->getTraitsBindings()->findBinding(iter.key(), iter.ns());
    uint32_t disp = id == 0   ? AvmCore::bindingToMethodId(cb)
                    : id == 1 ? AvmCore::bindingToGetterId(cb)
                              : AvmCore::bindingToSetterId(cb);
    MethodEnv *env = vtable->methods[disp];
    s->vt = vtable;
    s->env = env;
    return env;
  }
  AvmAssert(false);
  return NULL;
}

void forgetInterfaceCalls() {
  for (IfaceSite *s = sites; s; s = s->next) {
    s->vt = NULL;
  }
}
}  // namespace avmplus

/* --- from compiled code into the interpreter --- */
static uintptr_t interpGPR(MethodEnv *env, int argc, uint32_t *ap) {
  Atom *const atomv = (Atom *)ap;
  MethodSignaturep ms = env->method->getMethodSignature();
  ms->boxArgs(env->core(), argc, (uint32_t *)ap, atomv);
  Atom a = interpBoxed(env, argc, atomv);
  const BuiltinType bt = ms->returnTraitsBT();
  const uint32_t ATOM_MASK = (1U << BUILTIN_object) | (1U << BUILTIN_void) | (1U << BUILTIN_any);
  if ((1U << bt) & ATOM_MASK) {
    return a;
  }
  if (bt == BUILTIN_int) {
    return AvmCore::integer_i(a);
  }
  if (bt == BUILTIN_uint) {
    return AvmCore::integer_u(a);
  }
  if (bt == BUILTIN_boolean) {
    return a >> 3;
  }
  return a & ~7;
}

static double interpFPR(MethodEnv *env, int argc, uint32_t *ap) {
  Atom *const atomv = (Atom *)ap;
  MethodSignaturep ms = env->method->getMethodSignature();
  ms->boxArgs(env->core(), argc, (uint32_t *)ap, atomv);
  return AvmCore::number_d(interpBoxed(env, argc, atomv));
}

static uintptr_t initInterpGPR(MethodEnv *env, int argc, uint32_t *ap) {
  BaseExecMgr::initObj(env, (ScriptObject *)atomPtr(((uintptr_t *)ap)[0]));
  return interpGPR(env, argc, ap);
}

static double initInterpFPR(MethodEnv *env, int argc, uint32_t *ap) {
  BaseExecMgr::initObj(env, (ScriptObject *)atomPtr(((uintptr_t *)ap)[0]));
  return interpFPR(env, argc, ap);
}

GprMethodProc interpreterEntry(MethodInfo *m) {
  bool fpr = m->getMethodSignature()->returnTraitsBT() == BUILTIN_number;
  if (m->isConstructor()) {
    return fpr ? (GprMethodProc)initInterpFPR : initInterpGPR;
  }
  return fpr ? (GprMethodProc)interpFPR : interpGPR;
}
