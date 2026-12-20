/* Native (i386) stand-in for runtime/rt.h, used only to build runtime/ppb_shim.c into tools/native/pp/pphost.
   The real libpepflashplayer.so runs natively, so guest addresses are plain pointers. The shim's "x86 registers" become
   per-thread variables, and its esp points at a per-thread scratch stack (pphost.c copies each PPB call's arguments there). */
#pragma once
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;
typedef signed char s8; typedef short s16; typedef int s32; typedef long long s64;
extern __thread u32 nat_eax, nat_ecx, nat_edx, nat_ebx, nat_esp, nat_ebp, nat_esi, nat_edi;
#define eax nat_eax
#define ecx nat_ecx
#define edx nat_edx
#define ebx nat_ebx
#define esp nat_esp
#define ebp nat_ebp
#define esi nat_esi
#define edi nat_edi
#define LD8(a)  (*(volatile u8 *)(unsigned long)(u32)(a))
#define LD16(a) (*(u16 *)(unsigned long)(u32)(a))
#define LD32(a) (*(u32 *)(unsigned long)(u32)(a))
#define LD64(a) (*(u64 *)(unsigned long)(u32)(a))
#define ST8(a,v)  (*(volatile u8 *)(unsigned long)(u32)(a) = (u8)(v))
#define ST16(a,v) (*(u16 *)(unsigned long)(u32)(a) = (u16)(v))
#define ST32(a,v) (*(u32 *)(unsigned long)(u32)(a) = (u32)(v))
#define ST64(a,v) (*(u64 *)(unsigned long)(u32)(a) = (u64)(v))
extern __thread double nat_fret; extern __thread int nat_fset;
#define FPUSH(v) do{ nat_fret = (v); nat_fset = 1; }while(0)
extern u32 nat_ppb_base;
#define PPB_BASE nat_ppb_base
void call_ind(u32 t);
