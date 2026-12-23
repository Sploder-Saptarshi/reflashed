// Camera and microphone: the page's devices (src/player/capture) behind AIR's Camera and Microphone classes.
//
// AIR has all of Flash Player's machinery (CoreCamera, CameraInstance, Microphone, their manager classes,
// codecs and publishing); what a browser's Flash Player adds, and what the iOS classes did with AVFoundation,
//  is here:
//  - SettingsManager::IsMuted and DoPrivacyStatus, empty in AIR: whether the site may use a device, Flash
//    Player's privacy question, and the "status" events (Camera.Muted / Camera.Unmuted, Microphone.*) with
//    its outcome. The page keeps the answers (src/settings/record.ts) and asks the browser for the device
//    itself once Flash Player's question is answered;
//  - PlatformCamera's modes, start, stop and frames. A camera has every size: the page scales and crops the
//    picture;
//  - the list of microphones. Their sound comes through the Audio Queue (apple/AudioToolbox/AudioQueue.m), as
//    on iOS.
// The replaced functions are weakened by native/retarget/weak-symbols.txt.
#include "../../air-names.h"

typedef unsigned char u8;
typedef unsigned int u32;
#define AT(T, p, o) (*(T *)((char *)(p) + (o)))
#define CP_GLOBALS 32  // CorePlayer: CoreGlobals*
#define CP_AVMCORE 60  // CorePlayer: PlayerAvmCore*
#define CP_SPLAYER 428  // CorePlayer: ScriptPlayer*
#define CP_STACK 768  // CorePlayer: ActionScriptStack {.. count 28, capacity 32, atoms 36}
#define CP_CAMERAS 2224  // CorePlayer: CameraInstanceManager*
#define CP_MICS 2228  // CorePlayer: MicrophoneInstanceManager*
#define ST_THREADOBJ 152  // ScriptThread: ThreadScriptObject*
#define SO_CONTEXT 48  // ScriptObject: SecurityContext*
#define SO_TYPE 81  // ScriptObject: native type (12 Camera, 13 Microphone)
#define CI_OBJECT 56  // CameraInstance: GCWeakRef* of the CameraObject
#define MI_OBJECT 52  // MicrophoneInstance: MicrophoneObject*
#define PC_CAPTURING 12  // PlatformCamera
#define PC_PAUSED 13
#define PC_CORE 96
#define CC_ID 72  // CoreCamera: its index, as a string
#define CC_MODES 112  // CoreCamera: the list of CameraMode {next, w, h, fps, ..}
#define CC_MODE 120  // CoreCamera: the current {w, h, double fps}
#define CC_FPS 128
#define CC_BPP 168  // CoreCamera: bytes per pixel of the frames
#define PM_GLOBALS 68  // PlatformCameraManager {mutex, CoreGlobals*, first camera, number of cameras}
#define PM_FIRST 72
#define PM_COUNT 76

enum { CAMERA = 1, MIC = 2, DEFAULT_CAMERA = 4, DEFAULT_MIC = 8, SETTING = 16 };

int host_cap_count(int kind);
int host_cap_name(int kind, int i, char *out, int cap);  // UTF-8
// the device chosen in the Settings panel, by name; 0: none
int host_cap_default(int kind, char *out, int cap);
// ask: put the question to the user when it has not been
int host_av_muted(int kind, int ask);
// the kinds whose permission changed since the last call, and what was chosen in the panel
int host_av_changed(void);
// the panel's record volume (0-100) and Reduce Echo
int host_mic_gain(void);
int host_mic_echo(void);
void host_cam_start(int i, int w, int h, double fps);
void host_cam_stop(int i);
int host_cam_fresh(int i);  // whether a picture came since the last pull
int host_cam_pull(int i, void *rgba, int w, int h);  // rows from the bottom up

