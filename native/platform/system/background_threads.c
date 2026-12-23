// The player's threads on a page that has one.
// A socket's connect runs on a TSafeThread (PlatformSocket::ThreadMain: resolve the name, connect, then
// return): the connection is opened when the thread is started and the thread runs, to completion, once it is
// open or was refused (sockets.c). The file, data-feed, decode (AsyncAVDecoder), VP6, microphone and
// ShaderJob threads are coroutines (native/retarget/passes/ThreadCoro.cpp): each runs until it would sleep
// and is resumed from the run loop (reflashed_threads_run) when it was kicked or its time is up. When the
// main thread itself waits (TSafeThread::Stop, TThreadWait::Wait), the coroutines run meanwhile, as they
// would beside it. AIR's own TSafeThread::Start, Stop, CheckForSuspend and TThreadWait::Wait are air_orig_*
// (native/retarget/ir-patches.txt).
#include "../../air-names.h"

#define IMPORT(n) __attribute__((import_module("env"), import_name(n)))
IMPORT("host_now") double host_now(void);
typedef unsigned char u8;
void host_vfs_changed(const char *path, int what);

void PlatformSocket_ThreadMain(void *arg);
void NetConnectionIO_RunWriteThreadBody(void *arg);
void NetConnectionIO_RunReadThreadBody(void *arg);
void PlatformSecureSocket_ThreadMain(void *arg);
// sockets.c
int reflashed_sock_open(const char *host, int port, int tls);
_Bool reflashed_sock_pending(int id);
_Bool reflashed_sock_waiting(int id, _Bool open);
void reflashed_sock_take(int id);
void reflashed_sock_drop(int id);
int reflashed_sock_left(void);
void FileStream_FileThreadFunc(void *arg);
void NetStream_DataFeedThreadEntryFunc(void *arg);
void AsyncAVDecoder_StaticVideoThreadStartProc(void *arg);
void AsyncAVDecoder_StaticAudioThreadStartProc(void *arg);
void VP6VideoDecompressor_threadFunc(void *arg);
void ShaderJobManager_ThreadFunc(void *arg);
void Microphone_RunThreadBody(void *arg);
void FileReference_RunLocalLoadThreadBody(void *arg);
void FileReference_RunLocalSaveThreadBody(void *arg);
void BrowseInfo_RunShowFilePickerThread(void *arg);
// file_dialogs.c
void reflashed_file_dialog_start(void *t, void (*f)(void *), void *arg);
void reflashed_file_dialog_stop(void *t);
_Bool reflashed_file_dialog_pending(void);
void ThreadList_Remove(void *list, void *t);
void air_orig_TSafeThreadStart(void *t, void (*f)(void *), void *arg, int pri, const char *name,
                               unsigned stack, void *list);
extern int reflashed_thread_ok;  // worker_threads.c: pthread_create answers 0 (started) instead of EAGAIN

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

#define CONNECT(f) ((f) == PlatformSocket_ThreadMain || (f) == PlatformSecureSocket_ThreadMain)

// worker_threads.c: another thread goes on
void *reflashed_coro_swap(void *co) {
  Co *was = cur;
  cur = co;
  return was;
}

void reflashed_coro_begin(void *frame) {
  cur->frame = frame;
}

void reflashed_coro_wait(void *w, int ms) {
  cur->wait = w;
  cur->until = cur->soon ? 0 : ms == -1 ? 1e300 : host_now() + (unsigned)ms;
  cur->soon = 0;
}

// sockets.c
void reflashed_coro_wait_sock(int id, _Bool open) {
  cur->wait = 0;
  cur->until = 0;
  cur->on = id;
  cur->open = open;
}

_Bool reflashed_stream_waiting(void *stream);  // apple/CFNetwork/CFStream.m

// before THttpPost::Read (+8 its stream, +100 it is cancelled): whether to wait for an answer
static _Bool http_waits(char *post) {
  void *s = *(void **)(post + 8);
  return s && !post[100] && reflashed_stream_waiting(s);
}

_Bool reflashed_http_wait_read(void *post) {
  if (!http_waits(post)) {
    return 0;
  }
  cur->wait = 0;
  cur->until = 0;
  cur->http = post;
  return 1;
}

// from inside a thread: its next sleep ends at once (codecs/h264.c)
void reflashed_coro_soon(void) {
  if (cur) {
    cur->soon = 1;
  }
}

void *reflashed_coro_self(void) {
  return cur;
}

// from the page: what the thread waits for is there (host_vdec_*)
void reflashed_coro_wake(void *c) {
  if (c) {
    ((Co *)c)->until = 0;
  }
}

