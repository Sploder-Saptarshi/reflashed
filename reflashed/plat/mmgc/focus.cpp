// Flash Player tells the display list when the object that has the focus is destroyed (SObject::Destroy), so
// AS2's onSetFocus handlers and listeners run with (the old object, null); AIR only forgets the object.
// ir-patches.txt calls this in place of the destructor's FreeCache, after which Flash Player does it.
#include "MMgc.h"

using namespace MMgc;

extern "C" {
unsigned _ZNK7SObject10GetDisplayEv(const void *so);
void _ZN7SObject9FreeCacheEv(void *so);
void _ZN11DisplayList14OnFocusChangedEN4MMgc5GCAPI5GCRefI7SObjectEEPN7avmplus6StringE(void *dl, unsigned so,
                                                                                      void *);

void reflashed_destroy_focus(void *so) {
  enum { GC_PLAYER = 836, DL_ROOT = 328, DL_FOCUS = 864, CP_DESTROYED = 2165, CP_DESTROYING = 2399 };

  _ZN7SObject9FreeCacheEv(so);
  GC *gc = GC::GetGC(so);
  char *cp = *(char **)((char *)gc + GC_PLAYER), *dl = (char *)_ZNK7SObject10GetDisplayEv(so);
  if (dl && *(void **)(dl + DL_FOCUS) == so && *(void **)(dl + DL_ROOT) != so && !gc->Collecting() &&
      !cp[CP_DESTROYED] && !cp[CP_DESTROYING]) {
    _ZN11DisplayList14OnFocusChangedEN4MMgc5GCAPI5GCRefI7SObjectEEPN7avmplus6StringE(dl, 0, NULL);
  }
}
}
