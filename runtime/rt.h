/* Runtime support for lifted x86-32 code compiled to wasm32. */
#pragma once
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;
typedef signed char s8; typedef short s16; typedef int s32; typedef long long s64;

/* x86 address space == wasm linear memory */
extern u32 eax, ecx, edx, ebx, esp, ebp, esi, edi, fs_base, gs_base, df;
#define LD8(a)  (*(volatile u8 *)(unsigned long)(u32)(a))
#define LD16(a) (*(u16 *)(unsigned long)(u32)(a))
#define LD32(a) (*(u32 *)(unsigned long)(u32)(a))
#define LD64(a) (*(u64 *)(unsigned long)(u32)(a))
#define ST8(a,v)  (*(volatile u8 *)(unsigned long)(u32)(a) = (u8)(v))
#define ST16(a,v) (*(u16 *)(unsigned long)(u32)(a) = (u16)(v))
#define ST32(a,v) (*(u32 *)(unsigned long)(u32)(a) = (u32)(v))
#define ST64(a,v) (*(u64 *)(unsigned long)(u32)(a) = (u64)(v))
/* LD8 is volatile only to stop null-address folding; real code never reads address 0 */

/* lazy flags */
enum { CC_LOGIC, CC_ADD, CC_SUB, CC_X, CC_FL };
#define CCVARS u32 cc_op=CC_LOGIC, cc_sz=32; u32 cc_dst=0, cc_a=0, cc_b=0, cc_cf=0, cc_of=0, cc_fl=0
#define SETF(op,sz,r,a,b) do{cc_op=(op);cc_sz=(sz);cc_dst=(u32)(r);cc_a=(u32)(a);cc_b=(u32)(b);}while(0)
#define SETX(sz,r,cf,of) do{cc_op=CC_X;cc_sz=(sz);cc_dst=(u32)(r);cc_cf=(cf);cc_of=(of);}while(0)
#define SETCF(c) do{ u32 cf__=(c), of__=F_OF(); cc_op=CC_X; cc_cf=cf__; cc_of=of__; }while(0)
#define SETZF(z) do{ u32 cf__=F_CF(), of__=F_OF(); cc_op=CC_X; cc_sz=32; cc_dst=(z)?0:1; cc_cf=cf__; cc_of=of__; }while(0)
#define SETMUL(c) do{ cc_op=CC_X; cc_sz=32; cc_dst=1; cc_cf=(c); cc_of=(c); }while(0)
#define RFLAGS_ROT(b,cf,r,l) do{ u32 cf__=(cf), of__=F_OF(); cc_op=CC_X; cc_cf=cf__; cc_of=of__; }while(0)
#define SMASK(sz) ((sz)==32?0xffffffffu:((1u<<(sz))-1u))
#define SBIT(sz) (1u<<((sz)-1))
#define F_ZF() (cc_op==CC_FL?((cc_fl>>6)&1u):((cc_dst&SMASK(cc_sz))==0))
#define F_SF() (cc_op==CC_FL?((cc_fl>>7)&1u):((cc_dst&SBIT(cc_sz))!=0))
#define F_PF() (cc_op==CC_FL?((cc_fl>>2)&1u):((__builtin_popcount(cc_dst&0xff)&1)==0))
#define F_CF() (cc_op==CC_FL?(cc_fl&1u): cc_op==CC_LOGIC?0u: cc_op==CC_ADD?((cc_dst&SMASK(cc_sz))<(cc_a&SMASK(cc_sz))): cc_op==CC_SUB?((cc_a&SMASK(cc_sz))<(cc_b&SMASK(cc_sz))): cc_cf)
#define F_OF() (cc_op==CC_FL?((cc_fl>>11)&1u): cc_op==CC_LOGIC?0u: cc_op==CC_ADD?(((cc_a^cc_dst)&(cc_b^cc_dst)&SBIT(cc_sz))!=0): cc_op==CC_SUB?(((cc_a^cc_b)&(cc_a^cc_dst)&SBIT(cc_sz))!=0): cc_of)
#define SETFL(cf,pf,zf,sf,of) do{ u32 f__=((cf)&1u)|(((pf)&1u)<<2)|(((zf)&1u)<<6)|(((sf)&1u)<<7)|(((of)&1u)<<11); cc_fl=f__; cc_op=CC_FL; }while(0)
#define GETFLAGS() (F_CF()|(F_PF()<<2)|(F_ZF()<<6)|(F_SF()<<7)|(df<<10)|(F_OF()<<11)|0x202u)
#define SETFLAGS(v) do{ u32 v__=(v); df=(v__>>10)&1; cc_fl=v__&0x8c5u; cc_op=CC_FL; }while(0)
#define SAHF() do{ u32 f__=((eax>>8)&0xd5u)|(F_OF()<<11); cc_fl=f__; cc_op=CC_FL; }while(0)
#define LAHF() do{ eax=(eax&0xffff00ffu)|((F_CF()|(F_PF()<<2)|(F_ZF()<<6)|(F_SF()<<7))<<8); }while(0)