void *SystemNew(unsigned long n, int opts);
int CorePlayer_CalcCorePlayerVersion(const void *cp);
void ScriptAtom_SetString(int *atom, void *cp, const char *s, int version);
void ScriptAtom_NewObject(int *atom, void *cp);
void ScriptAtom_SetScriptObject(int *atom, int so);
_Bool ScriptObject_SetVariable(void *so, const char *name, const char *value);
char *CreateStr(const char *s);
void *EnterSecurityContext_constructFor(void *e, void *cp, int so);
void *EnterSecurityContext_destroy(void *e);
void *ShowSandboxErrors_construct(void *e, void *cp, _Bool on);
void *ShowSandboxErrors_destroy(void *e);
void *ShowLocalSecurityDialog_construct(void *e, void *cp, _Bool on);
void *ShowLocalSecurityDialog_destroy(void *e);
_Bool SecurityContext_CanAccess(int ctx, int other, _Bool b);
void *CameraInstanceManager_GetCamera(void *m, int *atom);
void *MicrophoneInstanceManager_GetMicrophone(void *m, int *atom);
void CameraInstanceManager_PrivacyChanged(void *m);
void MicrophoneInstanceManager_PrivacyChanged(void *m);
void CameraInstanceManager_DefaultChanged(void *m);
void MicrophoneInstanceManager_DefaultChanged(void *m);
void MicrophoneInstanceManager_SettingChanged(void *m);
void SettingsAccess_EnsurePlayerSettings(void *sa);
void SettingsAccess_GetSetting(int *atom, void *sa, int ctx, const char *key);
int CorePlayer_ToInt(void *cp, const int *atom);
_Bool CorePlayer_ToBoolean(void *cp, const int *atom);
void *GCWeakRef_get(void *ref);
void *AvmCore_newConstantStringLatin1(void *core, const char *s);
void *PlayerAvmCore_constant(const void *core, int which);
_Bool EventDispatcherObject_DispatchStatusEvent(void *obj, void *type, _Bool bubbles, _Bool cancelable,
                                                void *code, void *level);
void ActionScriptStack_CheckCapacity(void *stack, u32 n);
_Bool CorePlayer_DoCallFunction(void *cp, int so, int thread, const char *name, int argc, _Bool b, int o2,
                                u32 n, int option);
void CorePlayer_DoActions(void *cp, _Bool b);
void *FlashString16_construct(void *s, void *cp, const char *t, int version);
int reflashed_enter_with(void (*fn)(void *cp, void *arg), void *arg);  // platform/page/player_view.c

// ---- permission
static int kind_of(int so) {
  int t = AT(u8, so, SO_TYPE);
  return t == 12 ? CAMERA : t == 13 ? MIC : CAMERA | MIC;
}

_Bool SettingsManager_IsMuted(void *sm, int so, _Bool ask) {
  if (!so) {
    return 1;
  }
  char *cp = AT(char *, sm, 0), *sp = AT(char *, cp, CP_SPLAYER), *to = sp ? AT(char *, sp, ST_THREADOBJ) : 0;
  int ctx = AT(int, so, SO_CONTEXT), root = to ? AT(int, to, SO_CONTEXT) : 0;
  // the question names the main movie's site: another site's movie gets the devices only when it may script
  // the main one
  if (ctx && root && ctx != root) {
    int e[4], d[4];
    ShowSandboxErrors_construct(e, cp, 0);
    ShowLocalSecurityDialog_construct(d, cp, 0);
    _Bool ok = SecurityContext_CanAccess(ctx, root, 1);
    ShowLocalSecurityDialog_destroy(d);
    ShowSandboxErrors_destroy(e);
    if (!ok) {
      return 1;
    }
  }
  return host_av_muted(kind_of(so), ask) != 0;
}

