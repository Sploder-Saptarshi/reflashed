/* Looks for workers in the code that a movie brings.
 *
 * Every ABC a movie brings comes through here (AvmCore's call to AbcParser::decodeAbc,
 * native/retarget/ir-patches.txt): the page is told when one names createWorker, since the main thread can
 * wait for a worker only in a turn that began on a stack of its own (src/player/host/engine/threads.ts).
 */
#include "jit.h"

using namespace avmplus;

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
