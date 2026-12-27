// avmplus::StUTF8String: an ActionScript string's text, for as long as this is there
#pragma once
#include "../air_names.h"

typedef struct {
  const char *text;
  int length;
} StUTF8String;

StUTF8String *StUTF8String_construct(StUTF8String *utf8, void *string);
StUTF8String *StUTF8String_destroy(StUTF8String *utf8);
