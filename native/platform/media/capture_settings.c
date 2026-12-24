// The settings of the devices that the user chose in the Settings panel; the others are AIR's.
#include "capture.h"

// SettingsManager {CorePlayer*, SettingsAccess}
#define PLAYER_OF(settings) FIELD(settings, 0, void *)
#define SETTINGS_ACCESS 4

enum { UNDEFINED_ATOM = 2 };  // ScriptAtom

int host_cap_default(int kind, char *name, int size);  // the device chosen, by name; 0: none
int host_mic_gain(void);  // the record volume, 0 to 100
int host_mic_echo(void);  // Reduce Echo

size_t strlen(const char *);
int strcmp(const char *, const char *);
void SettingsAccess_EnsurePlayerSettings(void *access);
void SettingsAccess_GetSetting(int *atom, void *access, int context, const char *key);
int CorePlayer_ToInt(void *player, const int *atom);
_Bool CorePlayer_ToBoolean(void *player, const int *atom);
void *FlashString16_construct(void *string, void *player, const char *text, int version);

static _Bool ends_with(const char *text, const char *ending) {
  size_t length = strlen(text), ending_length = strlen(ending);
  return length >= ending_length && !strcmp(text + length - ending_length, ending);
}

// "defaultcamera", "defaultmicrophone": the only settings with text
void SettingsManager_GetPlayerStringSetting(void *settings, const char *key, int *value) {
  char name[MAX_NAME];
  int string;
  if (host_cap_default(ends_with(key, "camera") ? CAMERA : MICROPHONE, name, sizeof name)) {
    FlashString16_construct(&string, PLAYER_OF(settings), name, 6);
    *value = string;
  }
}

void SettingsManager_SetPlayerStringSetting(void *settings, const char *key, const void *value) {}

static int *get(void *settings, const char *key, int *atom) {
  void *access = (char *)settings + SETTINGS_ACCESS;
  SettingsAccess_EnsurePlayerSettings(access);
  *atom = UNDEFINED_ATOM;
  SettingsAccess_GetSetting(atom, access, 0, key);
  return atom;
}

int SettingsManager_GetPlayerIntSetting(void *settings, const char *key) {
  int atom;
  return ends_with(key, "gain") ? host_mic_gain()
                                : CorePlayer_ToInt(PLAYER_OF(settings), get(settings, key, &atom));
}

_Bool SettingsManager_GetPlayerBoolSetting(void *settings, const char *key) {
  int atom;
  return ends_with(key, "echosuppression")
             ? host_mic_echo()
             : CorePlayer_ToBoolean(PLAYER_OF(settings), get(settings, key, &atom));
}
