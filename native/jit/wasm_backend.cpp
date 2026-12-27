// The JIT's back end: makes a wasm module of a method and has the page compile it (host_jit_compile), which
// places it in the function table.
#include "method_compiler.h"

// Instantiates `shared`, when there is one, with `constants` for its table, and takes `bytes` for the module
// of many methods that replaces it later
extern "C" int host_jit_compile(const uint8_t *bytes, int len, const uint8_t *shared, int sharedLen,
                                const uint8_t *constants);
uint32_t reflashed_jit_wstats[4];

namespace {

// wasm signature of a call, from a CallInfo (an indirect call's first argument is the target)
struct Sig {
  uint8_t ret;
  uint8_t nargs;
  uint8_t args[16];
};

// The call signatures of every method compiled so far, in order of first use. All modules number their types
// alike (T_* first, then these), so the page can put the bodies of many modules into one without rewriting
// them (src/player/host/engine/wasm-merge.ts).
// Larger methods seldom have the shape of another
const uint32_t MAX_SHARED_BYTES = 4096;

Sig *allSigs;
int nAllSigs, capAllSigs;

uint8_t valueType(ArgType t) {
  return t == ARGTYPE_D ? F64 : I32;
}

void addFunctionType(WasmBytes &types, const uint8_t *params, uint32_t count, uint8_t result) {
  types.b(0x60);
  types.u(count);
  types.bytes(params, count);
  if (result == VOIDT) {
    types.u(0);
  } else {
    types.u(1);
    types.b(result);
  }
}

// An import from the player (src/player/host/engine/jit.ts); `kind` is what the format says of its type.
void addImport(WasmBytes &imports, const char *name, const uint8_t *kind, uint32_t length) {
  imports.str("e");
  imports.str(name);
  imports.bytes(kind, length);
}

}  // namespace

int MethodCompiler::signatureIndex(const CallInfo *ci) {
  ArgType at[MAXARGS];
  uint32_t argc = ci->getArgTypes(at);  // right-to-left
  Sig s;
  s.ret = ci->returnType() == ARGTYPE_V ? VOIDT : valueType(ci->returnType());
  uint32_t first = ci->isIndirect() ? 1 : 0;  // leftmost argument is the target
  s.nargs = 0;
  for (int32_t i = (int32_t)argc - 1 - (int32_t)first; i >= 0; i--) {
    if (at[i] == ARGTYPE_F || at[i] == ARGTYPE_F4) {
      fail("arg type");
      return 0;
    }
    if (s.nargs >= 16) {
      fail("too many args");
      return 0;
    }
    s.args[s.nargs++] = valueType(at[i]);
  }
  int k = 0;
  while (k < nAllSigs && !(allSigs[k].ret == s.ret && allSigs[k].nargs == s.nargs &&
                           !memcmp(allSigs[k].args, s.args, s.nargs))) {
    k++;
  }
  if (k == nAllSigs) {
    if (nAllSigs == capAllSigs) {
      int cap = capAllSigs ? capAllSigs * 2 : 64;
      Sig *p = (Sig *)realloc(allSigs, cap * sizeof(Sig));
      if (!p) {
        fail("out of memory");
        return 0;
      }
      allSigs = p;
      capAllSigs = cap;
    }
    allSigs[nAllSigs++] = s;
  }
  if (k >= nsigs) {
    nsigs = k + 1;
  }
  return T_SIGS + k;
}