void rt_unimpl(const char *what, u32 addr) __attribute__((noreturn));
void rt_trap(const char *what) __attribute__((noreturn));
#define UNIMPL(w,a) rt_unimpl(w,a)
#define TRAP_DIV() rt_trap("divide error")
#define TRAP_HLT() rt_trap("hlt/ud2/int3")
#define NORET() rt_trap("noreturn import returned")
#define FALLOFF(a) rt_unimpl("falloff",a)
#define SYSCALL_INT(n) rt_unimpl("int",n)
#define RET(n) do{ esp+=4+(n); return; }while(0)
#define CPUID() do{ eax=0; ebx=0; ecx=0; edx=0; }while(0)
#define RDTSC() do{ eax=0; edx=0; }while(0)

void call_ind(u32 t);
void call_ind_miss(u32 t) __attribute__((noreturn));
void tail_ind(u32 t);
#include "imports.h"

/* ---------- SIMD ---------- */
#define VT(e,n,sz) typedef e e##x##n __attribute__((vector_size(sz)))
typedef float f32; typedef double f64;
VT(u8,16,16);VT(s8,16,16);VT(u16,8,16);VT(s16,8,16);VT(u32,4,16);VT(s32,4,16);VT(u64,2,16);VT(s64,2,16);VT(f32,4,16);VT(f64,2,16);
VT(u8,8,8);VT(s8,8,8);VT(u16,4,8);VT(s16,4,8);VT(u32,2,8);VT(s32,2,8);VT(u64,1,8);VT(s64,1,8);VT(f32,2,8);
VT(s16,16,32);VT(u16,16,32);VT(s32,8,32);VT(u32,8,32);
extern u64x2 xmm[8]; extern u64x1 mm[8];
#define VLD(T,a) ({ T t_; __builtin_memcpy(&t_,(const void*)(unsigned long)(u32)(a),sizeof(t_)); t_; })
#define VST(a,v) do{ __typeof__(v) t_=(v); __builtin_memcpy((void*)(unsigned long)(u32)(a),&t_,sizeof(t_)); }while(0)
u64x2 psadbw16(u8x16,u8x16); u64x1 psadbw8(u8x8,u8x8);
u8x16 pshufb16(u8x16,u8x16); u8x8 pshufb8(u8x8,u8x8);
static inline float ldf32(u32 a){ float f; __builtin_memcpy(&f,(void*)(unsigned long)a,4); return f; }
static inline double ldf64(u32 a){ double f; __builtin_memcpy(&f,(void*)(unsigned long)a,8); return f; }
static inline void stf32(u32 a,float f){ __builtin_memcpy((void*)(unsigned long)a,&f,4); }
static inline void stf64(u32 a,double f){ __builtin_memcpy((void*)(unsigned long)a,&f,8); }
static inline float u32tof32(u32 v){ float f; __builtin_memcpy(&f,&v,4); return f; }
static inline double u64tof64(u64 v){ double f; __builtin_memcpy(&f,&v,8); return f; }
static inline s32 cvtt_d2i(double d){ if(!(d>-2147483649.0 && d<2147483648.0)) return (s32)0x80000000; return (s32)d; }

/* ---------- x87 (double precision model) ---------- */
extern double fpu_st[8]; extern u32 fpu_top, fpu_cw, fpu_sw;
#define ST(i) fpu_st[(fpu_top+(i))&7]
#define FPUSH(v) do{ double v__=(v); fpu_top=(fpu_top-1)&7; fpu_st[fpu_top]=v__; }while(0)
#define FPOP() do{ fpu_top=(fpu_top+1)&7; }while(0)
#define FCOM(a,b) do{ double a__=(a), b__=(b); fpu_sw&=~0x4500u; if(a__!=a__||b__!=b__) fpu_sw|=0x4500u; else if(a__<b__) fpu_sw|=0x100u; else if(a__==b__) fpu_sw|=0x4000u; }while(0)
#define FCOMI(a,b) do{ double a__=(a), b__=(b); u32 un__=(a__!=a__||b__!=b__); SETFL(un__||a__<b__, un__, un__||a__==b__, 0, 0); }while(0)
#define FXAM() do{ fpu_sw&=~0x4700u; }while(0)
double fpu_rint(double); u64 fist_round(double,int); u64 fist_trunc(double,int);
double ld_m80(u32 a); void st_m80(u32 a,double v);
#define FNSTENV(a) rt_unimpl("fnstenv",a)
#define FLDENV(a) rt_unimpl("fldenv",a)

void rt_trace(u32 f);
