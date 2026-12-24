// What AIR's Stage lacks of Flash Player's
#include "../fields.h"
#include "native_info.h"

// ---- A new level 0

// Replacing level 0 (AS2: loadMovie("as3.swf", _root)) makes a new root object. Flash Player throws the whole
// AS3 VM away at that point and builds a new Stage on the new root; AIR's VM and Stage belong to the window
// and stay, tied to the old root, so an AS3 movie loaded this way had no `stage` and never started. Hand the
// Stage to the new root.

#define DISPLAY_OBJECT_SOBJECT 44  // DisplayObject

void air_orig_CreateRoot(void *display_list);
void SObject_SetDisplayObject(void *sobject, void *display_object);
void GC_WriteBarrier(void *member, void *value);

void DisplayList_CreateRoot(void *display_list) {
  air_orig_CreateRoot(display_list);
  char *stage = FIELD(display_list, DISPLAY_LIST_STAGE, char *);
  void *root = FIELD(display_list, DISPLAY_LIST_ROOT, void *);
  if (stage && root) {
    GC_WriteBarrier(stage + DISPLAY_OBJECT_SOBJECT, root);  // DisplayObject::SetSObject
    SObject_SetDisplayObject(root, stage);
  }
}

// ---- ActionScript 1 and 2's Stage properties

// SWF 5 and 6 movies call them without a thread; Flash Player then uses the player's display list
// (CorePlayer::GetFirstDisplayList), AIR the current AS3 security context's, which such a movie has none of.

void air_orig_NativeStage(NativeInfo *call);

void NativeStage_DispatchProc(NativeInfo *call) {
  uint32_t thread = call->thread;
  if (!thread) {
    call->thread = FIELD(call->player, PLAYER_MAIN_MOVIE, uint32_t);
  }
  air_orig_NativeStage(call);
  call->thread = thread;
}

// ---- Stage.colorCorrection, empty in AIR (iOS): kept, as Flash Player does; a browser's canvas has the
// page's colours

typedef struct {
  const char *name;
  int value;
} EnumName;

void StageObject_RequireOwnerPermissions(void *stage);
void *PlayerScriptObject_toplevel(void *object);
void *PlayerToplevel_enumToString(void *toplevel, const EnumName *names, const char *parameter, int value);
int PlayerToplevel_stringToEnum(void *toplevel, const EnumName *names, const char *parameter, void *string);

static const EnumName corrections[] = {{"default", 0}, {"on", 1}, {"off", 2}, {NULL, 0}};
static int color_correction;

void *StageObject_get_colorCorrection(void *stage) {
  StageObject_RequireOwnerPermissions(stage);
  return PlayerToplevel_enumToString(PlayerScriptObject_toplevel(stage), corrections, "value",
                                     color_correction);
}

void StageObject_set_colorCorrection(void *stage, void *string) {
  StageObject_RequireOwnerPermissions(stage);
  color_correction = PlayerToplevel_stringToEnum(PlayerScriptObject_toplevel(stage), corrections, "value",
                                                 string);
}
