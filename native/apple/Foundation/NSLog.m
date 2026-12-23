#include "frameworks.h"

void NSLogv(id fmt, va_list ap) {
  id s = [[NSString alloc] initWithFormat:fmt arguments:ap];
  const char *u = [s UTF8String];
  host_log(u, (int)strlen(u));
  [s release];
}

void NSLog(id fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  NSLogv(fmt, ap);
  va_end(ap);
}
