// What ActionScript 1 and 2's native functions are called with. ASnative(class, id) goes to the DispatchProc
// of its class.
#pragma once
#include <stdint.h>
#include "../../air-names.h"

typedef struct {
  uint32_t bits;
} ScriptAtom;

typedef struct {
  void *player;
  uint32_t thread;  // ScriptThread*, or 0
  int argument_count;
  ScriptAtom *arguments;
  _Bool is_new;  // called by `new`
  ScriptAtom result, self;
  int id;
} NativeInfo;

void *CorePlayer_ToObject(void *player, const ScriptAtom *atom);
_Bool CorePlayer_ToBoolean(void *player, const ScriptAtom *atom);
int CorePlayer_ToInt(void *player, const ScriptAtom *atom);
ScriptAtom *ScriptAtom_construct(ScriptAtom *atom);
ScriptAtom *ScriptAtom_destroy(ScriptAtom *atom);
void ScriptAtom_SetBoolean(ScriptAtom *atom, _Bool value);
void ScriptAtom_SetNumber(ScriptAtom *atom, double value, void *player);
void ScriptAtom_SetMovieClip(ScriptAtom *atom, void *thread);
