/* Minimal Darwin armv7 (iOS) C declarations so avmplus headers lay out exactly like AIR's build. */
#ifndef _DSYS_D_H
#define _DSYS_D_H
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#ifdef __cplusplus
#  define _D_BEGIN extern "C" {
#  define _D_END }
#else
#  define _D_BEGIN
#  define _D_END
#endif
typedef long ssize_t;
typedef long off_t;
typedef int pid_t;
typedef unsigned int uid_t;
typedef unsigned int gid_t;
typedef unsigned short mode_t;
typedef long time_t;
typedef int suseconds_t;
typedef unsigned int useconds_t;
typedef long clock_t;
typedef int errno_t;
typedef unsigned int u_int;
typedef unsigned char u_char;
typedef unsigned long u_long;
typedef int32_t int32;
typedef unsigned int natural_t;
typedef natural_t mach_port_t;
typedef int kern_return_t;
typedef unsigned long vm_size_t;
typedef unsigned long vm_address_t;
typedef unsigned long vm_offset_t;
#endif
