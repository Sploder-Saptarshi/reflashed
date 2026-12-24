// PlatformCamera: the page's cameras, their modes and pictures. A camera has every size: the page scales and
// crops the picture.
#include "capture.h"

// PlatformCamera
#define CAMERA_NEXT 4
#define CAMERA_CAPTURING 12
#define CAMERA_PAUSED 13
#define CAMERA_CORE 96
#define CAMERA_SIZE 100
// CoreCamera
#define CORE_INDEX 72  // as a string
#define CORE_MODES 112  // the list of CameraMode
#define CORE_WIDTH 120  // of the current mode
#define CORE_HEIGHT 124
#define CORE_RATE 128  // double
#define CORE_BYTES_PER_PIXEL 168
#define CORE_SIZE 328
#define INTERNAL_SIZE 20  // what AIR's keeps of AVFoundation
// PlatformCameraManager
#define CAMERAS_GLOBALS 68
#define CAMERAS_FIRST 72
#define CAMERAS_COUNT 76

typedef struct CameraMode {
  struct CameraMode *next;
  int width, height, rate;
} CameraMode;

enum { MAX_CAMERAS = 16 };

void host_cam_start(int index, int width, int height, double rate);
void host_cam_stop(int index);
int host_cam_fresh(int index);  // whether a picture came since the last pull
int host_cam_pull(int index, void *rgba, int width, int height);  // rows from the bottom up

void *memset(void *, int, size_t);
void *SystemNew(unsigned long size, int options);
void *CoreCamera_construct(void *core, const char *id);
void CoreCamera_Initialize(void *core, void *camera);
void *PlatformCamera_construct(void *camera, void *globals, void *core, void *internal);
void PlatformCamera_AddMode(void *camera, int width, int height, int rate);
_Bool CoreCamera_QueueFrame(void *core, _Bool flag);

static void *running[MAX_CAMERAS];

static int index_of(void *camera) {
  const char *digit = FIELD(const char *, FIELD(char *, camera, CAMERA_CORE), CORE_INDEX);
  int index = 0;
  for (; digit && *digit >= '0' && *digit <= '9'; digit++) {
    index = index * 10 + *digit - '0';
  }
  return index < MAX_CAMERAS ? index : MAX_CAMERAS - 1;
}

_Bool PlatformCamera_get_isSupported(void) {
  return 1;
}

static char *create_camera(void *globals, int index) {
  char digits[3] = {index > 9 ? '1' : '0' + index, index > 9 ? '0' + index - 10 : 0, 0};
  char *core = SystemNew(CORE_SIZE, 1);
  CoreCamera_construct(core, digits);
  void *internal = SystemNew(INTERNAL_SIZE, 1);  // no AVCaptureDevice
  memset(internal, 0, INTERNAL_SIZE);
  char *camera = SystemNew(CAMERA_SIZE, 1);
  PlatformCamera_construct(camera, globals, core, internal);
  return camera;
}

// Called before each look at the list: cameras plugged in since are added at its end
void PlatformCameraManager_LazyInitialize(void *cameras, const char *unused) {
  char **end = &FIELD(char *, cameras, CAMERAS_FIRST);
  while (*end) {
    end = &FIELD(char *, *end, CAMERA_NEXT);
  }
  int count = host_cap_count(CAMERA);
  for (int i = FIELD(int, cameras, CAMERAS_COUNT); i < count && i < MAX_CAMERAS; i++) {
    char *camera = create_camera(FIELD(void *, cameras, CAMERAS_GLOBALS), i);
    *end = camera;
    end = &FIELD(char *, camera, CAMERA_NEXT);
    CoreCamera_Initialize(FIELD(char *, camera, CAMERA_CORE), camera);
    FIELD(int, cameras, CAMERAS_COUNT)++;
  }
}

void PlatformCamera_GetName(void *camera, void *player, int *atom) {
  char name[MAX_NAME];
  host_cap_name(CAMERA, index_of(camera), name, sizeof name);
  ScriptAtom_SetString(atom, player, name, 6);
}

static void add_mode(void *camera, int width, int height, int rate) {
  CameraMode *mode = FIELD(CameraMode *, FIELD(char *, camera, CAMERA_CORE), CORE_MODES);
  for (; mode; mode = mode->next) {
    if (mode->width == width && mode->height == height) {
      mode->rate = rate;
      return;
    }
  }
  PlatformCamera_AddMode(camera, width, height, rate);
}

static int at_least(int value, int least) {
  return value < least ? least : value;
}

void PlatformCamera_InitializeModes(void *camera, const CameraMode *wanted) {
  if (!wanted) {
    add_mode(camera, 640, 480, 30);
    add_mode(camera, 320, 240, 30);
    add_mode(camera, 160, 120, 15);
    return;
  }
  add_mode(camera, at_least(wanted->width, 16), at_least(wanted->height, 12), at_least(wanted->rate, 1));
}

void PlatformCamera_StartCapture(void *camera) {
  if (FIELD(uint8_t, camera, CAMERA_CAPTURING) || FIELD(uint8_t, camera, CAMERA_PAUSED)) {
    return;
  }
  char *core = FIELD(char *, camera, CAMERA_CORE);
  int index = index_of(camera);
  FIELD(uint8_t, camera, CAMERA_CAPTURING) = 1;
  running[index] = camera;
  host_cam_start(index, FIELD(int, core, CORE_WIDTH), FIELD(int, core, CORE_HEIGHT),
                 FIELD(double, core, CORE_RATE));
}

static void stop(void *camera) {
  int index = index_of(camera);
  FIELD(uint8_t, camera, CAMERA_CAPTURING) = 0;
  if (running[index] == camera) {
    running[index] = NULL;
  }
  host_cam_stop(index);
}

void PlatformCamera_StopCapture(void *camera, _Bool flag) {
  FIELD(uint8_t, camera, CAMERA_PAUSED) = 0;
  if (FIELD(uint8_t, camera, CAMERA_CAPTURING)) {
    stop(camera);
  }
}

void PlatformCamera_PauseCapture(void *camera) {
  if (FIELD(uint8_t, camera, CAMERA_CAPTURING) && !FIELD(uint8_t, camera, CAMERA_PAUSED)) {
    stop(camera);
    FIELD(uint8_t, camera, CAMERA_PAUSED) = 1;
  }
}

// BGRA, the bottom row first
void PlatformCamera_PullFrame(void *camera, uint32_t *pixels) {
  char *core = FIELD(char *, camera, CAMERA_CORE);
  int width = FIELD(int, core, CORE_WIDTH), height = FIELD(int, core, CORE_HEIGHT);
  FIELD(int, core, CORE_BYTES_PER_PIXEL) = 4;
  if (!host_cam_pull(index_of(camera), pixels, width, height)) {
    return;
  }
  for (int i = 0, count = width * height; i < count; i++) {
    uint32_t rgba = pixels[i];
    pixels[i] = (rgba & 0xff00ff00) | (rgba >> 16 & 255) | (rgba & 255) << 16;
  }
}

void reflashed_cameras_poll(void) {
  for (int i = 0; i < MAX_CAMERAS; i++) {
    if (running[i] && host_cam_fresh(i)) {
      CoreCamera_QueueFrame(FIELD(void *, running[i], CAMERA_CORE), 1);
    }
  }
}
