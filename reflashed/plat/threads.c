// The player's threads on a page that has one.
// A socket's connect runs on a TSafeThread (PlatformSocket::ThreadMain: resolve the name, connect, then
// return): the connection is opened when the thread is started and the thread runs, to completion, once it is
// open or was refused (sock.c). The file, data-feed, decode (AsyncAVDecoder), VP6, microphone and ShaderJob
// threads are coroutines (tools/air/ThreadCoro.cpp): each runs until it would sleep and is resumed from the
// run loop (air_threads_run) when it was kicked or its time is up. When the main thread itself waits
// (TSafeThread::Stop, TThreadWait::Wait), the coroutines run meanwhile, as they would beside it. AIR's own
// TSafeThread::Start, Stop, CheckForSuspend and TThreadWait::Wait are air_orig_* (tools/air/irpatch.txt).
#define IMPORT(n) __attribute__((import_module("env"), import_name(n)))
IMPORT("host_now") double host_now(void);
typedef unsigned char u8;
void host_vfs_changed(const char *path, int what);

void _ZN14PlatformSocket10ThreadMainEPv(void *arg);
void _ZN15NetConnectionIO18RunWriteThreadBodyEPv(void *arg);
void _ZN15NetConnectionIO17RunReadThreadBodyEPv(void *arg);
void _ZN20PlatformSecureSocket10ThreadMainEPv(void *arg);
// sock.c
int air_sock_open(const char *host, int port, int tls);
_Bool air_sock_pending(int id);
_Bool air_sock_waiting(int id, _Bool open);
void air_sock_take(int id);
void air_sock_drop(int id);
int air_sock_left(void);
void _ZN10FileStream14FileThreadFuncEPv(void *arg);
void _ZN9NetStream23DataFeedThreadEntryFuncEPv(void *arg);
void _ZN10FlashVideo14AsyncAVDecoder26StaticVideoThreadStartProcEPv(void *arg);
void _ZN10FlashVideo14AsyncAVDecoder26StaticAudioThreadStartProcEPv(void *arg);
void _ZN20VP6VideoDecompressor10threadFuncEPS_(void *arg);
void _ZN7avmplus16ShaderJobManager10ThreadFuncEPv(void *arg);
void _ZN10Microphone13RunThreadBodyEPv(void *arg);
void _ZN13FileReference22RunLocalLoadThreadBodyEPv(void *arg);
void _ZN13FileReference22RunLocalSaveThreadBodyEPv(void *arg);
void _ZN10BrowseInfo23RunShowFilePickerThreadEPv(void *arg);
// filechooser.c
void air_file_dialog_start(void *t, void (*f)(void *), void *arg);
void air_file_dialog_stop(void *t);
_Bool air_file_dialog_pending(void);
void _ZN10ThreadList6RemoveEP11TSafeThread(void *list, void *t);
void air_orig_TSafeThreadStart(void *t, void (*f)(void *), void *arg, int pri, const char *name,
                               unsigned stack, void *list);
extern int air_thread_ok;  // green.c: pthread_create answers 0 (started) instead of EAGAIN

// armv7 layouts: TSafeThread {quit 132, running 204, suspended 292, list 296}, TThreadWait {kicked 76}
#define QUIT(t) (*(u8 *)((char *)(t) + 132))
#define RUNNING(t) (*(u8 *)((char *)(t) + 204))
#define SUSPENDED(t) (*(int *)((char *)(t) + 292))
#define LIST(t) (*(void **)((char *)(t) + 296))
#define SAVE(f) (*(u8 *)((char *)(f) + 1108))  // FileReference::SetResultFromSaveDialog's
#define SAVEPATH(f) (*(char **)((char *)(f) + 144))
#define HOST(s) (*(char **)((char *)(s) + 712))  // PlatformSocket's
#define PORT(s) (*(int *)((char *)(s) + 864))
#define KICKED(w) (*(u8 *)((char *)(w) + 76))

// sock: the connection a connect thread waits for; on: the one an RTMP thread waits to open (open) or to
// bring something
typedef struct {
  void *thread, (*start)(void *), *arg, *frame, *wait;
  double until;
  _Bool busy, soon, open;
  int sock, on;
  void *http;
} Co;

// a NetStream takes four to six
enum { MAX = 4096 };

static Co cos[MAX];
static Co *cur, *top = cos;  // top: the end of the slots used so far

#define CONNECT(f) \
  ((f) == _ZN14PlatformSocket10ThreadMainEPv || (f) == _ZN20PlatformSecureSocket10ThreadMainEPv)