// TThreadWait::Wait's answer: false when kicked, true when the time ran out
_Bool reflashed_coro_woken(void) {
  void *w = cur->wait;
  if (w && KICKED(w)) {
    KICKED(w) = 0;
    return 0;
  }
  return 1;
}

void reflashed_coro_done(void) {
  void *t = cur->thread, *l = LIST(t);
  if (cur->start == FileReference_RunLocalSaveThreadBody && SAVE(cur->arg) && !QUIT(t)) {
    host_vfs_changed(SAVEPATH(cur->arg), 3);
  }
  cur->thread = 0;
  if (l) {
    ThreadList_Remove(l, t);
  }
  RUNNING(t) = 0;
  QUIT(t) = 0;
}

static _Bool ready(Co *c, double now) {
  if (!c->thread || c->busy || SUSPENDED(c->thread)) {
    return 0;
  }
  // it waits for the dialog
  if (!c->frame && c->start == FileReference_RunLocalSaveThreadBody && !SAVE(c->arg) &&
      reflashed_file_dialog_pending()) {
    return 0;
  }
  if (c->sock && reflashed_sock_pending(c->sock)) {
    return 0;
  }
  if (c->http && !QUIT(c->thread)) {
    return !http_waits(c->http);
  }
  if (c->on && !QUIT(c->thread)) {
    return !reflashed_sock_waiting(c->on, c->open);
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
    reflashed_sock_take(c->sock);
    c->sock = 0;
    c->start(c->arg);
    reflashed_sock_drop(reflashed_sock_left());
    reflashed_coro_done();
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
void reflashed_threads_run(void) {
  double end = host_now() + 12;
  for (int i = 0; i < 8 && step() && host_now() < end; i++)
    ;
}

// Before a sound buffer is refilled (apple/AudioToolbox/AudioQueue.m): after a slow frame several are due at
// once, and beside real threads the decoders would have worked meanwhile, so their short sleeps count as over
void reflashed_threads_ahead(void) {
  double soon = host_now() + 25;
  if (cur) {
    return;
  }
  for (Co *c = cos; c < top; c++) {
    if (c->thread && !c->busy && c->frame && c->until < soon) {
      c->until = 0;
    }
  }
  reflashed_threads_run();
}

void TSafeThread_Start(void *t, void (*f)(void *), void *arg, int pri, const char *name, unsigned stack,
                       void *list) {
  if (f == BrowseInfo_RunShowFilePickerThread) {
    reflashed_file_dialog_start(t, f, arg);
    return;
  }
  Co *c = 0;
  if (CONNECT(f) || f == NetConnectionIO_RunWriteThreadBody || f == NetConnectionIO_RunReadThreadBody ||
      f == FileStream_FileThreadFunc || f == NetStream_DataFeedThreadEntryFunc ||
      f == VP6VideoDecompressor_threadFunc || f == ShaderJobManager_ThreadFunc ||
      f == Microphone_RunThreadBody || f == FileReference_RunLocalLoadThreadBody ||
      f == FileReference_RunLocalSaveThreadBody || f == AsyncAVDecoder_StaticVideoThreadStartProc ||
      f == AsyncAVDecoder_StaticAudioThreadStartProc) {
    for (Co *k = cos; k < cos + MAX && !c; k++) {
      if (!k->thread && !k->busy) {
        c = k;
      }
    }
  }
  reflashed_thread_ok = c != 0;
  air_orig_TSafeThreadStart(t, f, arg, pri, name, stack, list);
  reflashed_thread_ok = 0;
  if (c && RUNNING(t)) {
    *c = (Co){.thread = t,
              .start = f,
              .arg = arg,
              .sock = CONNECT(f) ? reflashed_sock_open(HOST(arg), PORT(arg), f != PlatformSocket_ThreadMain)
                                 : 0};
    if (c >= top) {
      top = c + 1;
    }
  }
}

// Stop: ask the thread to quit and let it (and the others) run until it has. It is resumed even when nothing
// kicked it, as if its sleep had just ended, so the page never sits out a wait
_Bool TSafeThread_Stop(void *t, int ms) {
  if (!RUNNING(t)) {
    reflashed_file_dialog_stop(t);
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
      reflashed_sock_drop(c->sock);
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
_Bool TThreadWait_Wait(void *w, int ms) {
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
void TThreadWait_DoSleep(int ms) {
  (void)ms;
  if (!cur) {
    step();
  }
}

void TThreadWait_DoYield(void) {
  if (!cur) {
    step();
  }
}

// a suspended coroutine is not resumed (ready)
void TSafeThread_CheckForSuspend(void *t) {
  (void)t;
}
