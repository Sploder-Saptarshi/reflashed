/* Puts the avmplus JIT front end (CodegenLIR) beside AIR 32's interpreter library.
 *
 * AIR's BaseExecMgr has no JIT. We keep its code and swap one virtual, verifyMethod, in the object's vtable:
 * a method the JIT can take is verified with the JIT's own verifier (CodegenLIR as the code writer) and its
 * LIR is turned into a wasm function by wasm-backend.cpp; anything else goes to AIR's verifyMethod, after
 * which the method also gets a JIT->interpreter entry so compiled code can call it. Compiled with
 * native/avmplus/config/air-features-jit.h (JIT on, AIR's layouts kept; see that file).
 */
#include "jit.h"
#include "Verifier.h"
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
    m->_implGPR = interpreterEntry(m);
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
    forgetInterfaceCalls();
  }
};

extern "C" {
bool reflashed_is_main(void);
void reflashed_thread_core(void *core);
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
