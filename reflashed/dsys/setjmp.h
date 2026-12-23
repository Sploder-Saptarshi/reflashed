#pragma once
#include "_d.h"
_D_BEGIN
#define _JBLEN (10 + 16 + 2)
typedef int jmp_buf[_JBLEN];
int setjmp(jmp_buf) __attribute__((returns_twice));
void longjmp(jmp_buf, int) __attribute__((noreturn));
int _setjmp(jmp_buf) __attribute__((returns_twice));
void _longjmp(jmp_buf, int) __attribute__((noreturn));
_D_END
