/* Local time as Flash Player on Windows computes it (avmplus VMPI/WinPortUtils.cpp): the PC's standard
 * offset, plus one hour by THIS year's daylight saving rule, whatever the year of the date. AIR's own
 * (PosixPortUtils, weak) asks localtime_r, which is UTC here. host_tz_rule (src/player/host/time-zone.ts)
 * finds the rule from the browser's time zone. */
struct rule {
  int month, dow, week, minute;
}; /* like SYSTEMTIME in a TIME_ZONE_INFORMATION; week 5: the last */

static struct {
  int now, bias;
  struct rule day, std;
} tz = {-1};

void host_tz_rule(void *); /* does nothing within the same minute */
double _ZN7avmplus7MakeDayEddd(double, double, double), _ZN7avmplus8MakeDateEdd(double, double);
int _ZN7avmplus7WeekDayEd(double), _ZN7avmplus12YearFromTimeEd(double);

double _Z23VMPI_getLocalTimeOffsetv(void) {
  host_tz_rule(&tz);
  return tz.bias * 60000.0;
}

static double change(int year, const struct rule *r) { /* ConvertWin32DST */
  double t = _ZN7avmplus8MakeDateEdd(_ZN7avmplus7MakeDayEddd(year, r->month - 1, 1), r->minute * 60000.0);
  double next = _ZN7avmplus8MakeDateEdd(r->month < 12 ? _ZN7avmplus7MakeDayEddd(year, r->month, 1)
                                                      : _ZN7avmplus7MakeDayEddd(year + 1, 0, 1),
                                        0);
  int d = r->dow - _ZN7avmplus7WeekDayEd(t);
  if (d < 0) {
    d += 7;
  }
  t += 864e5 * d + 864e5 * 7 * (r->week - 1);
  while (t >= next) {
    t -= 864e5 * 7;
  }
  return t;
}

double _Z25VMPI_getDaylightSavingsTAd(double time) {
  host_tz_rule(&tz);
  if (!tz.day.month) {
    return 0;
  }
  int year = _ZN7avmplus12YearFromTimeEd(time);
  double d = change(year, &tz.day), s = change(year, &tz.std) - 36e5;
  time += tz.bias * 60000.0;
  if (s > d) {
    return time >= d && time < s ? 36e5 : 0;
  }
  return time >= s && time < d ? 0 : 36e5;
}

/* AVM1's Date */
double _Z8LocalTZAd(double t) {
  (void)t;
  return _Z23VMPI_getLocalTimeOffsetv();
}

double _Z16DaylightSavingTAd(double t) {
  return _Z25VMPI_getDaylightSavingsTAd(t);
}
