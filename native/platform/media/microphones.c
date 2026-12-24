// The list of microphones. iOS always has one ("iOSMicrophone"); these are the page's. None:
// Microphone.getMicrophone() is null. Their sound comes through the Audio Queue
// (apple/AudioToolbox/AudioQueue.m), as on iOS.
#include "capture.h"

char *CreateStr(const char *string);
void *MicrophoneProvider_Create(void *microphone);

int CTMicrophoneManager_GetCountImpl(void *self) {
  return host_cap_count(MICROPHONE);
}

int CTMicrophoneManager_GetDefaultImpl(void *self, void *player) {
  return host_cap_count(MICROPHONE) ? 0 : -1;
}

void CTMicrophoneManager_GetNameImpl(void *self, void *player, int index, int *atom) {
  char name[MAX_NAME];
  host_cap_name(MICROPHONE, index, name, sizeof name);
  ScriptAtom_SetString(atom, player, name, CorePlayer_CalcCorePlayerVersion(player));
}

char *CTMicrophoneManager_GetNameUTF8Impl(void *self, int index) {
  char name[MAX_NAME];
  host_cap_name(MICROPHONE, index, name, sizeof name);
  return CreateStr(name);
}

// Microphone.getEnhancedMicrophone(): iOS's voice unit; here the browser cancels the echo, object it is the
// plain one
void *MicrophoneProvider_CreateEnhanced(void *microphone) {
  return MicrophoneProvider_Create(microphone);
}
