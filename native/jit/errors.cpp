// ActionScript errors on the console
#include "jit.h"

using namespace avmplus;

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
