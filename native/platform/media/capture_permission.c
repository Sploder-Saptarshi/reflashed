// SettingsManager::IsMuted and DoPrivacyStatus, empty in AIR: whether the site may use a camera or
// microphone, Flash Player's privacy question, and the "status" events (Camera.Muted, Camera.Unmuted,
// Microphone.*) with its outcome. The page keeps the answers (src/settings/record.ts) and asks the browser
// for the device itself once Flash Player's question is answered.
#include "capture.h"

// CorePlayer
#define PLAYER_AVM_CORE 60
#define PLAYER_MAIN_MOVIE 428  // its ScriptPlayer, which begins with its ScriptThread
#define PLAYER_STACK 768  // ActionScriptStack
#define PLAYER_CAMERAS 2224  // CameraInstanceManager*
#define PLAYER_MICROPHONES 2228  // MicrophoneInstanceManager*
// ActionScriptStack
#define STACK_COUNT 28
#define STACK_ATOMS 36
#define THREAD_OBJECT 152  // ScriptThread: its ThreadScriptObject
// ScriptObject
#define OBJECT_CONTEXT 48  // SecurityContext*
#define OBJECT_TYPE 81  // its native type:

enum { CAMERA_TYPE = 12, MICROPHONE_TYPE = 13 };

#define CAMERA_INSTANCE_OBJECT 56  // CameraInstance: GCWeakRef* of the CameraObject
#define MICROPHONE_INSTANCE_OBJECT 52  // MicrophoneInstance: its MicrophoneObject

enum { UNDEFINED_ATOM = 2 };  // ScriptAtom

enum { STATUS = 109 };  // PlayerAvmCore's constant for "status"

// What host_av_changed answers, beside CAMERA and MICROPHONE (their permission)
enum { DEFAULT_CAMERA = 4, DEFAULT_MICROPHONE = 8, MICROPHONE_SETTING = 16 };

// ask: put the question to the user when it has not been
int host_av_muted(int kind, int ask);
// what changed since the last call: permissions, and choices in the Settings panel
int host_av_changed(void);

void ScriptAtom_NewObject(int *atom, void *player);
void ScriptAtom_SetScriptObject(int *atom, int object);
_Bool ScriptObject_SetVariable(void *object, const char *name, const char *value);
void *EnterSecurityContext_constructFor(void *scope, void *player, int object);
void *EnterSecurityContext_destroy(void *scope);
void *ShowSandboxErrors_construct(void *scope, void *player, _Bool on);
void *ShowSandboxErrors_destroy(void *scope);
void *ShowLocalSecurityDialog_construct(void *scope, void *player, _Bool on);
void *ShowLocalSecurityDialog_destroy(void *scope);
_Bool SecurityContext_CanAccess(int context, int other, _Bool flag);
void *CameraInstanceManager_GetCamera(void *manager, int *atom);
void *MicrophoneInstanceManager_GetMicrophone(void *manager, int *atom);
void CameraInstanceManager_PrivacyChanged(void *manager);
void MicrophoneInstanceManager_PrivacyChanged(void *manager);
void CameraInstanceManager_DefaultChanged(void *manager);
void MicrophoneInstanceManager_DefaultChanged(void *manager);
void MicrophoneInstanceManager_SettingChanged(void *manager);
void *GCWeakRef_get(void *reference);
void *AvmCore_newConstantStringLatin1(void *core, const char *string);
void *PlayerAvmCore_constant(const void *core, int constant);
_Bool EventDispatcherObject_DispatchStatusEvent(void *dispatcher, void *type, _Bool bubbles, _Bool cancelable,
                                                void *code, void *level);
void ActionScriptStack_CheckCapacity(void *stack, uint32_t count);
_Bool CorePlayer_DoCallFunction(void *player, int self, int thread, const char *name, int argument_count,
                                _Bool flag, int function, uint32_t flags, int options);
void CorePlayer_DoActions(void *player, _Bool flag);

int reflashed_enter_with(void (*function)(void *player, void *arg), void *arg);  // page/player_view.c
void reflashed_cameras_poll(void);  // cameras.c

static int kind_of(int object) {
  switch (FIELD(object, OBJECT_TYPE, uint8_t)) {
  case CAMERA_TYPE: return CAMERA;
  case MICROPHONE_TYPE: return MICROPHONE;
  default: return CAMERA | MICROPHONE;
  }
}

// The question names the main movie's site: another site's movie gets the devices only when it may script the
// main one
static _Bool may_script_main_movie(void *player, int object) {
  char *main_thread = FIELD(player, PLAYER_MAIN_MOVIE, char *);
  char *main_object = main_thread ? FIELD(main_thread, THREAD_OBJECT, char *) : NULL;
  int context = FIELD(object, OBJECT_CONTEXT, int);
  int main_context = main_object ? FIELD(main_object, OBJECT_CONTEXT, int) : 0;
  if (!context || !main_context || context == main_context) {
    return 1;
  }
  int errors[4], dialog[4];
  ShowSandboxErrors_construct(errors, player, 0);
  ShowLocalSecurityDialog_construct(dialog, player, 0);
  _Bool allowed = SecurityContext_CanAccess(context, main_context, 1);
  ShowLocalSecurityDialog_destroy(dialog);
  ShowSandboxErrors_destroy(errors);
  return allowed;
}

