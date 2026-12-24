// What opens the Settings panel, and System's settings in ActionScript 1 and 2: all of it is empty in AIR.
// The page shows the panel (src/settings/record.ts).
#include "../fields.h"
#include "../script/native_info.h"

typedef enum {
  LAST_PANEL = -1,
  PRIVACY,
  LOCAL_STORAGE,
  MICROPHONE,
  CAMERA,
  SETTINGS_MANAGER,  // a web page
  DISPLAY,
} Panel;

void host_show_settings(int panel);

// ---- ActionScript 3: Security.showSettings

_Bool String_equalsLatin1(void *string, const char *text, int length);
void PlayerToplevel_checkNull(void *toplevel, void *argument, const char *name);

#define VTABLE_TOPLEVEL 4

void SecurityClass_showSettings(void *security_class, void *panel) {
  static const struct {
    const char *name;
    Panel panel;
  } panels[] = {
      {"default", LAST_PANEL},
      {"privacy", PRIVACY},
      {"localStorage", LOCAL_STORAGE},
      {"microphone", MICROPHONE},
      {"camera", CAMERA},
      {"display", DISPLAY},
      {"settingsManager", SETTINGS_MANAGER},
  };

  void *vtable = FIELD(security_class, OBJECT_VTABLE, void *);
  PlayerToplevel_checkNull(FIELD(vtable, VTABLE_TOPLEVEL, void *), panel, "panel");
  for (size_t i = 0; i < sizeof panels / sizeof *panels; i++) {
    if (String_equalsLatin1(panel, panels[i].name, -1)) {
      host_show_settings(panels[i].panel);
      return;
    }
  }
}

// ---- ActionScript 1 and 2: ASnative(2107, id)

enum { SHOW_SETTINGS, GET_EXACT_SETTINGS, SET_EXACT_SETTINGS, GET_USE_CODEPAGE, SET_USE_CODEPAGE };

void *CorePlayer_GetRepairedSecurityContext(void *player);
_Bool SecurityContext_GetSettingsExact(void *context);
void SecurityContext_SetSettingsExact(void *context, _Bool is_exact);

void SettingsManager_ShowSettings(void *settings_manager, int panel) {
  (void)settings_manager;
  host_show_settings(panel);
}

static void show_settings(NativeInfo *call) {
  int panel = LAST_PANEL;
  if (call->argument_count > 0) {
    panel = CorePlayer_ToInt(call->player, call->arguments);
    _Bool is_for_adobes_pages = panel == -2 || (panel >= 6 && panel <= 8);
    if (is_for_adobes_pages) {
      ScriptAtom_SetBoolean(&call->result, 0);
      return;
    }
    if (panel < 0 || panel > 12) {
      panel = LAST_PANEL;
    }
  }
  host_show_settings(panel);
}

static void exact_settings(NativeInfo *call) {
  void *context = CorePlayer_GetRepairedSecurityContext(call->player);
  if (!context) {
    return;
  }
  if (call->id == GET_EXACT_SETTINGS) {
    ScriptAtom_SetBoolean(&call->result, SecurityContext_GetSettingsExact(context));
  } else if (call->argument_count > 0) {
    SecurityContext_SetSettingsExact(context, CorePlayer_ToBoolean(call->player, call->arguments));
  }
}

void SettingsManager_DispatchProc(NativeInfo *call) {
  _Bool *uses_codepage = &FIELD(call->player, PLAYER_USES_CODEPAGE, _Bool);
  switch (call->id) {
  case SHOW_SETTINGS: show_settings(call); break;
  case GET_EXACT_SETTINGS:
  case SET_EXACT_SETTINGS: exact_settings(call); break;
  case GET_USE_CODEPAGE: ScriptAtom_SetBoolean(&call->result, *uses_codepage); break;
  case SET_USE_CODEPAGE:
    if (call->argument_count > 0) {
      *uses_codepage = CorePlayer_ToBoolean(call->player, call->arguments);
    }
    break;
  }
}
