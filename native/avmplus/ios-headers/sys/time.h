#pragma once
#include <time.h>
_D_BEGIN

struct timeval {
  time_t tv_sec;
  suseconds_t tv_usec;
};

struct timezone {
  int tz_minuteswest, tz_dsttime;
};

int gettimeofday(struct timeval *, void *);
_D_END
