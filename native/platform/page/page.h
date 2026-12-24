// The page around the movie. A browser's plug-in was told of it by the HTML and by scripts; AIR for iOS has
// no page:
//   page_parameters.c   the parameters of the <object> or <embed>, set before the movie's first frame
//   page_look.c         scale mode, alignment, background, transparent window
//   page_addresses.c    the page's address, and addresses relative to it
//   page_methods.c      the methods scripts call on the movie's element (SetVariable, GotoFrame,
//   TGetProperty, ...) navigation.c        links
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../../air-names.h"
#include "../fields.h"

// CorePlayer
#define PLAYER_DISPLAY_LIST 364  // its main window's DisplayList
#define PLAYER_MAIN_MOVIE 428  // level 0's ScriptPlayer, which begins with its ScriptThread
// ScriptThread
#define THREAD_FLAGS 40  // uint16_t:

enum { LOOPS = 1, PLAYS = 2 };

// What the page tells the player, in the order of pageParameters() in src/player/player.ts
typedef enum {
  PAGE_ADDRESS,
  TOP_WINDOW_ADDRESS,
  ALLOW_SCRIPT_ACCESS,
  ALLOW_NETWORKING,
  ALLOW_FULL_SCREEN,
  ALLOW_FULL_SCREEN_INTERACTIVE,
  AS_PROJECTOR,
  SCALE,
  SALIGN,
  BGCOLOR,
  MENU,
  WMODE,
  RESOLVE_AGAINST,  // what stands in for the page's address; none for base "." or a projector
  BASE,  // the base parameter, absolute; none for "."
  PLAY,
  LOOP,
  QUALITY,
  FORCE_SCALE,
  FORCE_ALIGN,
  SCRIPT_SECONDS,
  PLAYER_VERSION,
} PageParameter;

// Its length, 0 when the page does not set it (or it does not fit)
int host_page_param(PageParameter which, char *text, int size);

char *CreateStr(const char *text);  // allocated with SystemNew
void SystemDelete(void *memory);

// page_look.c
_Bool reflashed_same_word(const char *text, const char *lower_case);  // whatever the case of text
void reflashed_look_set_scale(char *display_list, const char *scale);
void reflashed_look_set_align(char *display_list, const char *salign);
_Bool reflashed_look_set_background(char *display_list, const char *color);
void reflashed_look_force(char *display_list, _Bool scale, _Bool align);
int reflashed_look_scale_word(const char *display_list);

// page_parameters.c
extern int reflashed_projector;  // Adobe's projector rather than its plug-in (tests)
