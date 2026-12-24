// AIR's structures have no headers here: their fields are read by offset (armv7 layout, which wasm32 shares).
// These are the ones that several files read; a file has its own next to their use.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define FIELD(object, offset, type) (*(type *)((char *)(object) + (offset)))

#define RUNTIME_PLAYER 52  // AIRRuntime: its CTPlayer, a CorePlayer

// CorePlayer
#define PLAYER_GLOBALS 32  // CoreGlobals*
#define PLAYER_AVM_CORE 60  // PlayerAvmCore*
#define PLAYER_DEBUGGER 68  // PlayerDebugger, a part of it
#define PLAYER_HAS_BASE 352  // bool
#define PLAYER_DISPLAY_LIST 364  // the main window's DisplayList
#define PLAYER_MAIN_MOVIE 428  // level 0's ScriptPlayer, which begins with its ScriptThread
#define PLAYER_STACK 768  // ActionScriptStack
#define PLAYER_FOCUSED_WINDOW 956
#define PLAYER_MENU_OWNER 1652  // the InteractiveObject whose context menu it is
#define PLAYER_BASE 2216  // char*
#define PLAYER_CAMERAS 2224  // CameraInstanceManager*
#define PLAYER_MICROPHONES 2228  // MicrophoneInstanceManager*
#define PLAYER_SHARED_OBJECTS 2328  // SharedObjectList*
#define PLAYER_USES_CODEPAGE 2760  // bool: System.useCodepage

// coreplayer::View
#define VIEW_PLAYER 32
#define VIEW_DISPLAY_LIST 36
#define VIEW_DISPLAY_CONTEXT 44
#define VIEW_STAGE3D 96  // entry 0

// DisplayList
#define DISPLAY_LIST_TRANSPARENT 4  // bool
#define DISPLAY_LIST_ROOT 328  // SObject*
#define DISPLAY_LIST_SHOWS_MENU 481  // bool: Stage.showDefaultContextMenu
#define DISPLAY_LIST_VIEW 668
#define DISPLAY_LIST_SCALE 788  // scale mode (0 showAll, 1 noBorder, 2 exactFit, 3 noScale) | alignment
#define DISPLAY_LIST_CAMERA 804  // the left of what a zoom shows, or NO_CAMERA
#define DISPLAY_LIST_FOCUS 828  // GCWeakRef to an SObject
#define DISPLAY_LIST_STAGE 868  // StageObject*

enum { SCALE_MODE = 15, NO_SCALE = 3, NO_CAMERA = 0x7ffffff };

// ScriptThread
#define THREAD_FLAGS 40  // uint16_t:
#define THREAD_SOBJECT 56  // its clip
#define THREAD_FRAME 76  // the current one, from 0
#define THREAD_FRAMES 96  // how many
#define THREAD_OBJECT 152  // ThreadScriptObject*

enum { LOOPS = 1, PLAYS = 2 };

// SObject: something on the stage
#define SOBJECT_PARENT 12
#define SOBJECT_CHARACTER 28
#define SOBJECT_DEPTH 32
#define SOBJECT_FLAGS 36
#define SOBJECT_CHILDREN 40  // the array for getChildAt, or NULL
#define SOBJECT_CHILD_COUNT 72
#define SOBJECT_EDGES 88
#define SOBJECT_THREAD 144
#define SOBJECT_AUXILIARY 148  // SObjectAuxiliaryData*; bit 0 is a flag

// SCharacter
#define CHARACTER_FLAGS 13
#define CHARACTER_TYPE 256

enum { EDIT_TEXT = 9 };

// ScriptObject, ActionScript 2's too
#define OBJECT_VTABLE 8
#define OBJECT_CONTEXT 48  // SecurityContext*
#define OBJECT_TYPE 81  // uint8_t: its native type

enum { TEXT_FIELD_TYPE = 2, CAMERA_TYPE = 12, MICROPHONE_TYPE = 13, PRINT_JOB_TYPE = 21 };