_Bool SettingsManager_IsMuted(void *settings, int object, _Bool ask) {
  if (!object || !may_script_main_movie(FIELD(settings, 0, char *), object)) {
    return 1;
  }
  return host_av_muted(kind_of(object), ask) != 0;
}

// The Camera or Microphone of ActionScript 3 that `atom` holds, or NULL
static void *as3_device(void *player, int kind, int *atom) {
  if (kind == CAMERA) {
    char *camera = CameraInstanceManager_GetCamera(FIELD(player, PLAYER_CAMERAS, void *), atom);
    void *reference = camera ? FIELD(camera, CAMERA_INSTANCE_OBJECT, void *) : NULL;
    return reference ? GCWeakRef_get(reference) : NULL;
  }
  char *microphone = MicrophoneInstanceManager_GetMicrophone(FIELD(player, PLAYER_MICROPHONES, void *), atom);
  return microphone ? FIELD(microphone, MICROPHONE_INSTANCE_OBJECT, void *) : NULL;
}

// ActionScript 1 and 2: onStatus({code, level})
static void call_on_status(void *player, int object, const char *code, volatile int *atom) {
  char *stack = (char *)player + PLAYER_STACK;
  *atom = UNDEFINED_ATOM;
  ScriptAtom_NewObject((int *)atom, player);
  void *info = (void *)(*atom & ~7);
  ScriptObject_SetVariable(info, "code", code);
  ScriptObject_SetVariable(info, "level", "status");
  ActionScriptStack_CheckCapacity(stack, 1);
  FIELD(stack, STACK_ATOMS, int *)[FIELD(stack, STACK_COUNT, int)++] = *atom;
  if (CorePlayer_DoCallFunction(player, object, 0, "onStatus", 1, 0, 0, 0, 2)) {
    CorePlayer_DoActions(player, 1);
  }
  int count = FIELD(stack, STACK_COUNT, int);
  if (count) {
    FIELD(stack, STACK_COUNT, int) = count - 1;
    FIELD(stack, STACK_ATOMS, int *)[count - 1] = UNDEFINED_ATOM;
  }
}

// The outcome, to one Camera or Microphone: name is "Camera" or "Microphone"
void SettingsManager_DoPrivacyStatus(void *settings, int object, const char *name) {
  if (!object) {
    return;
  }
  char *player = FIELD(settings, 0, char *);
  int kind = kind_of(object);
  _Bool muted = SettingsManager_IsMuted(settings, object, 0);
  const char *code = kind == CAMERA ? (muted ? "Camera.Muted" : "Camera.Unmuted")
                     : muted        ? "Microphone.Muted"
                                    : "Microphone.Unmuted";
  int context[4];
  volatile int atom = UNDEFINED_ATOM;  // on the stack, where the collector sees it
  EnterSecurityContext_constructFor(context, player, object);
  ScriptAtom_SetScriptObject((int *)&atom, object);
  void *device = as3_device(player, kind, (int *)&atom);
  if (device) {
    void *core = FIELD(player, PLAYER_AVM_CORE, void *);
    void *status = PlayerAvmCore_constant(core, STATUS);  // listeners are found by the interned string
    void *volatile code_string = AvmCore_newConstantStringLatin1(core, code);
    EventDispatcherObject_DispatchStatusEvent(device, status, 0, 0, code_string, status);
  } else {
    call_on_status(player, object, code, &atom);
  }
  EnterSecurityContext_destroy(context);
}

static void tell_managers(void *player, void *arg) {
  int kinds = *(int *)arg;
  void *cameras = FIELD(player, PLAYER_CAMERAS, void *),
       *microphones = FIELD(player, PLAYER_MICROPHONES, void *);
  if ((kinds & CAMERA) && cameras) {
    CameraInstanceManager_PrivacyChanged(cameras);
  }
  if ((kinds & MICROPHONE) && microphones) {
    MicrophoneInstanceManager_PrivacyChanged(microphones);
  }
  // what Flash Player does with these answers of the settings movie: cameras and microphones got without a
  // name change over
  if ((kinds & DEFAULT_CAMERA) && cameras) {
    CameraInstanceManager_DefaultChanged(cameras);
  }
  if ((kinds & DEFAULT_MICROPHONE) && microphones) {
    MicrophoneInstanceManager_DefaultChanged(microphones);
  }
  if ((kinds & MICROPHONE_SETTING) && microphones) {
    MicrophoneInstanceManager_SettingChanged(microphones);
  }
}

// From the run loop (apple/AudioToolbox/AudioQueue.m)
void reflashed_capture_poll(void) {
  int kinds = host_av_changed();
  if (kinds) {
    reflashed_enter_with(tell_managers, &kinds);
  }
  reflashed_cameras_poll();
}
