// What a movie can ask about the player and the computer: AIR for iOS answers as an iPad app (version "IOS
// 32,0,0,170", playerType "Desktop", a finger touchscreen, a virtual keyboard, an accelerometer, no IME);
// these answer as Flash Player's browser plug-in does on the visitor's system. The formats and values are
// Adobe's projectors' (32.0.0.465, Windows and Linux; tests/movies/src/airdiff.hx). The symbols are weak in
// AIR's modules (tools/air/weaken.txt, irpatch.txt).
#include <stdint.h>
#include <stddef.h>
int strcmp(const char *, const char *);
void *memcpy(void *, const void *, size_t);

typedef struct {
  char *s;
  int len, cap;
} FlashString;

void _ZN11FlashString3SetEPKci(FlashString *s, const char *t, int n);
void _ZN11FlashString5ClearEv(FlashString *s);
const char *_ZN8CTPlayer13GetOSLanguageEv(void);
int snprintf(char *, size_t, const char *, ...);
// src/player/host/system.ts: "WIN\0Windows 10", screen width and height in pixels
int host_desktop(char *buf, int n, int32_t *screen);

// Capabilities.version, $version, System.capabilities.version
char air_fp_version[15] = "WIN 32,0,0,465";
static char info[160] = "WIN";
static int32_t scr[2] = {1024, 768};
#define SYS info
#define OSNAME (info + 4)

static const char *maker(void) {
  return !strcmp(SYS, "MAC") ? "Macintosh" : !strcmp(SYS, "LNX") ? "Linux" : "Windows";
}

__attribute__((constructor)) static void init(void) {
  if (host_desktop(info, sizeof info, scr) > 0) {
    memcpy(air_fp_version, SYS, 3);
  } else {
    memcpy(OSNAME, "Windows 10", 11);
  }
}

static const char *manufacturer(void) {
  static char b[32];
  snprintf(b, sizeof b, "Adobe %s", maker());
  return b;
}

// CTPlayer::GetCapabilities: System.capabilities and flash.system.Capabilities (the plug-in is a 64-bit one)
void _ZN8CTPlayer15GetCapabilitiesEiRPKcRjS3_S2_S3_R11FlashStringS2_S3_S2_RbS6_S6_S3_(
    int ver, const char **man, uint32_t *w, uint32_t *h, const char **color, uint32_t *aspect,
    FlashString *os, const char **arch, uint32_t *cas, const char **lang, _Bool *ime, _Bool *p32, _Bool *p64,
    uint32_t *dpi) {
  *man = manufacturer();
  *w = scr[0];
  *h = scr[1];
  *color = "color";
  *aspect = 1;
  _ZN11FlashString3SetEPKci(os, OSNAME, -1);
  *arch = "x86";
  *cas = 64;
  *lang = _ZN8CTPlayer13GetOSLanguageEv();
  *ime = 1;
  *p32 = 1;
  *p64 = 1;
  *dpi = 72;
}

// SystemCapabilities (armv7 layout): 0 version, 4..15 the flags of A SA SV EV MP3 AE VE ACC PR SP SB DEB, 16
// playerType, 20 AVD, 21 LFD, 22 WD, 23 TLS, 28 maxLevelIDC Flash Player escapes everything but letters and
// digits here
static char *esc(char *d, char *e, const char *s) {
  for (; *s && d < e - 4; s++) {
    if ((*s >= '0' && *s <= '9') || ((*s | 32) >= 'a' && (*s | 32) <= 'z')) {
      *d++ = *s;
    } else {
      d += snprintf(d, 4, "%%%02X", (unsigned char)*s);
    }
  }
  *d = 0;
  return d;
}

