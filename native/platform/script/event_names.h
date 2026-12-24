// The events' names, as the interned strings listeners are found by
#pragma once
#include "../../air-names.h"
#include "../fields.h"

// PlayerAvmCore's constants
typedef enum {
  RIGHT_CLICK = 13,
  MENU_ITEM_SELECT = 40,
  MENU_SELECT = 41,
  RIGHT_MOUSE_DOWN = 49,
  MOUSE_WHEEL = 53,
  CONTEXT_MENU = 54,
  STATUS = 109,
} EventName;

void *PlayerAvmCore_constant(const void *core, int constant);

static inline void *event_name(const void *player, EventName event) {
  return PlayerAvmCore_constant(FIELD(player, PLAYER_AVM_CORE, void *), event);
}