// the outcome, to one Camera or Microphone: name is "Camera" or "Microphone"
void SettingsManager_DoPrivacyStatus(void *sm, int so, const char *name) {
  if (!so) {
    return;
  }
  char *cp = AT(char *, sm, 0);
  int kind = kind_of(so);
  _Bool muted = SettingsManager_IsMuted(sm, so, 0);
  const char *code = kind == CAMERA ? (muted ? "Camera.Muted" : "Camera.Unmuted")
                     : muted        ? "Microphone.Muted"
                                    : "Microphone.Unmuted";
  // atoms on the stack, where the collector sees them
  int e[4];
  volatile int atom = 2;
  void *obj = 0;
  EnterSecurityContext_constructFor(e, cp, so);
  ScriptAtom_SetScriptObject((int *)&atom, so);
  if (kind == CAMERA) {
    char *c = CameraInstanceManager_GetCamera(AT(void *, cp, CP_CAMERAS), (int *)&atom);
    void *w = c ? AT(void *, c, CI_OBJECT) : 0;
    obj = w ? GCWeakRef_get(w) : 0;
  } else {
    char *m = MicrophoneInstanceManager_GetMicrophone(AT(void *, cp, CP_MICS), (int *)&atom);
    obj = m ? AT(void *, m, MI_OBJECT) : 0;
  }
  if (obj) {
    void *core = AT(void *, cp, CP_AVMCORE);
    // "status": listeners are found by the interned string
    void *status = PlayerAvmCore_constant(core, 109);
    void *volatile c = AvmCore_newConstantStringLatin1(core, code);
    EventDispatcherObject_DispatchStatusEvent(obj, status, 0, 0, c, status);
  } else {  // ActionScript 1 and 2: onStatus({code, level})
    char *st = cp + CP_STACK;
    atom = 2;
    ScriptAtom_NewObject((int *)&atom, cp);
    void *info = (void *)(atom & ~7);
    ScriptObject_SetVariable(info, "code", code);
    ScriptObject_SetVariable(info, "level", "status");
    ActionScriptStack_CheckCapacity(st, 1);
    AT(int *, st, 36)[AT(int, st, 28)++] = atom;
    if (CorePlayer_DoCallFunction(cp, so, 0, "onStatus", 1, 0, 0, 0, 2)) {
      CorePlayer_DoActions(cp, 1);
    }
    int n = AT(int, st, 28);
    if (n) {
      AT(int, st, 28) = n - 1;
      AT(int *, st, 36)[n - 1] = 2;
    }
  }
  EnterSecurityContext_destroy(e);
}

static void changed(void *cp, void *arg) {
  int kinds = *(int *)arg;
  if ((kinds & CAMERA) && AT(void *, cp, CP_CAMERAS)) {
    CameraInstanceManager_PrivacyChanged(AT(void *, cp, CP_CAMERAS));
  }
  if ((kinds & MIC) && AT(void *, cp, CP_MICS)) {
    MicrophoneInstanceManager_PrivacyChanged(AT(void *, cp, CP_MICS));
  }
  // what Flash Player does with these answers of the settings movie: cameras and microphones got without a
  // name change over
  if ((kinds & DEFAULT_CAMERA) && AT(void *, cp, CP_CAMERAS)) {
    CameraInstanceManager_DefaultChanged(AT(void *, cp, CP_CAMERAS));
  }
  if ((kinds & DEFAULT_MIC) && AT(void *, cp, CP_MICS)) {
    MicrophoneInstanceManager_DefaultChanged(AT(void *, cp, CP_MICS));
  }
  if ((kinds & SETTING) && AT(void *, cp, CP_MICS)) {
    MicrophoneInstanceManager_SettingChanged(AT(void *, cp, CP_MICS));
  }
}

// the devices chosen in the Settings panel ("defaultcamera", "defaultmicrophone": the only settings with
// text)
static _Bool ends(const char *s, const char *t) {
  const char *a = s, *b = t;
  while (*a) {
    a++;
  }
  while (*b) {
    b++;
  }
  while (b > t) {
    if (a == s || *--a != *--b) {
      return 0;
    }
  }
  return 1;
}

