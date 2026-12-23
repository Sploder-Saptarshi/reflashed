#pragma once
#include "../_d.h"
_D_BEGIN

typedef struct mach_timebase_info {
  uint32_t numer, denom;
} mach_timebase_info_data_t;

uint64_t mach_absolute_time(void);
kern_return_t mach_timebase_info(mach_timebase_info_data_t *);
_D_END
