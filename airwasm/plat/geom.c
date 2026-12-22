// Geometry as Flash Player has it.
// CorePlayer's API version (field 295) is the movie's in AIR, and always the newest in Flash Player, which gives localToGlobal, getBounds
// and the hit tests one behaviour for every SWF version. irpatch.txt makes splayer, sobject, telesocket and urlstream read this one instead.
// 76: AIR 32's kApiVersion_VM_INTERNAL, as CorePlayer's constructor sets it.
int air_newest_api = 76;
// LocalToGlobalBoundingBox (hitTestObject, hitTestPoint without shapeFlag): the raster's antialiasing factor belongs to the bounds of
// objects under the stage only; those of others are twips already.
void _Z14GetBoundingBoxN4MMgc5GCAPI5GCRefI7SObjectEEP5SRECTbbb(int obj, int *r, _Bool world, _Bool b, _Bool c);
void air_orig_LocalToGlobalBoundingBox(void *cp, int obj, int *r, _Bool b);
int _ZNK7SObject10GetDisplayEv(int obj);
void _ZN10CorePlayer24LocalToGlobalBoundingBoxEN4MMgc5GCAPI5GCRefI7SObjectEEP5SRECTb(void *cp, int obj, int *r, _Bool b) {
  int d = obj ? _ZNK7SObject10GetDisplayEv(obj) : 0, root = d ? *(int *)(d + 328) : 0, o = obj;   // DisplayList: the root object
  while (o && o != root) o = *(int *)(o + 12);   // SObject: its parent
  if (obj && !o) _Z14GetBoundingBoxN4MMgc5GCAPI5GCRefI7SObjectEEP5SRECTbbb(obj, r, 1, 0, 0);
  else air_orig_LocalToGlobalBoundingBox(cp, obj, r, b);
}
