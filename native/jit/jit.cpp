/* jit.cpp: glue that puts the avmplus JIT front end (CodegenLIR) beside AIR 32's interpreter library.
 *
 * AIR's BaseExecMgr has no JIT. We keep its code and swap one virtual, verifyMethod, in the object's vtable:
 * a method the JIT can take is verified with the JIT's own verifier (CodegenLIR as the code writer) and its
 * LIR is turned into a wasm function by wasm-backend.cpp; anything else goes to AIR's verifyMethod, after
 * which the method also gets a JIT->interpreter entry so compiled code can call it. Compiled with
 * native/avmplus/config/air-features-jit.h (JIT on, AIR's layouts kept; see that file).
 */
#include "avmplus.h"
#include "CodegenLIR.h"
#include "Verifier.h"
#include "Interpreter.h"
#include "InvokerCompiler.h"

using namespace avmplus;
using namespace nanojit;

/* --- statics that the JIT build keeps outside AIR's objects --- */
namespace avmplus {
nanojit::Config Config::njconfig;
JitConfig Config::jitconfig;
bool AvmCore::m_flushBindingCachesNextSweep = false;
OSR *BaseExecMgr::current_osr = NULL;
JITObserver *BaseExecMgr::jit_observer = NULL;
JITNoise BaseExecMgr::noise(0x2b1d);
CodeMgr *PoolObject::codeMgr = NULL;

JITNoise::JITNoise(uint32_t seed) {
  MathUtils::RandomFastInit(&randomSeed, seed);
}

int32_t JITNoise::getValue(int32_t maxValue) {
  return MathUtils::Random(maxValue, &randomSeed);
}

uint32_t JITNoise::getValue32() {
  return uint32_t(MathUtils::GenerateRandomNumber(&randomSeed));
}
}  // namespace avmplus

// never called: wasm-backend.cpp emits its own
extern "C" int reflashed_jit_setjmp_marker(void *, int) {
  return 0;
}

/* --- stats and switches, read by the host --- */
extern "C" {
int reflashed_jit_enabled = 1;
int reflashed_jit_trace = 0;
// [0] compiled, [1] interpreted (JIT declined), [2] JIT failed, [3] interface lookups
uint32_t reflashed_jit_stats[4];
}

/* --- interface calls (AIR has no IMT) --- */
namespace avmplus {
struct IfaceSite {
  VTable *vt;
  MethodEnv *env;
  MethodInfo *im;
  IfaceSite *next;
};

static IfaceSite *g_sites = NULL;

void *reflashed_jit_newIfaceSite(MethodInfo *m) {
  IfaceSite *s = new (PoolObject::codeMgr->allocator) IfaceSite();
  s->vt = NULL;
  s->env = NULL;
  s->im = m;
  s->next = g_sites;
  g_sites = s;
  return s;
}

// JIT calls to a method that returns a Number (CodegenLIR, REFLASHED_JIT): a new MethodEnv's entry is
// BaseExecMgr::delegateInvoke, which returns an Atom; in wasm an indirect call must match the callee's type,
// so resolve the entry first (as delegateInvoke does), then call it as a Number-returning function.
double reflashed_jit_dcall(MethodEnv *env, int32_t argc, uint32_t *ap) {
  if (env->_implGPR == BaseExecMgr::delegateInvoke) {
    env->_implGPR = env->method->_implGPR;
  }
  return (*env->_implFPR)(env, argc, ap);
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
}  // namespace avmplus

/* --- JIT <-> interpreter entry points --- */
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

/* --- verification --- */
typedef void (*VerifyMethodFn)(BaseExecMgr *, MethodInfo *, Toplevel *, AbcEnv *);
static VerifyMethodFn reflashed_verifyMethod;
static void *g_vtable[16];

static void jitVerifyCommon(BaseExecMgr *self, MethodInfo *m, MethodSignaturep ms, Toplevel *toplevel,
                            AbcEnv *abc_env, CodeWriter *const coder) {
  AvmCore *core = self->core;
  CodeWriter *volatile vcoder = coder;
  Verifier verifier(m, ms, toplevel, abc_env);
  TRY(core, kCatchAction_Rethrow) {
    verifier.verify(vcoder);
  }
  CATCH(Exception * exception) {
    verifier.~Verifier();
    vcoder->cleanup();
    core->throwException(exception);
  }
  END_CATCH
  END_TRY
}

static bool tryJit(BaseExecMgr *self, MethodInfo *m, Toplevel *toplevel, AbcEnv *abc_env) {
  if (!reflashed_jit_enabled || m->isNative() || m->hasFailedJit()) {
    return false;
  }
  m->resolveSignature(toplevel);
  MethodSignaturep ms = m->getMethodSignature();
  if (CodegenLIR::jitWillFail(ms) || m->isStaticInit()) {
    return false;
  }
  GprMethodProc code;
  {
    CodegenLIR jit(m, ms, toplevel, NULL, &BaseExecMgr::noise);
    jitVerifyCommon(self, m, ms, toplevel, abc_env, &jit);
    code = jit.emitMD();
  }
  if (!code) {
    m->setHasFailedJit();
    reflashed_jit_stats[2]++;
    return false;
  }
  m->_isInterpImpl = 0;
  m->_isJitImpl = 1;
  m->_apply_fastpath = 1;
  m->_implGPR = code;
  // a compiled invoker (unbox/coerce the args, call, box the result) for calls from the interpreter and
  // late-bound calls; the generic one otherwise
  AtomMethodProc inv = NULL;
  if (InvokerCompiler::canCompileInvoker(m)) {
    inv = InvokerCompiler::compile(m);
  }
  m->_invoker = inv ? inv : BaseExecMgr::invokeGeneric;
  reflashed_jit_stats[0]++;
  return true;
}

extern "C" int printf(const char *, ...);

static void verifyMethod(BaseExecMgr *self, MethodInfo *m, Toplevel *toplevel, AbcEnv *abc_env) {
  if (reflashed_jit_trace & 3) {
    printf("jit: verify %p native=%d\n", (void *)m, (int)m->isNative());
  }
  if (tryJit(self, m, toplevel, abc_env)) {
    return;
  }
  reflashed_verifyMethod(self, m, toplevel, abc_env);
  if (m->_isInterpImpl) {
    // AIR leaves _implGPR NULL for interpreted methods; JIT code calls through it with unboxed args.
    MethodSignaturep ms = m->getMethodSignature();
    bool fpr = ms->returnTraitsBT() == BUILTIN_number;
    if (m->isConstructor()) {
      m->_implGPR = fpr ? (GprMethodProc)initInterpFPR : initInterpGPR;
    } else {
      m->_implGPR = fpr ? (GprMethodProc)interpFPR : interpGPR;
    }
    if (!m->isNative()) {
      reflashed_jit_stats[1]++;
    }
  }
}

/* Binding caches and interface sites hold VTable/Traits pointers in unmanaged memory; drop them at every
   sweep so a freed and reused address can never hit. */
class JitSweepCallback : public MMgc::GCCallback {
public:
  JitSweepCallback(MMgc::GC *gc) : MMgc::GCCallback(gc) {}

