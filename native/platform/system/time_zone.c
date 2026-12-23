/* Local time as Flash Player on Windows computes it (avmplus VMPI/WinPortUtils.cpp): the PC's standard
 * offset, plus one hour by THIS year's daylight saving rule, whatever the year of the date. AIR's own
 * (PosixPortUtils, weak) asks localtime_r, which is UTC here. host_tz_rule
 * (src/player/host/language/time-zone.ts) finds the rule from the browser's time zone. */
#include "../../air-names.h"

struct rule {
  int month, dow, week, minute;
}; /* like SYSTEMTIME in a TIME_ZONE_INFORMATION; week 5: the last */

static struct {
  int now, bias;
  struct rule day, std;
} tz = {-1};

void host_tz_rule(void *); /* does nothing within the same minute */
double MakeDay(double, double, double), MakeDate(double, double);
int WeekDay(double), YearFromTime(double);

double VMPI_getLocalTimeOffset(void) {
  host_tz_rule(&tz);
  return tz.bias * 60000.0;
}

static double change(int year, const struct rule *r) { /* ConvertWin32DST */
  double t = MakeDate(MakeDay(year, r->month - 1, 1), r->minute * 60000.0);
  double next = MakeDate(r->month < 12 ? MakeDay(year, r->month, 1) : MakeDay(year + 1, 0, 1), 0);
  int d = r->dow - WeekDay(t);
  if (d < 0) {
    d += 7;
  }
  t += 864e5 * d + 864e5 * 7 * (r->week - 1);
  while (t >= next) {
    t -= 864e5 * 7;
  }
  return t;
}

double VMPI_getDaylightSavingsTA(double time) {
  host_tz_rule(&tz);
  if (!tz.day.month) {
    return 0;
  }
  int year = YearFromTime(time);
  double d = change(year, &tz.day), s = change(year, &tz.std) - 36e5;
  time += tz.bias * 60000.0;
  if (s > d) {
    return time >= d && time < s ? 36e5 : 0;
  }
  return time >= s && time < d ? 0 : 36e5;
}

/* AVM1's Date */
double LocalTZA(double t) {
  (void)t;
  return VMPI_getLocalTimeOffset();
}

double DaylightSavingTA(double t) {
  return VMPI_getDaylightSavingsTA(t);
}
