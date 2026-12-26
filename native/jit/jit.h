// What the files that join avmplus's JIT and AIR share.
#pragma once
#include "avmplus.h"
#include "CodegenLIR.h"
#include "Interpreter.h"

extern "C" {
int printf(const char *, ...);

// Read and set by the page (src/player/options.ts)
extern int reflashed_jit_enabled;
extern int reflashed_jit_trace;  // 1, 2: what is compiled; 4: every error that is thrown
extern uint32_t reflashed_jit_stats[4];  // methods compiled, interpreted, failed; interface lookups

extern avmplus::AvmCore *reflashed_main_core;
void reflashed_core_arm(void *core);
}

namespace avmplus {
void forgetInterfaceCalls();
double reflashed_jit_dcall(MethodEnv *env, int32_t argc, uint32_t *ap);
void resolveNumberMethod(MethodEnv *env);
}  // namespace avmplus

/** What compiled code calls for a method that the interpreter runs */
avmplus::GprMethodProc interpreterEntry(avmplus::MethodInfo *method);
