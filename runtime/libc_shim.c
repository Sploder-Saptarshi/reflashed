/* cdecl import shims: args are read from the emulated stack ([esp]=ret addr, [esp+4]=arg0 ...). */
#include "rt.h"
#define ARG(n) LD32(esp + 4 + 4 * (n))
__attribute__((import_module("env"), import_name("host_exit"), noreturn)) void host_exit(int);
void imp___libc_start_main(void) {
  u32 main_ = ARG(0), argc = ARG(1), argv = ARG(2);
  esp -= 4; ST32(esp, argv); esp -= 4; ST32(esp, argc); esp -= 4; ST32(esp, 0);  /* args + fake ret */
  call_ind(main_);
  esp += 12;
  host_exit(eax);
}
void imp_exit(void) { host_exit(ARG(0)); }
void imp__exit(void) { host_exit(ARG(0)); }
