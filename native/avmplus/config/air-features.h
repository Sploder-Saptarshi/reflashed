/* Feature set matching AIR 32.0.0.116's iOS interpreter runtime (libRuntimeInterpreter.arm-air.a),
   the AIR build that runs ABC loaded at run time. Checked with native/avmplus/checks/check_layouts.py. */
#ifndef REFLASHED_JIT
#  define AVMFEATURE_DEBUGGER 1
#  define AVMFEATURE_JIT 0
#  define AVMFEATURE_AOT 0
#  define AVMFEATURE_HALFMOON_AOT_RUNTIME 0
#  define AVMFEATURE_EVAL 0
#  define AVMFEATURE_WORDCODE_INTERP 0
#  define AVMFEATURE_ABC_INTERP 1
#  define AVMFEATURE_TELEMETRY 1
#  define AVMFEATURE_MEMORY_PROFILER 0
#endif
