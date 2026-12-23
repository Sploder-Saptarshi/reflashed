// Camera and microphone: the page's devices (src/player/capture) behind AIR's Camera and Microphone classes.
//
// AIR has all of Flash Player's machinery (CoreCamera, CameraInstance, Microphone, their manager classes,
// codecs and publishing); what a browser's Flash Player adds, and what the iOS classes did with AVFoundation,
// is here:
//  - SettingsManager::IsMuted and DoPrivacyStatus, empty in AIR: whether the site may use a device, Flash
//  Player's
//    privacy question, and the "status" events (Camera.Muted / Camera.Unmuted, Microphone.*) with its
//    outcome. The page keeps the answers (src/settings/record.ts) and asks the browser for the device itself
//    once Flash Player's question is answered;
//  - PlatformCamera's modes, start, stop and frames. A camera has every size: the page scales and crops the
//  picture;
//  - the list of microphones. Their sound comes through the Audio Queue (objc/fw/Audio.m), as on iOS.
// The replaced functions are weakened by tools/air/weaken.txt.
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

void *_ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(unsigned long n, int opts);
int _ZNK10CorePlayer21CalcCorePlayerVersionEv(const void *cp);
void _ZN10ScriptAtom9SetStringEP10CorePlayerPKci(int *atom, void *cp, const char *s, int version);
void _ZN10ScriptAtom9NewObjectEP10CorePlayer(int *atom, void *cp);
void _ZN10ScriptAtom15SetScriptObjectEN4MMgc5GCAPI5GCRefI12ScriptObjectEE(int *atom, int so);
_Bool _ZN12ScriptObject11SetVariableEPKcS1_(void *so, const char *name, const char *value);
char *_Z9CreateStrPKc(const char *s);
void *_ZN20EnterSecurityContextC1EP10CorePlayerN4MMgc5GCAPI5GCRefI12ScriptObjectEE(void *e, void *cp, int so);
void *_ZN20EnterSecurityContextD1Ev(void *e);
void *_ZN17ShowSandboxErrorsC1EP10CorePlayerb(void *e, void *cp, _Bool on);
void *_ZN17ShowSandboxErrorsD1Ev(void *e);
void *_ZN23ShowLocalSecurityDialogC1EP10CorePlayerb(void *e, void *cp, _Bool on);
void *_ZN23ShowLocalSecurityDialogD1Ev(void *e);
_Bool _ZN15SecurityContext9CanAccessEN4MMgc5GCAPI5GCRefIS_EEb(int ctx, int other, _Bool b);
void *_ZN21CameraInstanceManager9GetCameraER10ScriptAtom(void *m, int *atom);
void *_ZN25MicrophoneInstanceManager13GetMicrophoneER10ScriptAtom(void *m, int *atom);
void _ZN21CameraInstanceManager14PrivacyChangedEv(void *m);
void _ZN25MicrophoneInstanceManager14PrivacyChangedEv(void *m);
void _ZN21CameraInstanceManager14DefaultChangedEv(void *m);
void _ZN25MicrophoneInstanceManager14DefaultChangedEv(void *m);
void _ZN25MicrophoneInstanceManager14SettingChangedEv(void *m);
void _ZN14SettingsAccess20EnsurePlayerSettingsEv(void *sa);
void _ZN14SettingsAccess10GetSettingEN4MMgc5GCAPI5GCRefI15SecurityContextEEPKc(int *atom, void *sa, int ctx,
                                                                               const char *key);
int _ZN10CorePlayer5ToIntERK10ScriptAtom(void *cp, const int *atom);
_Bool _ZN10CorePlayer9ToBooleanERK10ScriptAtom(void *cp, const int *atom);
void *_ZN4MMgc9GCWeakRef3getEv(void *ref);
void *_ZN7avmplus7AvmCore23newConstantStringLatin1EPKc(void *core, const char *s);
void *_ZNK7avmplus13PlayerAvmCore8constantENS_15StringConstants14StringConstantE(const void *core, int which);
_Bool _ZN7avmplus21EventDispatcherObject19DispatchStatusEventEPNS_6StringEbbS2_S2_(void *obj, void *type,
                                                                                   _Bool bubbles,
                                                                                   _Bool cancelable,
                                                                                   void *code, void *level);
void _ZN17ActionScriptStack13CheckCapacityEj(void *stack, u32 n);
_Bool _ZN10CorePlayer14DoCallFunctionEN4MMgc5GCAPI5GCRefI12ScriptObjectEENS2_I12ScriptThreadEEPKcibS4_jNS_20DoCallFunctionOptionE(
    void *cp, int so, int thread, const char *name, int argc, _Bool b, int o2, u32 n, int option);
