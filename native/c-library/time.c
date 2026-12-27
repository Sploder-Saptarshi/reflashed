// <time.h> and Mach's clock.
#include "c-library.h"

typedef long time_t_;

struct tm_ {
  int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
  long tm_gmtoff;
  char *tm_zone;
};

struct timeval_ {
  long tv_sec;
  int tv_usec;
};

int gettimeofday(struct timeval_ *tv, void *tz) {
  (void)tz;
  double ms = host_date();
  tv->tv_sec = (long)(ms / 1000);
  tv->tv_usec = (int)((ms - tv->tv_sec * 1000.0) * 1000);
  return 0;
}

long time(long *t) {
  long s = (long)(host_date() / 1000);
  if (t) {
    *t = s;
  }
  return s;
}

static int days_from_civil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  int era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int)doe - 719468;
}

struct tm_ *gmtime_r(const long *t, struct tm_ *r) {
  long s = *t;
  long days = s / 86400, rem = s % 86400;
  if (rem < 0) {
    rem += 86400;
    days--;
  }
  r->tm_hour = (int)(rem / 3600);
  r->tm_min = (int)(rem % 3600 / 60);
  r->tm_sec = (int)(rem % 60);
  r->tm_wday = (int)((days + 4) % 7);
  if (r->tm_wday < 0) {
    r->tm_wday += 7;
  }
  long z = days + 719468;
  long era = (z >= 0 ? z : z - 146096) / 146097;
  unsigned doe = (unsigned)(z - era * 146097);
  unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  long y = (long)yoe + era * 400;
  unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  unsigned mp = (5 * doy + 2) / 153;
  unsigned d = doy - (153 * mp + 2) / 5 + 1;
  unsigned m = mp < 10 ? mp + 3 : mp - 9;
  y += m <= 2;
  r->tm_year = (int)(y - 1900);
  r->tm_mon = (int)m - 1;
  r->tm_mday = (int)d;
  r->tm_yday = (int)(days - days_from_civil((int)y, 1, 1));
  r->tm_isdst = 0;
  r->tm_gmtoff = 0;
  r->tm_zone = "UTC";
  return r;
}

struct tm_ *localtime_r(const long *t, struct tm_ *r) {
  return gmtime_r(t, r);
}  // UTC: the visitor's time zone comes from platform/system/time_zone.c and CFTimeZone, which ask the host

typedef struct {
  uint32_t numer, denom;
} mach_tb;

uint64_t mach_absolute_time(void) {
  return (uint64_t)(host_now() * 1e6);
} /* ns */

int mach_timebase_info(mach_tb *i) {
  i->numer = 1;
  i->denom = 1;
  return 0;
}
