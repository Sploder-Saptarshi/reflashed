// host.cpp: minimal embedding of AIR 32's AVM2 (from its iOS bitcode) for wasm.
// Compiled as armv7-apple-ios against the avmplus headers patched to AIR's layouts (see hcc.sh).
#include "avmplus.h"
using namespace avmplus;

extern "C" void host_write(int fd, const char *p, int n);
static void out(const char *s) { host_write(1, s, (int)VMPI_strlen(s)); }

namespace airhost {

class HostToplevel : public Toplevel {
public:
    explicit HostToplevel(AbcEnv *e) : Toplevel(e) {}
    virtual GCRef<ClassClosure> workerClass() const { return GCRef<ClassClosure>(); }
    virtual GCRef<ClassClosure> workerDomainClass() const { return GCRef<ClassClosure>(); }
};

class HostCodeContext : public CodeContext {
public:
    HostCodeContext(DomainEnv *e, const BugCompatibility *b) : CodeContext(e, b) {}
};

class HostCore : public AvmCore {
public:
    explicit HostCore(MMgc::GC *gc) : AvmCore(gc, kApiVersionSeries_AIR) {}
    virtual Toplevel *createToplevel(AbcEnv *abcEnv) { return new (GetGC(), MMgc::kExact) HostToplevel(abcEnv); }
    virtual ApiVersion getDefaultAPI() { return kApiVersionLatest[kApiVersionSeries_AIR]; }
    virtual void interrupt(Toplevel *, InterruptReason) {}
    virtual void stackOverflow(Toplevel *env) { env->throwError(kStackOverflowError); }
};

// Keeps the host's pointers visible to MMgc (GCRoot is scanned conservatively).
class HostRoots : public MMgc::GCRoot {
public:
    explicit HostRoots(MMgc::GC *gc) : MMgc::GCRoot(gc), toplevel(0), userContext(0) {}
    Toplevel *toplevel;
    CodeContext *userContext;
};

static MMgc::GC *g_gc;
extern "C" uintptr_t rt_stack_low(void);
// The stack grows down to rt_stack_low(); keep 128 KB for native frames below the AS3 limit.
static uintptr_t stackLimit() { return rt_stack_low() + 128 * 1024; }
static HostCore *g_core;
static HostRoots *g_roots;

struct CCCreator : public AvmCore::ICodeContextCreator {
    MMgc::GC *gc;
    explicit CCCreator(MMgc::GC *g) : gc(g) {}
    virtual CodeContext *create(DomainEnv *d, const BugCompatibility *b) { return new (gc) HostCodeContext(d, b); }
};

static void printAtom(AvmCore *core, Atom a) {
    StUTF8String s(core->string(a));
    out(s.c_str());
    out("\n");
}

}  // namespace airhost
using namespace airhost;

// The JIT (airwasm/jit) is linked in only for JIT builds.
extern "C" void airjit_init(avmplus::AvmCore*) __attribute__((weak));
extern "C" int airjit_compile_all(avmplus::Toplevel*) __attribute__((weak));

// Test hook: JIT-compile the whole builtin library now (returns methods compiled, -1 without a JIT).
extern "C" __attribute__((used, visibility("default"))) int air_jit_all() {
    if (!airjit_compile_all) return -1;
    MMGC_ENTER_RETURN(0);
    MMGC_GCENTER(g_gc);
    return airjit_compile_all(g_roots->toplevel);
}

// GC knobs for testing, set by the host before air_init: mode (0 = default, 1 disable, 2 greedy,
// 3 incremental, 4 non-incremental), drc (-1 = default, 0 off, 1 on).
extern "C" { __attribute__((used, visibility("default"))) int air_gc_mode = 0, air_gc_drc = -1; }

extern "C" __attribute__((used, visibility("default"))) int air_init() {
    MMgc::GCHeap::EnterLockInit();
    MMgc::GCHeapConfig conf;
    MMgc::GCHeap::Init(conf);
    MMGC_ENTER_RETURN(0);   // EnterFrame: MMgc's per-thread context (GC::GC and GCAutoEnter read it)
    MMgc::GCConfig gcconf;
    if (air_gc_mode) gcconf.mode = (MMgc::GCConfig::GCMode)air_gc_mode;
    if (air_gc_drc >= 0) gcconf.drc = air_gc_drc != 0;
    g_gc = new MMgc::GC(MMgc::GCHeap::GetGCHeap(), gcconf);
    int ok = 0;
    {
        MMGC_GCENTER(g_gc);
        g_core = new HostCore(g_gc);
        g_roots = new HostRoots(g_gc);
        HostCore *core = g_core;
        TRY(core, kCatchAction_ReportAsError) {
            core->setStackLimit(stackLimit());
            core->initBuiltinPool(0);          // creates core->exec
            if (airjit_init) airjit_init(core);
            CCCreator ccc(g_gc);
            Toplevel *top = core->initToplevel(ccc);
            Domain *userDomain = Domain::newDomain(core, core->builtinDomain);
            DomainEnv *userEnv = DomainEnv::newDomainEnv(core, userDomain, top->domainEnv());
            g_roots->toplevel = top;
            g_roots->userContext = new (g_gc) HostCodeContext(userEnv, top->abcEnv()->codeContext()->bugCompatibility());
            ok = 1;
        }
        CATCH(Exception *e) {
            out("air_init: exception: ");
            printAtom(core, e->atom);
        }
        END_CATCH
        END_TRY
    }
    return ok;
}

extern "C" __attribute__((used, visibility("default"))) void *air_alloc(int n) { return VMPI_alloc(n); }

// Runs one ABC block; prints the script's return value (or the error) and returns 1 on success.
extern "C" __attribute__((used, visibility("default"))) int air_run(const uint8_t *abc, int len) {
    int ok = 0;
    MMGC_ENTER_RETURN(0);
    MMGC_GCENTER(g_gc);
    HostCore *core = g_core;
    TRY(core, kCatchAction_ReportAsError) {
        core->setStackLimit(stackLimit());
        ScriptBuffer code(new (g_gc) ReadOnlyScriptBufferImpl(abc, len));
        Atom r = core->handleActionBlock(code, 0, g_roots->toplevel, NULL, g_roots->userContext, core->getDefaultAPI());
        out("result: ");
        printAtom(core, r);
        ok = 1;
    }
    CATCH(Exception *e) {
        out("error: ");
        printAtom(core, e->atom);
    }
    END_CATCH
    END_TRY
    return ok;
}