void _ZN10CorePlayer9DoActionsEb(void *cp, _Bool b);
void *_ZN13FlashString16C1EP10CorePlayerPKci(void *s, void *cp, const char *t, int version);
int air_enter_with(void (*fn)(void *cp, void *arg), void *arg);  // extif.c

// ---- permission
static int kind_of(int so) {
  int t = AT(u8, so, SO_TYPE);
  return t == 12 ? CAMERA : t == 13 ? MIC : CAMERA | MIC;
}

_Bool _ZN15SettingsManager7IsMutedEN4MMgc5GCAPI5GCRefI12ScriptObjectEEb(void *sm, int so, _Bool ask) {
  if (!so) {
    return 1;
  }
  char *cp = AT(char *, sm, 0), *sp = AT(char *, cp, CP_SPLAYER), *to = sp ? AT(char *, sp, ST_THREADOBJ) : 0;
  int ctx = AT(int, so, SO_CONTEXT), root = to ? AT(int, to, SO_CONTEXT) : 0;
  // the question names the main movie's site: another site's movie gets the devices only when it may script
  // the main one
  if (ctx && root && ctx != root) {
    int e[4], d[4];
    _ZN17ShowSandboxErrorsC1EP10CorePlayerb(e, cp, 0);
    _ZN23ShowLocalSecurityDialogC1EP10CorePlayerb(d, cp, 0);
    _Bool ok = _ZN15SecurityContext9CanAccessEN4MMgc5GCAPI5GCRefIS_EEb(ctx, root, 1);
    _ZN23ShowLocalSecurityDialogD1Ev(d);
    _ZN17ShowSandboxErrorsD1Ev(e);
    if (!ok) {
      return 1;
    }
  }
  return host_av_muted(kind_of(so), ask) != 0;
}

// the outcome, to one Camera or Microphone: name is "Camera" or "Microphone"
void _ZN15SettingsManager15DoPrivacyStatusEN4MMgc5GCAPI5GCRefI12ScriptObjectEEPKc(void *sm, int so,
                                                                                  const char *name) {
  if (!so) {
    return;
  }
  char *cp = AT(char *, sm, 0);
  int kind = kind_of(so);
  _Bool muted = _ZN15SettingsManager7IsMutedEN4MMgc5GCAPI5GCRefI12ScriptObjectEEb(sm, so, 0);
  const char *code = kind == CAMERA ? (muted ? "Camera.Muted" : "Camera.Unmuted")
                     : muted        ? "Microphone.Muted"
                                    : "Microphone.Unmuted";
  // atoms on the stack, where the collector sees them
  int e[4];
  volatile int atom = 2;
  void *obj = 0;
  _ZN20EnterSecurityContextC1EP10CorePlayerN4MMgc5GCAPI5GCRefI12ScriptObjectEE(e, cp, so);
  _ZN10ScriptAtom15SetScriptObjectEN4MMgc5GCAPI5GCRefI12ScriptObjectEE((int *)&atom, so);
  if (kind == CAMERA) {
    char *c = _ZN21CameraInstanceManager9GetCameraER10ScriptAtom(AT(void *, cp, CP_CAMERAS), (int *)&atom);
    void *w = c ? AT(void *, c, CI_OBJECT) : 0;
    obj = w ? _ZN4MMgc9GCWeakRef3getEv(w) : 0;
  } else {
    char *m = _ZN25MicrophoneInstanceManager13GetMicrophoneER10ScriptAtom(AT(void *, cp, CP_MICS),
                                                                          (int *)&atom);
    obj = m ? AT(void *, m, MI_OBJECT) : 0;
  }
  if (obj) {
    void *core = AT(void *, cp, CP_AVMCORE);
    // "status": listeners are found by the interned string
    void *status = _ZNK7avmplus13PlayerAvmCore8constantENS_15StringConstants14StringConstantE(core, 109);
    void *volatile c = _ZN7avmplus7AvmCore23newConstantStringLatin1EPKc(core, code);
    _ZN7avmplus21EventDispatcherObject19DispatchStatusEventEPNS_6StringEbbS2_S2_(obj, status, 0, 0, c,
                                                                                 status);
  } else {  // ActionScript 1 and 2: onStatus({code, level})
    char *st = cp + CP_STACK;
    atom = 2;
    _ZN10ScriptAtom9NewObjectEP10CorePlayer((int *)&atom, cp);
    void *info = (void *)(atom & ~7);
    _ZN12ScriptObject11SetVariableEPKcS1_(info, "code", code);
    _ZN12ScriptObject11SetVariableEPKcS1_(info, "level", "status");
    _ZN17ActionScriptStack13CheckCapacityEj(st, 1);
    AT(int *, st, 36)[AT(int, st, 28)++] = atom;
    if (_ZN10CorePlayer14DoCallFunctionEN4MMgc5GCAPI5GCRefI12ScriptObjectEENS2_I12ScriptThreadEEPKcibS4_jNS_20DoCallFunctionOptionE(
            cp, so, 0, "onStatus", 1, 0, 0, 0, 2)) {
      _ZN10CorePlayer9DoActionsEb(cp, 1);
    }
    int n = AT(int, st, 28);
    if (n) {
      AT(int, st, 28) = n - 1;
      AT(int *, st, 36)[n - 1] = 2;
    }
  }
  _ZN20EnterSecurityContextD1Ev(e);
}

