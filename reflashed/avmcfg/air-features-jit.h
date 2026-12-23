/* JIT translation units (CodegenLIR, nanojit LIR, our wasm backend and exec glue): AIR's feature set with
   the JIT turned on. REFLASHED_JIT gates out the fields a JIT build adds, so every class keeps the layout of
   AIR's interpreter library; the JIT keeps that state in its own tables instead (reflashed/jit). */
#define REFLASHED_JIT 1
#define AVMFEATURE_DEBUGGER 1
#define AVMFEATURE_JIT 1
#define AVMFEATURE_OSR 0
#define AVMFEATURE_COMPILEPOLICY 0
#define AVMFEATURE_HALFMOON 0
#define AVMFEATURE_AOT 0
#define AVMFEATURE_HALFMOON_AOT_RUNTIME 0
#define AVMFEATURE_EVAL 0
#define AVMFEATURE_WORDCODE_INTERP 0
#define AVMFEATURE_ABC_INTERP 1
#define AVMFEATURE_TELEMETRY 1
#define AVMFEATURE_MEMORY_PROFILER 0