void _ZN18SystemCapabilities21SetCapabilitiesStringEP10CorePlayerP11FlashString(const unsigned char *c,
                                                                                void *player,
                                                                                FlashString *out) {
  static const char *names[12] = {"A", "SA", "SV", "EV", "MP3", "AE", "VE", "ACC", "PR", "SP", "SB", "DEB"};
  char b[1024], *p = b, *e = b + sizeof b - 200;
  (void)player;
  for (int i = 0; i < 12; i++) {
    p += snprintf(p, 8, "%s=%c&", names[i], c[4 + i] ? 't' : 'f');
  }
  p = esc(p + snprintf(p, 3, "V="), e, *(char **)c);
  p = esc(p + snprintf(p, 4, "&M="), e, manufacturer());
  p += snprintf(p, 64, "&R=%dx%d&COL=color&AR=1.0&OS=", scr[0], scr[1]);
  p = esc(p, e, OSNAME);
  p += snprintf(
      p, 200, "&ARCH=x86&L=%.8s%s&PR32=t&PR64=t&CAS=64&PT=%s&AVD=%c&LFD=%c&WD=%c&TLS=%c&ML=%s&DP=72",
      _ZN8CTPlayer13GetOSLanguageEv(), strcmp(SYS, "LNX") ? "&IME=t" : "", *(char **)(c + 16),
      c[20] ? 't' : 'f', c[21] ? 't' : 'f', c[22] ? 't' : 'f', c[23] ? 't' : 'f', *(char **)(c + 28));
  _ZN11FlashString3SetEPKci(out, b, -1);
}

// flash.ui.Multitouch: the page turns touches into the mouse, as Flash Player does by default; no touch or
// gesture events
int _ZN8CTPlayer25GetMultitouchCapabilitiesEv(void *p) {
  return 0;
}

int _ZN8CTPlayer17GetMaxTouchPointsEv(void *p) {
  return 0;
}

void *_ZN7avmplus15MultitouchClass21get_supportedGesturesEv(void *c) {
  return 0;
}

void *air_player_string(void *cls, const char *s);

// without a touchscreen it stays "none"
void *_ZN7avmplus15MultitouchClass13get_inputModeEv(void *c) {
  return air_player_string(c, "none");
}

// flash.ui.Keyboard
_Bool _ZN7avmplus13KeyboardClass22get_hasVirtualKeyboardEv(void *c) {
  return 0;
}

void *_ZN7avmplus13KeyboardClass24get_physicalKeyboardTypeEv(void *c) {
  return air_player_string(c, "alphanumeric");
}

// flash.sensors.Accelerometer: Flash Player on a computer makes one, but it is muted and isSupported says no
_Bool _ZN7avmplus18AccelerometerClass15get_isSupportedEv(void *c) {
  return 0;
}

_Bool _ZN26CTAccelerometerEventSource7IsMutedEv(void *s) {
  return 1;
}

// AvmCore::internStringUTF8 through the class closure's VTable -> Traits -> core (armv7 layout)
void *_ZN7avmplus7AvmCore16internStringUTF8EPKcibb(void *core, const char *s, int n, _Bool constant,
                                                   _Bool strict);

void *air_player_string(void *cls, const char *s) {
  char *vt = *(char **)((char *)cls + 8), *tr = *(char **)(vt + 20);
  return _ZN7avmplus7AvmCore16internStringUTF8EPKcibb(*(void **)(tr + 4), s, -1, 0, 1);
}

// new Clipboard(): only generalClipboard is there for a web movie (IllegalOperationError #2178)
void *air_orig_get_generalClipboard(void *cls);
void _ZN7avmplus8Toplevel26throwIllegalOperationErrorEi(void *toplevel, int id);
static int general_clipboard;

void *_ZN7avmplus14ClipboardClass20get_generalClipboardEv(void *cls) {
  general_clipboard = 1;
  void *r = air_orig_get_generalClipboard(cls);
  general_clipboard = 0;
  return r;
}

void _ZN7avmplus14ClipboardClass22preCreateInstanceCheckEPNS_12ClassClosureE(void *cls) {
  if (!general_clipboard) {
    _ZN7avmplus8Toplevel26throwIllegalOperationErrorEi(*(void **)(*(char **)((char *)cls + 8) + 4), 2178);
  }
}

// Clipboard.supportsFilePromise, which nothing asks for in a web movie: here "is there text on the page's
// clipboard?" for the formats getter that tools/air/airstubs.py writes
int host_clipboard_get(char *buf, int n);

_Bool _ZN7avmplus15ClipboardObject23get_supportsFilePromiseEv(void *c) {
  char b;
  (void)c;
  return host_clipboard_get(&b, 1) > 0;
}
