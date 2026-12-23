# The native side: the AIR 32 engine on WebAssembly

AIR 32.0.0.116's iOS runtime (`libRuntimeInterpreter.arm-air.a`, armv7 bitcode) retargeted to wasm32,
with a small host written against the open-source avmplus headers (github.com/adobe/avmplus,
commit 858d034, MPL 2.0) patched to AIR's exact layouts.

- `avmplus-air32.patch`: header changes so avmplus lays out like AIR 32 (checked by
  `reflashed/analysis/check_layouts.py` and `reflashed/analysis/check_vtables.py` against AIR's IR).
- `avmcfg/`: feature and partition settings matching AIR's build.
- `dsys/`: minimal Darwin armv7 C headers (types and sizes as on iOS) for compiling the host.
- `compile-avmplus.sh`: compile host C++ as armv7-apple-ios bitcode, which then goes through the same
  FreezeLayout + retarget path as AIR's own modules.

Nothing from the AIR SDK is committed; see docs/HOWTO.md for how to extract it.