static void changed(void *cp, void *arg) {
  int kinds = *(int *)arg;
  if ((kinds & CAMERA) && AT(void *, cp, CP_CAMERAS)) {
    _ZN21CameraInstanceManager14PrivacyChangedEv(AT(void *, cp, CP_CAMERAS));
  }
  if ((kinds & MIC) && AT(void *, cp, CP_MICS)) {
    _ZN25MicrophoneInstanceManager14PrivacyChangedEv(AT(void *, cp, CP_MICS));
  }
  // what Flash Player does with these answers of the settings movie: cameras and microphones got without a
  // name change over
  if ((kinds & DEFAULT_CAMERA) && AT(void *, cp, CP_CAMERAS)) {
    _ZN21CameraInstanceManager14DefaultChangedEv(AT(void *, cp, CP_CAMERAS));
  }
  if ((kinds & DEFAULT_MIC) && AT(void *, cp, CP_MICS)) {
    _ZN25MicrophoneInstanceManager14DefaultChangedEv(AT(void *, cp, CP_MICS));
  }
  if ((kinds & SETTING) && AT(void *, cp, CP_MICS)) {
    _ZN25MicrophoneInstanceManager14SettingChangedEv(AT(void *, cp, CP_MICS));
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

void _ZN15SettingsManager22GetPlayerStringSettingEPKcR13FlashString16(void *sm, const char *key, int *out) {
  char s[256];
  int t;
  if (!host_cap_default(ends(key, "camera") ? CAMERA : MIC, s, sizeof s)) {
    return;
  }
  _ZN13FlashString16C1EP10CorePlayerPKci(&t, AT(void *, sm, 0), s, 6);
  *out = t;
}

void _ZN15SettingsManager22SetPlayerStringSettingEPKcP10ScriptAtom(void *sm, const char *key, const void *v) {
}

static int *setting(void *sm, const char *key, int *atom) {
  _ZN14SettingsAccess20EnsurePlayerSettingsEv((char *)sm + 4);
  *atom = 2;
  _ZN14SettingsAccess10GetSettingEN4MMgc5GCAPI5GCRefI15SecurityContextEEPKc(atom, (char *)sm + 4, 0, key);
  return atom;
}

int _ZN15SettingsManager19GetPlayerIntSettingEPKc(void *sm, const char *key) {
  int a;
  return ends(key, "gain") ? host_mic_gain()
                           : _ZN10CorePlayer5ToIntERK10ScriptAtom(AT(void *, sm, 0), setting(sm, key, &a));
}

_Bool _ZN15SettingsManager20GetPlayerBoolSettingEPKc(void *sm, const char *key) {
  int a;
  return ends(key, "echosuppression")
             ? host_mic_echo()
             : _ZN10CorePlayer9ToBooleanERK10ScriptAtom(AT(void *, sm, 0), setting(sm, key, &a));
}

// ---- microphones. iOS always has one ("iOSMicrophone"); these are the page's. None:
// Microphone.getMicrophone() is null
int _ZN19CTMicrophoneManager12GetCountImplEv(void *self) {
  return host_cap_count(MIC);
}

int _ZN19CTMicrophoneManager14GetDefaultImplEP10CorePlayer(void *self, void *cp) {
  return host_cap_count(MIC) ? 0 : -1;
}

void _ZN19CTMicrophoneManager11GetNameImplEP10CorePlayeriP10ScriptAtom(void *self, void *cp, int i,
                                                                       int *atom) {
  char s[256];
  host_cap_name(MIC, i, s, sizeof s);
  _ZN10ScriptAtom9SetStringEP10CorePlayerPKci(atom, cp, s, _ZNK10CorePlayer21CalcCorePlayerVersionEv(cp));
}

char *_ZN19CTMicrophoneManager15GetNameUTF8ImplEi(void *self, int i) {
  char s[256];
  host_cap_name(MIC, i, s, sizeof s);
  return _Z9CreateStrPKc(s);
}

// Microphone.getEnhancedMicrophone(): iOS's voice unit; here the browser cancels the echo, so it is the plain
// one
void *_ZN18MicrophoneProvider6CreateEP10Microphone(void *mic);

void *_ZN18MicrophoneProvider14CreateEnhancedEP10Microphone(void *mic) {
  return _ZN18MicrophoneProvider6CreateEP10Microphone(mic);
}

// ---- cameras
void *_ZN10CoreCameraC1EPKc(void *core, const char *id);
void _ZN10CoreCamera10InitializeEP14PlatformCamera(void *core, void *cam);
void *_ZN14PlatformCameraC1EP11CoreGlobalsP10CoreCameraP22PlatformCameraInternal(void *cam, void *globals,
                                                                                 void *core, void *internal);
void _ZN14PlatformCamera7AddModeEiii(void *cam, int w, int h, int fps);
_Bool _ZN10CoreCamera10QueueFrameEb(void *core, _Bool b);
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

_Bool _ZN14PlatformCamera15get_isSupportedEv(void) {
  return 1;
}

// called before each look at the list: cameras plugged in since are added at its end
void _ZN21PlatformCameraManager14LazyInitializeEPKc(void *m, const char *unused) {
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
    char *core = _ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(328, 1);
    _ZN10CoreCameraC1EPKc(core, id);
    // no AVCaptureDevice
    int *internal = _ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(20, 1);
    for (int k = 0; k < 5; k++) {
      internal[k] = 0;
    }
    char *cam = _ZN4MMgc9SystemNewEmNS_15FixedMallocOptsE(100, 1);
    _ZN14PlatformCameraC1EP11CoreGlobalsP10CoreCameraP22PlatformCameraInternal(cam, AT(void *, m, PM_GLOBALS),
                                                                               core, internal);
    if (last) {
      AT(char *, last, 4) = cam;
    } else {
      AT(char *, m, PM_FIRST) = cam;
    }
    last = cam;
    _ZN10CoreCamera10InitializeEP14PlatformCamera(core, cam);
    AT(int, m, PM_COUNT)++;
  }
}

void _ZN14PlatformCamera7GetNameEP10CorePlayerP10ScriptAtom(void *cam, void *cp, int *atom) {
  char s[256];
  host_cap_name(CAMERA, index_of(cam), s, sizeof s);
  _ZN10ScriptAtom9SetStringEP10CorePlayerPKci(atom, cp, s, 6);
}

static void add_mode(void *cam, int w, int h, int fps) {
  for (int *m = AT(int *, AT(char *, cam, PC_CORE), CC_MODES); m; m = (int *)m[0]) {
    if (m[1] == w && m[2] == h) {
      m[3] = fps;
      return;
    }
  }
  _ZN14PlatformCamera7AddModeEiii(cam, w, h, fps);
}

void _ZN14PlatformCamera15InitializeModesEP10CameraMode(void *cam, const int *mode) {
  if (!mode) {
    add_mode(cam, 640, 480, 30);
    add_mode(cam, 320, 240, 30);
    add_mode(cam, 160, 120, 15);
    return;
  }
  add_mode(cam, mode[1] < 16 ? 16 : mode[1], mode[2] < 12 ? 12 : mode[2], mode[3] < 1 ? 1 : mode[3]);
}

void _ZN14PlatformCamera12StartCaptureEv(void *cam) {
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

void _ZN14PlatformCamera11StopCaptureEb(void *cam, _Bool b) {
  AT(u8, cam, PC_PAUSED) = 0;
  if (AT(u8, cam, PC_CAPTURING)) {
    stop(cam);
  }
}

void _ZN14PlatformCamera12PauseCaptureEv(void *cam) {
  if (AT(u8, cam, PC_CAPTURING) && !AT(u8, cam, PC_PAUSED)) {
    stop(cam);
    AT(u8, cam, PC_PAUSED) = 1;
  }
}

// BGRA, the bottom row first
void _ZN14PlatformCamera9PullFrameEPc(void *cam, u32 *px) {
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

// from the run loop (objc/fw/Audio.m)
void air_capture_poll(void) {
  int kinds = host_av_changed();
  if (kinds) {
    air_enter_with(changed, &kinds);
  }
  for (int i = 0; i < MAXCAM; i++) {
    if (running[i] && host_cam_fresh(i)) {
      _ZN10CoreCamera10QueueFrameEb(AT(void *, running[i], PC_CORE), 1);
    }
  }
}