void SettingsManager_GetPlayerStringSetting(void *sm, const char *key, int *out) {
  char s[256];
  int t;
  if (!host_cap_default(ends(key, "camera") ? CAMERA : MIC, s, sizeof s)) {
    return;
  }
  FlashString16_construct(&t, AT(void *, sm, 0), s, 6);
  *out = t;
}

void SettingsManager_SetPlayerStringSetting(void *sm, const char *key, const void *v) {}

static int *setting(void *sm, const char *key, int *atom) {
  SettingsAccess_EnsurePlayerSettings((char *)sm + 4);
  *atom = 2;
  SettingsAccess_GetSetting(atom, (char *)sm + 4, 0, key);
  return atom;
}

int SettingsManager_GetPlayerIntSetting(void *sm, const char *key) {
  int a;
  return ends(key, "gain") ? host_mic_gain() : CorePlayer_ToInt(AT(void *, sm, 0), setting(sm, key, &a));
}

_Bool SettingsManager_GetPlayerBoolSetting(void *sm, const char *key) {
  int a;
  return ends(key, "echosuppression") ? host_mic_echo()
                                      : CorePlayer_ToBoolean(AT(void *, sm, 0), setting(sm, key, &a));
}

// ---- microphones. iOS always has one ("iOSMicrophone"); these are the page's. None:
// Microphone.getMicrophone() is null
int CTMicrophoneManager_GetCountImpl(void *self) {
  return host_cap_count(MIC);
}

int CTMicrophoneManager_GetDefaultImpl(void *self, void *cp) {
  return host_cap_count(MIC) ? 0 : -1;
}

void CTMicrophoneManager_GetNameImpl(void *self, void *cp, int i, int *atom) {
  char s[256];
  host_cap_name(MIC, i, s, sizeof s);
  ScriptAtom_SetString(atom, cp, s, CorePlayer_CalcCorePlayerVersion(cp));
}

char *CTMicrophoneManager_GetNameUTF8Impl(void *self, int i) {
  char s[256];
  host_cap_name(MIC, i, s, sizeof s);
  return CreateStr(s);
}

// Microphone.getEnhancedMicrophone(): iOS's voice unit; here the browser cancels the echo, so it is the plain
// one
void *MicrophoneProvider_Create(void *mic);

void *MicrophoneProvider_CreateEnhanced(void *mic) {
  return MicrophoneProvider_Create(mic);
}

// ---- cameras
void *CoreCamera_construct(void *core, const char *id);
void CoreCamera_Initialize(void *core, void *cam);
void *PlatformCamera_construct(void *cam, void *globals, void *core, void *internal);
void PlatformCamera_AddMode(void *cam, int w, int h, int fps);
_Bool CoreCamera_QueueFrame(void *core, _Bool b);
#define MAXCAM 16
static void *running[MAXCAM];

static int index_of(void *cam) {
  const char *s = AT(const char *, AT(char *, cam, PC_CORE), CC_ID);
  int n = 0;
  for (; s && *s >= '0' && *s <= '9'; s++) {
    n = n * 10 + *s - '0';
  }
  return n < MAXCAM ? n : MAXCAM - 1;
}

_Bool PlatformCamera_get_isSupported(void) {
  return 1;
}

// called before each look at the list: cameras plugged in since are added at its end
void PlatformCameraManager_LazyInitialize(void *m, const char *unused) {
  char *last = AT(char *, m, PM_FIRST);
  while (last && AT(char *, last, 4)) {
    last = AT(char *, last, 4);
  }
  int n = host_cap_count(CAMERA);
  if (n > MAXCAM) {
    n = MAXCAM;
  }
  for (int i = AT(int, m, PM_COUNT); i < n; i++) {
    char id[3] = {i > 9 ? '1' : '0' + i, i > 9 ? '0' + i - 10 : 0, 0};
    char *core = SystemNew(328, 1);
    CoreCamera_construct(core, id);
    // no AVCaptureDevice
    int *internal = SystemNew(20, 1);
    for (int k = 0; k < 5; k++) {
      internal[k] = 0;
    }
    char *cam = SystemNew(100, 1);
    PlatformCamera_construct(cam, AT(void *, m, PM_GLOBALS), core, internal);
    if (last) {
      AT(char *, last, 4) = cam;
    } else {
      AT(char *, m, PM_FIRST) = cam;
    }
    last = cam;
    CoreCamera_Initialize(core, cam);
    AT(int, m, PM_COUNT)++;
  }
}

