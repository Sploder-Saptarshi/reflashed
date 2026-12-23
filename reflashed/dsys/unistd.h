#pragma once
#include "_d.h"
_D_BEGIN
long sysconf(int);
int usleep(useconds_t);
unsigned sleep(unsigned);
pid_t getpid(void);
int getpagesize(void);
int close(int);
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
int sched_yield(void);
_D_END
#define _SC_PAGESIZE 29
#define _SC_NPROCESSORS_ONLN 58
