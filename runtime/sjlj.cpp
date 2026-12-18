// Real setjmp/longjmp for lifted code using wasm exception handling.
// gen.py wraps every lifted function that calls _setjmp: f_X(){ sj_run(f_X_sjb); } where f_X_sjb is the original body plus
// a resume switch (labels SJ_<retaddr> right after each setjmp call). longjmp throws; the sj_run frame that owns the jmp_buf
// catches, restores the saved registers and re-enters the body at the label after the setjmp call with eax=val.
typedef unsigned int u32;
extern "C" {
extern u32 eax, ebx, esp, ebp, esi, edi;
void rt_trap(const char *) __attribute__((noreturn));
__attribute__((import_module("env"), import_name("host_log"))) void host_log(const char *s);
u32 sj_resume;
static u32 sj_cur, sj_ctr, lj_buf, lj_val;
static void *cur_exc;
// guest jmp_buf (glibc i386 layout words): 0 ebx 1 esi 2 edi 3 ebp 4 esp 5 pc 6 owner-frame id
#define W(b, i) (*(u32 *)(unsigned long)((b) + 4 * (i)))
#define ARG(i) (*(u32 *)(unsigned long)(esp + 4 + 4 * (i)))

u32 rt_sj_get(void) { return sj_cur; } void rt_sj_set(u32 v) { sj_cur = v; }
static inline u32 get_sp() { u32 r; __asm__ volatile("global.get __stack_pointer\n\tlocal.set %0" : "=r"(r)); return r; }
static inline void set_sp(u32 v) { __asm__ volatile("local.get %0\n\tglobal.set __stack_pointer" : : "r"(v)); }

// tag + EH runtime stubs (no libc++abi needed)
void *__cxa_begin_catch(void *p) { cur_exc = p; return p; }
void __cxa_end_catch() {}
void __cxa_rethrow() { __builtin_wasm_throw(0, cur_exc); }
int __gxx_wasm_personality_v0() { return 0; }

void imp__setjmp(void) {            // called as cdecl: [esp]=retaddr, [esp+4]=buf
  u32 b = ARG(0);
  W(b, 0) = ebx; W(b, 1) = esi; W(b, 2) = edi; W(b, 3) = ebp;
  W(b, 4) = esp + 4;                // esp after return (matches the call-site pop)
  W(b, 5) = *(u32 *)(unsigned long)esp;
  W(b, 6) = sj_cur;
  eax = 0;
}
void imp___sigsetjmp(void) { imp__setjmp(); }
static void do_longjmp(u32 b, u32 v) {
  lj_buf = b; lj_val = v ? v : 1;
  __builtin_wasm_throw(0, &lj_buf);
}
void imp_longjmp(void) { do_longjmp(ARG(0), ARG(1)); }
void imp__longjmp(void) { do_longjmp(ARG(0), ARG(1)); }
void imp___longjmp_chk(void) { do_longjmp(ARG(0), ARG(1)); }
void imp_siglongjmp(void) { do_longjmp(ARG(0), ARG(1)); }

// cooperative threads (libc_shim.c): blocking aborts the thread with a wasm exception (cheap) instead of a trap.
// The thrown buffer has owner id 0, so every sj_run frame on the thread's stack rethrows it.
void rt_thread_body(void);
static u32 abort_buf[8];
void rt_thread_abort(void) { lj_buf = (u32)(unsigned long)abort_buf; __builtin_wasm_throw(0, &lj_buf); }
void rt_thread_entry(void) {
  u32 sp = get_sp(), sc = sj_cur; bool aborted = false;
  try { rt_thread_body(); } catch (...) { aborted = true; }
  if (aborted) { set_sp(sp); sj_cur = sc; }
}

void sj_run(void (*body)(void)) {
  u32 me = ++sj_ctr, prev = sj_cur, sp = get_sp();
  for (;;) {
    sj_cur = me;
    bool again = false;
    try { body(); sj_cur = prev; return; }
    catch (...) { again = true; }
    set_sp(sp);
    if (W(lj_buf, 6) != me) { sj_cur = prev; __builtin_wasm_throw(0, &lj_buf); }
    u32 b = lj_buf;
    ebx = W(b, 0); esi = W(b, 1); edi = W(b, 2); ebp = W(b, 3); esp = W(b, 4);
    sj_resume = W(b, 5); eax = lj_val;
    (void)again;
  }
}
}