  virtual void presweep() {
    if (PoolObject::codeMgr) {
      PoolObject::codeMgr->flushBindingCaches();
    }
    for (IfaceSite *s = g_sites; s; s = s->next) {
      s->vt = NULL;
    }
  }
};

/* There is one thread, so what Flash does from others is done from the check at every loop's back edge: a
   script is stopped after 15 seconds (#1502, then #1503), and workers (platform/system/worker_threads.c) get
   their turn. Compiled code counts in reflashed_poll_left and comes to handleInterruptToplevel once in a
   while; the interpreter comes at every turn, because `interrupted` is left at SafepointPoll. */
extern "C" {
bool reflashed_is_main(void);
void reflashed_thread_core(void *core);
bool reflashed_slice_poll(void);
void reflashed_yield_gate(void);

// GC -> CorePlayer
void *reflashed_core_player(void *core) {
  return core ? *(void **)((char *)((AvmCore *)core)->gc + 836) : 0;
}

void reflashed_core_arm(void *core) {
  AvmCore *c = (AvmCore *)core;
  if (c->interrupted == AvmCore::NotInterrupted) {
    c->interrupted = AvmCore::SafepointPoll;
  }
}

AvmCore *reflashed_main_core;
extern int reflashed_poll_left;

// a wait on the main thread that nothing can end (the page called straight into the player): the script ends
// as after a timeout
void reflashed_main_deadlock(void) {
  if (reflashed_main_core) {
    reflashed_main_core->raiseInterrupt(AvmCore::ScriptTimeout);
    reflashed_poll_left = 0;
  }
}
}
// PlayerAvmCore's timer thread (ScriptTimeoutProc) as a look at its deadline. Its fields: 2036 the deadline,
// 2044 a script runs, 2045 the clock stands
uint32_t GetProcessTime();
extern "C" bool
reflashed_timeout_off(AvmCore *) __asm__("_ZN7avmplus13PlayerAvmCore23IsScriptTimeoutDisabledEv");
// milliseconds more than usual (platform/page/page_api.c)
extern "C" int reflashed_script_extra;
int reflashed_script_extra;

extern "C" void reflashed_script_timeout(void *core) {
  char *c = (char *)core;
  if (c && c[2044] && !c[2045] &&
      (int64_t)GetProcessTime() > (int64_t) * (uint32_t *)(c + 2036) + reflashed_script_extra &&
      !reflashed_timeout_off((AvmCore *)core)) {
    ((AvmCore *)core)->raiseInterrupt(AvmCore::ScriptTimeout);
  }
}

// (AIR's is weak: native/retarget/weak-symbols.txt)
void AvmCore::handleInterruptToplevel(Toplevel *toplevel, bool canUnwindStack) {
  AvmCore *core = toplevel->core();
  if (core->interrupted == SafepointPoll || core->interrupted == NotInterrupted) {
    if (reflashed_slice_poll()) {
      reflashed_yield_gate();
    }
    InterruptReason reason = core->pending_interrupt != NotInterrupted ? core->pending_interrupt
                                                                       : core->interrupted;
    if (reason == NotInterrupted || reason == SafepointPoll || !canUnwindStack) {
      return;
    }
    core->interrupted = reason == ScriptTimeout ? SafepointPoll : NotInterrupted;
    core->pending_interrupt = NotInterrupted;
    core->interrupt(toplevel, reason);
  }
  InterruptReason reason = core->interrupted;
  core->interrupted = NotInterrupted;
  if (canUnwindStack) {
    core->pending_interrupt = NotInterrupted;
    core->interrupt(toplevel, reason);
  } else {
    core->pending_interrupt = reason;
  }
}

void AvmCore::setStackLimit(uintptr_t p) {
  stack_limit = p;
  if (interrupted == NotInterrupted || interrupted == SafepointPoll) {
    minstack = p;
  }
}

extern "C" void reflashed_jit_init(AvmCore *core) {
  nanojit::Config &nj = avmplus::Config::njconfig;
  nj.cseopt = true;
  nj.soft_float = false;
  nj.arm_vfp = true;
  nj.arm_arch = 7;
  nj.harden_function_alignment = false;
  nj.harden_nop_insertion = false;
  avmplus::Config::jitconfig = JitConfig();
  // one for the movie and its workers
  if (!PoolObject::codeMgr) {
    PoolObject::codeMgr = mmfx_new(CodeMgr(&nj));
  }
  new JitSweepCallback(core->GetGC());
  reflashed_thread_core(core);
  reflashed_core_arm(core);

  // Swap BaseExecMgr::verifyMethod (the last slot of the primary vtable) for ours. core->exec is the
  // ExecMgr base at +4; the primary vtable belongs to the whole BaseExecMgr.
  if (!core->exec) {
    return;  // called before initBuiltinPool: nothing to hook
  }
  BaseExecMgr *bem = static_cast<BaseExecMgr *>(core->exec);
  void **vptr = *(void ***)bem;
  const int nslots = 11;  // primary vtable after offset-to-top and RTTI: 11 function slots in AIR's
  for (int i = 0; i < nslots; i++) {
    g_vtable[i] = vptr[i];
  }
  reflashed_verifyMethod = (VerifyMethodFn)vptr[nslots - 1];
  g_vtable[nslots - 1] = (void *)verifyMethod;
  *(void ***)bem = g_vtable;
  if (reflashed_jit_trace & 3) {
    printf("jit: init, exec %p vtable %p slot %p\n", (void *)bem, (void *)vptr, vptr[nslots - 1]);
  }
}

/* Test/diagnostic entry: JIT-compile every not-yet-verified method of the builtin pool (and install the
   code), so the front end and the back end see the whole builtin library. Returns compiled count; failures go
   to reflashed_jit_stats[2] (and are reported with reflashed_jit_trace). */
extern "C" int reflashed_jit_compile_all(Toplevel *toplevel) {
  AvmCore *core = toplevel->core();
  BaseExecMgr *bem = static_cast<BaseExecMgr *>(core->exec);
  PoolObject *pool = core->builtinPool;
  AbcEnv *abcEnv = toplevel->abcEnv();
  int n = 0;
  for (uint32_t i = 0; i < pool->methodCount(); i++) {
    MethodInfo *m = pool->getMethodInfo(i);
    if (!m || m->isNative() || !m->hasMethodBody() || m->isStaticInit() || m->_isVerified || m->_isJitImpl ||
        m->hasFailedJit()) {
      continue;
    }
    Traits *dt = m->declaringTraits();
    if (!dt || !dt->isResolved()) {
      continue;
    }
    TRY(core, kCatchAction_Ignore) {
      if (tryJit(bem, m, toplevel, abcEnv)) {
        n++;
      } else if (reflashed_jit_trace & 3) {
        printf("jit: builtin method %u not compiled\n", i);
      }
    }
    CATCH(Exception * e) {
      (void)e;
      reflashed_jit_stats[2]++;
      if (reflashed_jit_trace & 3) {
        printf("jit: builtin method %u threw while compiling\n", i);
      }
    }
    END_CATCH
    END_TRY
  }
  return n;
}

/* The AIR player's PlayerAvmCore calls this in place of AvmCore::initBuiltinPool
   (native/retarget/ir-patches.txt), so the JIT is in place before the first method is verified. */
extern "C" void reflashed_jit_initBuiltinPool(AvmCore *core, int builtinVersion) {
  if (reflashed_is_main()) {
    reflashed_main_core = core;
  }
  core->initBuiltinPool(builtinVersion);
  reflashed_jit_init(core);
}

/* Uncaught ActionScript errors: AIR's release player only turns them into an UncaughtErrorEvent, so the
   browser build also prints them ("[as3] uncaught ..."). PlayerAvmCore's calls to _uncaughtException come
   here (native/retarget/ir-patches.txt). */
extern "C" void reflashed_jit_uncaught_real(AvmCore *, Exception *, void *, void *, void *) __asm__(
    "_ZN7avmplus13PlayerAvmCore18_uncaughtExceptionEPNS_"
    "9ExceptionEP15SecurityContextPNS_14PlayerToplevelEP12ScriptPlayer");

extern "C" void reflashed_jit_uncaught(AvmCore *core, Exception *e, void *sc, void *tl, void *sp) {
  // terminate() closed the channel a worker waited for: it runs no more
  if (core->interrupted == AvmCore::ExternalInterrupt ||
      core->pending_interrupt == AvmCore::ExternalInterrupt) {
    return;
  }
  static int n = 0;
  if (e && n++ < 50) {
    String *s = NULL;
    TRY(core, kCatchAction_Ignore) {
      s = core->string(e->atom);
    }
    CATCH(Exception * ex) {
      (void)ex;
      s = NULL;
    }
    END_CATCH END_TRY StUTF8String u(s ? s : core->kEmptyString);
    printf("[as3] uncaught %s\n", u.c_str());
  }
  reflashed_jit_uncaught_real(core, e, sc, tl, sp);
}

/* Every error the engine throws, caught or not, when reflashed_jit_trace has bit 4: "[as3] throw <id> <args>"
   (AvmCore's definition of throwErrorV is renamed to reflashed_jit_throwErrorV_real by
   native/retarget/ir-patches.txt). */
extern "C" void reflashed_jit_throwErrorV_real(AvmCore *, ClassClosure *, int, String *, String *, String *);

__attribute__((weak)) void AvmCore::throwErrorV(ClassClosure *type, int id, String *a1, String *a2,
                                                String *a3) {
  if (reflashed_jit_trace & 4) {
    StUTF8String s1(a1 ? a1 : kEmptyString), s2(a2 ? a2 : kEmptyString), s3(a3 ? a3 : kEmptyString);
    printf("[as3] throw %d [%s] [%s] [%s]\n", id, s1.c_str(), s2.c_str(), s3.c_str());
    int k = 0;  // the ActionScript methods on the stack (innermost first)
    for (MethodFrame *f = currentMethodFrame; f && k < 8; f = f->next, k++) {
      MethodEnv *e = f->env();
      if (!e) {
        continue;
      }
      Stringp n = e->method->getMethodName();
      StUTF8String u(n ? n : kEmptyString);
      printf("[as3]   at %s\n", u.c_str());
    }
  }
  reflashed_jit_throwErrorV_real(this, type, id, a1, a2, a3);
}

/* Every ABC a movie brings comes through here (AvmCore's call to AbcParser::decodeAbc,
   native/retarget/ir-patches.txt): the page is told when one names createWorker, since the main thread can
   wait for a worker only in a turn that began on a stack of its own (src/player/host/engine/threads.ts). */
extern "C" __attribute__((import_module("env"), import_name("host_thread_code"))) void host_thread_code(void);
extern "C" PoolObject *reflashed_decode_abc_real(
    AvmCore *, ScriptBuffer *, Toplevel *, Domain *, const NativeInitializer *,
    uint32_t) __asm__("_ZN7avmplus9AbcParser9decodeAbcEPNS_7AvmCoreENS_12ScriptBufferEPNS_"
                      "8ToplevelEPNS_6DomainEPKNS_17NativeInitializerENS_10ApiVersionE");

extern "C" PoolObject *reflashed_decode_abc(AvmCore *core, ScriptBuffer *code, Toplevel *tl, Domain *d,
                                            const NativeInitializer *natives, uint32_t api) {
  static bool told = false;
  if (!natives && !told) {
    // as the constant pool has it, its length first
    static const char name[] = "\x0c"
                               "createWorker";
    const uint8_t *p = code->getBuffer(), *end = p + code->getSize() - 13;
    while (p < end && (p = (const uint8_t *)memchr(p, name[0], end - p)) != NULL) {
      if (!memcmp(p, name, 13)) {
        told = true;
        host_thread_code();
        break;
      }
      p++;
    }
  }
  return reflashed_decode_abc_real(core, code, tl, d, natives, api);
}
