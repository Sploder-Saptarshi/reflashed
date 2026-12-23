// Replacing level 0 (AS2: loadMovie("as3.swf", _root)) makes a new root object. Flash Player throws the whole
// AS3 VM away at that point and builds a new Stage on the new root; AIR's VM and Stage belong to the window
// and stay, tied to the old root, so an AS3 movie loaded this way had no `stage` and never started. Hand the
// Stage to the new root.
#include <stdint.h>
#include "../../air-names.h"
#define U(a) (*(uint32_t *)(uintptr_t)(a))
void air_orig_CreateRoot(uint32_t dl);
void SObject_SetDisplayObject(uint32_t sobj, uint32_t display);
void GC_WriteBarrier(uint32_t member, uint32_t value);

void DisplayList_CreateRoot(uint32_t dl) {
  uint32_t stage, root;
  air_orig_CreateRoot(dl);
  stage = U(dl + 868);
  root = U(dl + 328);
  if (!stage || !root) {
    return;
  }
  GC_WriteBarrier(stage + 44, root);  // DisplayObject::SetSObject
  SObject_SetDisplayObject(root, stage);
}
