/* Session 57: displacement-folded memory access for lifted code (tools/memofs.py). base + o as pointer arithmetic, so clang puts o into the
   wasm load/store offset instead of an i32.add. Same access width and semantics as the LD/ST/VLD/VST/ldf/stf forms in rt.h. */
#pragma once
#define MO_P(b,o) ((u8 *)(unsigned long)(u32)(b) + (o))
#define LDO8(b,o)  (*(volatile u8 *)MO_P(b,o))
#define LDO16(b,o) (*(u16 *)MO_P(b,o))
#define LDO32(b,o) (*(u32 *)MO_P(b,o))
#define LDO64(b,o) (*(u64 *)MO_P(b,o))
#define STO8(b,o,v)  (*(volatile u8 *)MO_P(b,o) = (u8)(v))
#define STO16(b,o,v) (*(u16 *)MO_P(b,o) = (u16)(v))
#define STO32(b,o,v) (*(u32 *)MO_P(b,o) = (u32)(v))
#define STO64(b,o,v) (*(u64 *)MO_P(b,o) = (u64)(v))
#define VLDO(T,b,o) ({ T t_; __builtin_memcpy(&t_,(const void*)MO_P(b,o),sizeof(t_)); t_; })
#define VSTO(b,o,v) do{ __typeof__(v) t_=(v); __builtin_memcpy((void*)MO_P(b,o),&t_,sizeof(t_)); }while(0)
#define ldfo32(b,o) ({ float f_; __builtin_memcpy(&f_,(const void*)MO_P(b,o),4); f_; })
#define ldfo64(b,o) ({ double f_; __builtin_memcpy(&f_,(const void*)MO_P(b,o),8); f_; })
#define stfo32(b,o,v) do{ float f_=(v); __builtin_memcpy((void*)MO_P(b,o),&f_,4); }while(0)
#define stfo64(b,o,v) do{ double f_=(v); __builtin_memcpy((void*)MO_P(b,o),&f_,8); }while(0)