void PlatformCamera_GetName(void *cam, void *cp, int *atom) {
  char s[256];
  host_cap_name(CAMERA, index_of(cam), s, sizeof s);
  ScriptAtom_SetString(atom, cp, s, 6);
}

static void add_mode(void *cam, int w, int h, int fps) {
  for (int *m = AT(int *, AT(char *, cam, PC_CORE), CC_MODES); m; m = (int *)m[0]) {
    if (m[1] == w && m[2] == h) {
      m[3] = fps;
      return;
    }
  }
  PlatformCamera_AddMode(cam, w, h, fps);
}

void PlatformCamera_InitializeModes(void *cam, const int *mode) {
  if (!mode) {
    add_mode(cam, 640, 480, 30);
    add_mode(cam, 320, 240, 30);
    add_mode(cam, 160, 120, 15);
    return;
  }
  add_mode(cam, mode[1] < 16 ? 16 : mode[1], mode[2] < 12 ? 12 : mode[2], mode[3] < 1 ? 1 : mode[3]);
}

void PlatformCamera_StartCapture(void *cam) {
  if (AT(u8, cam, PC_CAPTURING) || AT(u8, cam, PC_PAUSED)) {
    return;
  }
  char *core = AT(char *, cam, PC_CORE);
  int i = index_of(cam);
  AT(u8, cam, PC_CAPTURING) = 1;
  running[i] = cam;
  host_cam_start(i, AT(int, core, CC_MODE), AT(int, core, CC_MODE + 4), AT(double, core, CC_FPS));
}

static void stop(void *cam) {
  int i = index_of(cam);
  AT(u8, cam, PC_CAPTURING) = 0;
  if (running[i] == cam) {
    running[i] = 0;
  }
  host_cam_stop(i);
}

void PlatformCamera_StopCapture(void *cam, _Bool b) {
  AT(u8, cam, PC_PAUSED) = 0;
  if (AT(u8, cam, PC_CAPTURING)) {
    stop(cam);
  }
}

void PlatformCamera_PauseCapture(void *cam) {
  if (AT(u8, cam, PC_CAPTURING) && !AT(u8, cam, PC_PAUSED)) {
    stop(cam);
    AT(u8, cam, PC_PAUSED) = 1;
  }
}

// BGRA, the bottom row first
void PlatformCamera_PullFrame(void *cam, u32 *px) {
  char *core = AT(char *, cam, PC_CORE);
  int w = AT(int, core, CC_MODE), h = AT(int, core, CC_MODE + 4);
  AT(int, core, CC_BPP) = 4;
  if (!host_cam_pull(index_of(cam), px, w, h)) {
    return;
  }
  for (int i = 0, n = w * h; i < n; i++) {
    u32 p = px[i];
    px[i] = (p & 0xff00ff00) | (p >> 16 & 255) | (p & 255) << 16;
  }
}

// from the run loop (apple/AudioToolbox/AudioQueue.m)
void reflashed_capture_poll(void) {
  int kinds = host_av_changed();
  if (kinds) {
    reflashed_enter_with(changed, &kinds);
  }
  for (int i = 0; i < MAXCAM; i++) {
    if (running[i] && host_cam_fresh(i)) {
      CoreCamera_QueueFrame(AT(void *, running[i], PC_CORE), 1);
    }
  }
}
