#pragma once
#include "_d.h"
_D_BEGIN
extern int *__error(void);
_D_END
#define errno (*__error())
#define EINTR 4
#define ENOMEM 12
#define EAGAIN 35
#define ETIMEDOUT 60
#define EBUSY 16
#define EINVAL 22
