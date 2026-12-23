#pragma once
#include "../_d.h"
_D_BEGIN
int sysctl(int *, u_int, void *, size_t *, void *, size_t);
int sysctlbyname(const char *, void *, size_t *, void *, size_t);
_D_END
#define CTL_HW 6
#define HW_NCPU 3
#define HW_PAGESIZE 7
