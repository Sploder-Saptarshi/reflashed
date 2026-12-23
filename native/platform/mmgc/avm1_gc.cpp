// The MMgc calls of the code lifted from Flash Player 35 (native/avm1/tables/lift_tables.py, fp35lift). FP35
// compiled MMgc's inline functions out of line, with debug checks; AIR inlined them, so they exist in no AIR
// module. Lifting FP35's copies would run FP35's debug GC code on AIR's heap, so the lifted code calls these
// instead: the same avmplus inline functions, compiled against AIR's configuration (compile-avmplus.sh) so
// that they work on AIR's GC. Each is defined as fp35mm__<FP35 name>; the build drops the prefix
// (native/build/player.sh), so that the lifted code's calls, which carry FP35's mangled names (size_t is
// `unsigned long`, an `m`), land here.
#include "MMgc.h"

using namespace MMgc;

extern "C" {

void _ZN4MMgc12SystemDeleteEPv(void *);

void fp35mm___ZN4MMgc8RCObject12IncrementRefEv(RCObject *o) {
  o->IncrementRef();
}

void fp35mm___ZN4MMgc8RCObject12DecrementRefEv(RCObject *o) {
  o->DecrementRef();
}

GC *fp35mm___ZN4MMgc2GC11GetActiveGCEv() {
  return GC::GetActiveGC();
}

bool fp35mm___ZN4MMgc2GC17IsPointerToGCPageEPKv(GC *gc, const void *item) {
  return gc->IsPointerToGCPage(item);
}

// GCFinalizedObject::operator new(size_t, GC*, GCExactFlag): an exactly traced, finalized object
void *fp35mm___ZN4MMgc17GCFinalizedObjectnwEmPNS_2GCEPNS_17GCExactDummyClassE(size_t size, GC *gc,
                                                                              GCExactFlag f) {
  return GCFinalizedObject::operator new(size, gc, f);
}

void fp35mm___ZN4MMgc18DeleteTaggedScalarEPv(void *p) {
  if (p) {
    DeleteTaggedScalar(p);
  }
}

// Only for the UTF-16 text of CopyUTF8to16 (MMgcDestructTaggedArrayChecked<uint16_t>), which AIR allocates
// with SystemNew, not as a tagged array: freed as one, it corrupted the heap. Null for text that converts to
// nothing.
void fp35mm___ZN4MMgc34DeleteTaggedArrayWithHeaderCheckedEPvbi(void *p, bool, int) {
  if (p) {
    _ZN4MMgc12SystemDeleteEPv(p);
  }
}
}

// ScriptThread::GetVariableName: AIR 32's ScriptThread keeps no variable name (see
// native/avm1/tables/calls.tsv), so the name reads as a new thread's does: undefined, as ScriptAtom's default
// constructor makes it.
class ScriptAtom;
extern "C" ScriptAtom *_ZN10ScriptAtomC1Ev(ScriptAtom *);

extern "C" void fp35mm___ZNK12ScriptThread15GetVariableNameEv(ScriptAtom *ret, void *thread) {
  _ZN10ScriptAtomC1Ev(ret);
}

// ScriptAtom::GetNumber, as AIR 32's inlined copy in CorePlayer::ToNumber reads a number atom: GetData
// resolves an atom that carries its origin, then tag 0 (or a box at address 0) holds an int in the upper 29
// bits, and any other tag a pointer to the double.
extern "C" int _ZNK10ScriptAtom7GetDataEv(const ScriptAtom *);

extern "C" double fp35mm___ZNK10ScriptAtom9GetNumberEv(const ScriptAtom *a) {
  int d = _ZNK10ScriptAtom7GetDataEv(a);
  if ((d & 7) == 0 || (d & ~7) == 0) {
    return (double)(d >> 3);
  }
  return *(const double *)(unsigned long)(d & ~7);
}

// FunctionScriptObject::SetRegisterParameters: see native/avm1/tables/calls.tsv. The record came from FP35's
// mmfx_new (FixedMalloc); AIR's destructor frees its arrays, DeleteTaggedScalar the record itself.
extern "C" void *_ZN19DebugRegisterRecordD1Ev(void *);

extern "C" void fp35mm___ZN20FunctionScriptObject21SetRegisterParametersEP19DebugRegisterRecord(void *self,
                                                                                                void *rec) {
  (void)self;
  if (rec) {
    _ZN19DebugRegisterRecordD1Ev(rec);
    DeleteTaggedScalar(rec);
  }
}