// green.c: another thread goes on
void *air_coro_swap(void *co) {
  Co *was = cur;
  cur = co;
  return was;
}

void air_coro_begin(void *frame) {
  cur->frame = frame;
}

void air_coro_wait(void *w, int ms) {
  cur->wait = w;
  cur->until = cur->soon ? 0 : ms == -1 ? 1e300 : host_now() + (unsigned)ms;
  cur->soon = 0;
}

// sock.c
void air_coro_wait_sock(int id, _Bool open) {
  cur->wait = 0;
  cur->until = 0;
  cur->on = id;
  cur->open = open;
}

_Bool air_stream_waiting(void *stream);  // objc/fw/Network.m

// before THttpPost::Read (+8 its stream, +100 it is cancelled): whether to wait for an answer
static _Bool http_waits(char *post) {
  void *s = *(void **)(post + 8);
  return s && !post[100] && air_stream_waiting(s);
}

_Bool air_http_wait_read(void *post) {
  if (!http_waits(post)) {
    return 0;
  }
  cur->wait = 0;
  cur->until = 0;
  cur->http = post;
  return 1;
}

// from inside a thread: its next sleep ends at once (ff/airff.c)
void air_coro_soon(void) {
  if (cur) {
    cur->soon = 1;
  }
}

void *air_coro_self(void) {
  return cur;
}

// from the page: what the thread waits for is there (host_vdec_*)
void air_coro_wake(void *c) {
  if (c) {
    ((Co *)c)->until = 0;
  }
}

// TThreadWait::Wait's answer: false when kicked, true when the time ran out
_Bool air_coro_woken(void) {
  void *w = cur->wait;
  if (w && KICKED(w)) {
    KICKED(w) = 0;
    return 0;
  }
  return 1;
}

void air_coro_done(void) {
  void *t = cur->thread, *l = LIST(t);
  if (cur->start == _ZN13FileReference22RunLocalSaveThreadBodyEPv && SAVE(cur->arg) && !QUIT(t)) {
    host_vfs_changed(SAVEPATH(cur->arg), 3);
  }
  cur->thread = 0;
  if (l) {
    _ZN10ThreadList6RemoveEP11TSafeThread(l, t);
  }
  RUNNING(t) = 0;
  QUIT(t) = 0;
}

static _Bool ready(Co *c, double now) {
  if (!c->thread || c->busy || SUSPENDED(c->thread)) {
    return 0;
  }
  // it waits for the dialog
  if (!c->frame && c->start == _ZN13FileReference22RunLocalSaveThreadBodyEPv && !SAVE(c->arg) &&
      air_file_dialog_pending()) {
    return 0;
  }
  if (c->sock && air_sock_pending(c->sock)) {
    return 0;
  }
  if (c->http && !QUIT(c->thread)) {
    return !http_waits(c->http);
  }
  if (c->on && !QUIT(c->thread)) {
    return !air_sock_waiting(c->on, c->open);
  }
  return !c->frame || (c->wait && KICKED(c->wait)) || now >= c->until;
}

static void run(Co *c) {
  Co *was = cur;
  cur = c;
  c->busy = 1;
  c->on = 0;
  c->http = 0;
  if (CONNECT(c->start)) {
    air_sock_take(c->sock);
    c->sock = 0;
    c->start(c->arg);
    air_sock_drop(air_sock_left());
    air_coro_done();
  } else if (!c->frame) {
    c->start(c->arg);
  } else {
    (*(void (**)(void *))c->frame)(c->frame);
  }
  c->busy = 0;
  cur = was;
}

// each coroutine that has something to do, once; whether any had
static _Bool step(void) {
  _Bool any = 0;
  double now = host_now();
  for (Co *c = cos; c < top; c++) {
    if (ready(c, now)) {
      run(c);
      any = 1;
    }
  }
  return any;
}

// from the run loop, before the timers and before the sound is mixed. The rounds let one thread's work reach
// the next (file -> feed -> decode) in the same turn; the time limit leaves a slow decode room for the frame
// itself
void air_threads_run(void) {
  double end = host_now() + 12;
  for (int i = 0; i < 8 && step() && host_now() < end; i++)
    ;
}

