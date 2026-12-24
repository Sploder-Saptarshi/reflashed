// The page's cameras and microphones (src/player/capture) behind AIR's Camera and Microphone classes.
//
// AIR has all of Flash Player's machinery (CoreCamera, CameraInstance, Microphone, their manager classes,
// codecs and publishing). What a browser's Flash Player adds, and what the iOS classes did with AVFoundation,
// is in:
//   capture_permission.c   whether the site may use a device, Flash Player's privacy question, and its
//   outcome capture_settings.c     the Settings panel's choices of device, record volume and echo cameras.c
//   the list of cameras, their modes and pictures microphones.c          the list of microphones
// The replaced functions are weakened by native/retarget/weak-symbols.txt.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "../../air-names.h"

#define FIELD(type, object, offset) (*(type *)((char *)(object) + (offset)))

enum { CAMERA = 1, MICROPHONE = 2 };

int host_cap_count(int kind);
int host_cap_name(int kind, int index, char *name, int size);  // UTF-8

enum { MAX_NAME = 256 };

int CorePlayer_CalcCorePlayerVersion(const void *player);
void ScriptAtom_SetString(int *atom, void *player, const char *string, int version);