void MethodCompiler::writeModule(WasmBytes &m) {
  static const uint8_t header[] = {0, 'a', 's', 'm', 1, 0, 0, 0};
  m.bytes(header, sizeof header);

  // T_*, then the call signatures
  WasmBytes types;
  static const uint8_t methodParams[] = {I32, I32, I32};
  types.u(T_SIGS + nsigs);
  addFunctionType(types, methodParams, 3, I32);
  addFunctionType(types, methodParams, 3, F64);
  addFunctionType(types, methodParams, 1, VOIDT);
  for (int k = 0; k < nsigs; k++) {
    addFunctionType(types, allSigs[k].args, allSigs[k].nargs, allSigs[k].ret);
  }
  m.section(TYPES, types);

  // the same in every module
  WasmBytes imports;
#ifdef REFLASHED_THREADS
  static const uint8_t memory[] = {0x02, 3 /* shared */, 1,
                                   0x80, 0x80,           0x02 /* 32768 pages at most, as player.sh says */};
#else
  static const uint8_t memory[] = {0x02, 0, 1 /* page at least */};
#endif
  static const uint8_t table[] = {0x01, 0x70 /* funcref */, 0, 0};
  static const uint8_t stackPointer[] = {0x03, I32, 1 /* mutable */};
  static const uint8_t longjmp[] = {0x04, 0, T_TAG};
  static const uint8_t constantsAt[] = {0x03, I32, 0 /* not mutable */};
  imports.u(shared ? 5 : 4);
  addImport(imports, "m", memory, sizeof memory);
  addImport(imports, "t", table, sizeof table);
  addImport(imports, "sp", stackPointer, sizeof stackPointer);
  addImport(imports, "lj", longjmp, sizeof longjmp);
  if (shared) {
    addImport(imports, "k", constantsAt, sizeof constantsAt);
  }
  m.section(IMPORTS, imports);

  WasmBytes functions;
  functions.u(1);
  functions.u(fnRet == F64 ? T_FN_F64 : T_FN_I32);
  m.section(FUNCTIONS, functions);

  WasmBytes exports;
  exports.u(1);
  exports.str("f");
  exports.b(0);  // a function
  exports.u(0);
  m.section(EXPORTS, exports);

  // the fixed locals after the parameters, then those of the values
  WasmBytes function;
  function.u(6);
  function.u(L_TMP64 - L_BB);
  function.b(I32);
  function.u(1);
  function.b(I64);
  function.u(nI32);
  function.b(I32);
  function.u(nF64);
  function.b(F64);
  function.u(nVarI32);
  function.b(I32);
  function.u(nVarF64);
  function.b(F64);
  function.bytes(code.p, code.n);

  WasmBytes codes;
  codes.u(1);
  codes.u(function.n);
  codes.bytes(function.p, function.n);
  m.section(CODE, codes);
}

namespace avmplus {
// The method's entry point, or NULL: AIR's interpreter has to run it.
GprMethodProc reflashed_jit_assemble(Fragment *frag, MethodInfo *info, Allocator &alloc) {
  MethodCompiler method(alloc);
  bool ok = method.analyse(frag);
  // a method that only ever throws has no return to tell its type; its callers go by its signature
  if (!method.returns && info->getMethodSignature()->returnTraitsBT() == BUILTIN_number) {
    method.fnRet = F64;
  }
  if (ok) {
    method.writeBody();
    ok = method.ok;
  }
  if (!ok) {
    reflashed_jit_wstats[3]++;
    if (reflashed_jit_trace & 3) {
      printf("jit: back end declined %p: %s\n", (void *)info, method.why ? method.why : "?");
    }
    return NULL;
  }

  WasmBytes module;
  method.writeModule(module);
  reflashed_jit_wstats[0] += module.n;
  WasmBytes shared;
  if (module.n <= MAX_SHARED_BYTES) {
    method.shared = true;
    method.code.n = 0;
    method.writeBody();
    method.writeModule(shared);
  }
  int entry = host_jit_compile(module.p, (int)module.n, shared.p, (int)shared.n, method.constants.p);
  if (shared.n) {
    method.constants.p =
        NULL;  // the compiled code reads it as long as it exists, which is as long as the player
  }
  if (entry <= 0) {
    reflashed_jit_wstats[3]++;
    return NULL;
  }
  return (GprMethodProc)(uintptr_t)entry;
}
}  // namespace avmplus