// Before a sound buffer is refilled (objc/fw/Audio.m): after a slow frame several are due at once, and beside
// real threads the decoders would have worked meanwhile, so their short sleeps count as over
void air_threads_ahead(void) {
  double soon = host_now() + 25;
  if (cur) {
    return;
  }
  for (Co *c = cos; c < top; c++) {
    if (c->thread && !c->busy && c->frame && c->until < soon) {
      c->until = 0;
    }
  }
  air_threads_run();
}

void _ZN11TSafeThread5StartEPFvPvES0_NS_9EPriorityEPKcjP10ThreadList(void *t, void (*f)(void *), void *arg,
                                                                     int pri, const char *name,
                                                                     unsigned stack, void *list) {
  if (f == _ZN10BrowseInfo23RunShowFilePickerThreadEPv) {
    air_file_dialog_start(t, f, arg);
    return;
  }
  Co *c = 0;
  if (CONNECT(f) || f == _ZN15NetConnectionIO18RunWriteThreadBodyEPv ||
      f == _ZN15NetConnectionIO17RunReadThreadBodyEPv || f == _ZN10FileStream14FileThreadFuncEPv ||
      f == _ZN9NetStream23DataFeedThreadEntryFuncEPv || f == _ZN20VP6VideoDecompressor10threadFuncEPS_ ||
      f == _ZN7avmplus16ShaderJobManager10ThreadFuncEPv || f == _ZN10Microphone13RunThreadBodyEPv ||
      f == _ZN13FileReference22RunLocalLoadThreadBodyEPv ||
      f == _ZN13FileReference22RunLocalSaveThreadBodyEPv ||
      f == _ZN10FlashVideo14AsyncAVDecoder26StaticVideoThreadStartProcEPv ||
      f == _ZN10FlashVideo14AsyncAVDecoder26StaticAudioThreadStartProcEPv) {
    for (Co *k = cos; k < cos + MAX && !c; k++) {
      if (!k->thread && !k->busy) {
        c = k;
      }
    }
  }
  air_thread_ok = c != 0;
  air_orig_TSafeThreadStart(t, f, arg, pri, name, stack, list);
  air_thread_ok = 0;
  if (c && RUNNING(t)) {
    *c = (Co){.thread = t,
              .start = f,
              .arg = arg,
              .sock = CONNECT(f)
                          ? air_sock_open(HOST(arg), PORT(arg), f != _ZN14PlatformSocket10ThreadMainEPv)
                          : 0};
    if (c >= top) {
      top = c + 1;
    }
  }
}

// Stop: ask the thread to quit and let it (and the others) run until it has. It is resumed even when nothing
// kicked it, as if its sleep had just ended, so the page never sits out a wait
_Bool _ZN11TSafeThread4StopEi(void *t, int ms) {
  if (!RUNNING(t)) {
    air_file_dialog_stop(t);
    return 1;
  }
  QUIT(t) = 1;
  double end = host_now() + ms;
  while (RUNNING(t)) {
    Co *c = 0;
    for (Co *k = cos; k < top; k++) {
      if (k->thread == t) {
        c = k;
      }
    }
    if (!c || c->busy) {
      return 0;  // not one of ours, or the thread stopping itself
    }
    // never ran
    if (!c->frame) {
      air_sock_drop(c->sock);
      c->sock = 0;
      c->thread = 0;
      RUNNING(t) = 0;
      QUIT(t) = 0;
      break;
    }
    run(c);
    if (RUNNING(t)) {
      step();
    }
    if (host_now() >= end) {
      return 0;
    }
  }
  return 1;
}

// Wait on the main thread (in a coroutine it is a suspend point): the others run until one kicks w
_Bool _ZN11TThreadWait4WaitEj(void *w, int ms) {
  double end = ms == -1 ? 1e300 : host_now() + (unsigned)ms;
  while (!KICKED(w)) {
    _Bool any = step();
    if (KICKED(w)) {
      break;
    }
    if (host_now() >= end || (!any && ms == -1)) {
      return 1;  // nobody left who could kick it
    }
    // the page can't sleep: as if the time ran out
    if (!any) {
      return 1;
    }
  }
  KICKED(w) = 0;
  return 0;
}

// a sleep that is no suspend point: on the main thread the others run meanwhile, and nothing is really slept
// through
void _ZN11TThreadWait7DoSleepEi(int ms) {
  (void)ms;
  if (!cur) {
    step();
  }
}

void _ZN11TThreadWait7DoYieldEv(void) {
  if (!cur) {
    step();
  }
}

// a suspended coroutine is not resumed (ready)
void _ZN11TSafeThread15CheckForSuspendEv(void *t) {
  (void)t;
}
