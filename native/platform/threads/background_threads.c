// The player's background threads, on a page that has one thread.
//
// The threads for files, NetStream's data, decoding (AsyncAVDecoder, VP6), the microphone and ShaderJobs are
// coroutines (native/retarget/passes/ThreadCoro.cpp): each runs until it would sleep, and goes on from the
// run loop (reflashed_threads_run) when it was kicked or its time is up. When the main thread itself waits
// (TSafeThread::Stop, TThreadWait::Wait) they run meanwhile, as they would beside it.
//
// A socket's connect runs on a thread too (PlatformSocket::ThreadMain resolves the name, connects and
// returns). The connection is opened when the thread is started, and the thread runs, in one go, once it is
// open or was refused (system/sockets.h).
//
// AIR's own TSafeThread::Start, Stop, CheckForSuspend and TThreadWait::Wait are air_orig_*
// (native/retarget/ir-patches.txt).
#include "../../air_names.h"
#include "../fields.h"
#include "../system/sockets.h"
#include "green_threads.h"

__attribute__((import_module("env"), import_name("host_now"))) double host_now(void);
void host_vfs_changed(const char *path, int what);

// The functions of the threads that are coroutines here
void AsyncAVDecoder_StaticAudioThreadStartProc(void *);
void AsyncAVDecoder_StaticVideoThreadStartProc(void *);
void FileReference_RunLocalLoadThreadBody(void *);
void FileReference_RunLocalSaveThreadBody(void *);
void FileStream_FileThreadFunc(void *);
void Microphone_RunThreadBody(void *);
void NetConnectionIO_RunReadThreadBody(void *);
void NetConnectionIO_RunWriteThreadBody(void *);
void NetStream_DataFeedThreadEntryFunc(void *);
void ShaderJobManager_ThreadFunc(void *);
void VP6VideoDecompressor_threadFunc(void *);
// those that open a connection
void PlatformSocket_ThreadMain(void *);
void PlatformSecureSocket_ThreadMain(void *);
// and the one that shows a file dialog
void BrowseInfo_RunShowFilePickerThread(void *);

// page/file_dialogs.c
void reflashed_file_dialog_start(void *thread, void (*start)(void *), void *argument);
void reflashed_file_dialog_stop(void *thread);
_Bool reflashed_file_dialog_pending(void);

void ThreadList_Remove(void *list, void *thread);
void air_orig_TSafeThreadStart(void *thread, void (*start)(void *), void *argument, int priority,
                               const char *name, unsigned stack_size, void *list);
extern int reflashed_thread_ok;  // pthreads.c: pthread_create answers 0 (started) instead of EAGAIN

// TSafeThread
#define QUIT(thread) FIELD(thread, 132, _Bool)
#define RUNNING(thread) FIELD(thread, 204, _Bool)
#define SUSPENDED(thread) FIELD(thread, 292, int)
#define LIST(thread) FIELD(thread, 296, void *)
// TThreadWait
#define KICKED(wait) FIELD(wait, 76, _Bool)
// FileReference
#define SAVEPATH(reference) FIELD(reference, 144, char *)
#define SAVE(reference) FIELD(reference, 1108, _Bool)  // SetResultFromSaveDialog's
// PlatformSocket
#define HOST(socket) FIELD(socket, 712, char *)
#define PORT(socket) FIELD(socket, 864, int)
// THttpPost
#define STREAM(post) FIELD(post, 8, void *)
#define CANCELLED(post) FIELD(post, 100, _Bool)

typedef struct {
  void *thread;  // the TSafeThread. 0: the slot is free
  void (*start)(void *), *argument;
  void *frame;  // the coroutine's, once it has begun
  _Bool is_running;

  // What it waits for
  void *wait;  // a TThreadWait to be kicked
  double until;
  _Bool skips_next_sleep;
  int connecting;  // the connection that a connect thread is for
  int connection;  // the one an RTMP thread waits for: to open, or to bring something
  _Bool until_open;
  char *post;  // the THttpPost whose answer it waits for
} Coroutine;

// a NetStream takes four to six
enum { MAX_COROUTINES = 4096 };

#define FOREVER 1e300

static Coroutine coroutines[MAX_COROUTINES];
static Coroutine *end_of_used = coroutines;
static Coroutine *current;

#define FOR_EACH_COROUTINE(coroutine) \
  for (Coroutine *coroutine = coroutines; coroutine < end_of_used; coroutine++)

static _Bool connects(void (*start)(void *)) {
  return start == PlatformSocket_ThreadMain || start == PlatformSecureSocket_ThreadMain;
}

static _Bool can_be_coroutine(void (*start)(void *)) {
  return connects(start) || start == NetConnectionIO_RunWriteThreadBody ||
         start == NetConnectionIO_RunReadThreadBody || start == FileStream_FileThreadFunc ||
         start == NetStream_DataFeedThreadEntryFunc || start == VP6VideoDecompressor_threadFunc ||
         start == ShaderJobManager_ThreadFunc || start == Microphone_RunThreadBody ||
         start == FileReference_RunLocalLoadThreadBody || start == FileReference_RunLocalSaveThreadBody ||
         start == AsyncAVDecoder_StaticVideoThreadStartProc ||
         start == AsyncAVDecoder_StaticAudioThreadStartProc;
}

// green_threads.c: another thread goes on
void *reflashed_coro_swap(void *coroutine) {
  Coroutine *before = current;
  current = coroutine;
  return before;
}

// What a coroutine calls (ThreadCoro.cpp)

void reflashed_coro_begin(void *frame) {
  current->frame = frame;
}

void reflashed_coro_wait(void *wait, int ms) {
  current->wait = wait;
  if (current->skips_next_sleep) {
    current->until = 0;
  } else {
    current->until = ms == -1 ? FOREVER : host_now() + (unsigned)ms;
  }
  current->skips_next_sleep = 0;
}

// TThreadWait::Wait's answer: false when kicked, true when the time ran out
_Bool reflashed_coro_woken(void) {
  void *wait = current->wait;
  if (wait && KICKED(wait)) {
    KICKED(wait) = 0;
    return 0;
  }
  return 1;
}

static _Bool saves_file(const Coroutine *coroutine) {
  return coroutine->start == FileReference_RunLocalSaveThreadBody;
}

void reflashed_coro_done(void) {
  void *thread = current->thread, *list = LIST(thread);
  if (saves_file(current) && SAVE(current->argument) && !QUIT(thread)) {
    host_vfs_changed(SAVEPATH(current->argument), 3);
  }
  current->thread = 0;
  if (list) {
    ThreadList_Remove(list, thread);
  }
  RUNNING(thread) = 0;
  QUIT(thread) = 0;
}

// system/player_sockets.c
void reflashed_coro_wait_sock(int connection, _Bool until_open) {
  current->wait = 0;
  current->until = 0;
  current->connection = connection;
  current->until_open = until_open;
}

_Bool reflashed_stream_waiting(void *stream);  // apple/CFNetwork/CFStream.m

static _Bool answer_is_awaited(char *post) {
  void *stream = STREAM(post);
  return stream && !CANCELLED(post) && reflashed_stream_waiting(stream);
}

// Before THttpPost::Read: whether to wait for an answer
_Bool reflashed_http_wait_read(void *post) {
  if (!answer_is_awaited(post)) {
    return 0;
  }
  current->wait = 0;
  current->until = 0;
  current->post = post;
  return 1;
}

// From inside a thread: its next sleep ends at once (codecs/h264.c)
void reflashed_coro_soon(void) {
  if (current) {
    current->skips_next_sleep = 1;
  }
}

void *reflashed_coro_self(void) {
  return current;
}

// From the page: what the thread waits for is there (host_vdec_*)
void reflashed_coro_wake(void *coroutine) {
  if (coroutine) {
    ((Coroutine *)coroutine)->until = 0;
  }
}

// Running them

static _Bool is_ready(Coroutine *coroutine, double now) {
  void *thread = coroutine->thread;
  if (!thread || coroutine->is_running || SUSPENDED(thread)) {
    return 0;
  }
  _Bool awaits_dialog = !coroutine->frame && saves_file(coroutine) && !SAVE(coroutine->argument) &&
                        reflashed_file_dialog_pending();
  if (awaits_dialog || (coroutine->connecting && reflashed_sock_pending(coroutine->connecting))) {
    return 0;
  }
  if (coroutine->post && !QUIT(thread)) {
    return !answer_is_awaited(coroutine->post);
  }
  if (coroutine->connection && !QUIT(thread)) {
    return !reflashed_sock_waiting(coroutine->connection, coroutine->until_open);
  }
  return !coroutine->frame || (coroutine->wait && KICKED(coroutine->wait)) || now >= coroutine->until;
}

static void run(Coroutine *coroutine) {
  Coroutine *before = current;
  current = coroutine;
  coroutine->is_running = 1;
  coroutine->connection = 0;
  coroutine->post = 0;
  if (connects(coroutine->start)) {
    reflashed_sock_take(coroutine->connecting);
    coroutine->connecting = 0;
    coroutine->start(coroutine->argument);
    reflashed_sock_drop(reflashed_sock_left());
    reflashed_coro_done();
  } else if (!coroutine->frame) {
    coroutine->start(coroutine->argument);
  } else {
    // a frame begins with the function that resumes it
    void (*resume)(void *) = *(void (**)(void *))coroutine->frame;
    resume(coroutine->frame);
  }
  coroutine->is_running = 0;
  current = before;
}

// Runs each that has something to do, once. Whether any had
static _Bool run_ready(void) {
  _Bool any = 0;
  double now = host_now();
  FOR_EACH_COROUTINE(coroutine) {
    if (is_ready(coroutine, now)) {
      run(coroutine);
      any = 1;
    }
  }

  return any;
}

// From the run loop, before the timers and before the sound is mixed. The rounds let one thread's work reach
// the next (file, feed, decode) in the same turn; the time limit leaves a slow decoder's movie room for its
// frame
void reflashed_threads_run(void) {
  double end = host_now() + 12;
  int rounds = 0;
  while (rounds++ < 8 && run_ready() && host_now() < end) {
  }
}

// Before a sound buffer is refilled (apple/AudioToolbox/AudioQueue.m): after a slow frame several are due at
// once, and beside real threads the decoders would have worked meanwhile. So their short sleeps count as over
void reflashed_threads_ahead(void) {
  if (current) {
    return;
  }
  double soon = host_now() + 25;
  FOR_EACH_COROUTINE(coroutine) {
    if (coroutine->thread && !coroutine->is_running && coroutine->frame && coroutine->until < soon) {
      coroutine->until = 0;
    }
  }

  reflashed_threads_run();
}

// Threads of ours or of ActionScript, besides the main one
_Bool reflashed_has_other_threads(void) {
  if (has_workers) {
    return 1;
  }
  FOR_EACH_COROUTINE(coroutine) {
    if (coroutine->thread || coroutine->is_running) {
      return 1;
    }
  }
  return 0;
}

// TSafeThread and TThreadWait

static Coroutine *free_coroutine(void) {
  for (Coroutine *coroutine = coroutines; coroutine < coroutines + MAX_COROUTINES; coroutine++) {
    if (!coroutine->thread && !coroutine->is_running) {
      return coroutine;
    }
  }
  return 0;
}

void TSafeThread_Start(void *thread, void (*start)(void *), void *argument, int priority, const char *name,
                       unsigned stack_size, void *list) {
  if (start == BrowseInfo_RunShowFilePickerThread) {
    reflashed_file_dialog_start(thread, start, argument);
    return;
  }
  Coroutine *coroutine = can_be_coroutine(start) ? free_coroutine() : 0;
  reflashed_thread_ok = coroutine != 0;
  air_orig_TSafeThreadStart(thread, start, argument, priority, name, stack_size, list);
  reflashed_thread_ok = 0;
  if (!coroutine || !RUNNING(thread)) {
    return;
  }

  *coroutine = (Coroutine){.thread = thread, .start = start, .argument = argument};
  if (connects(start)) {
    _Bool is_secure = start != PlatformSocket_ThreadMain;
    coroutine->connecting = reflashed_sock_open(HOST(argument), PORT(argument), is_secure);
  }
  if (coroutine >= end_of_used) {
    end_of_used = coroutine + 1;
  }
}

static Coroutine *coroutine_of(void *thread) {
  Coroutine *found = 0;
  FOR_EACH_COROUTINE(coroutine) {
    if (coroutine->thread == thread) {
      found = coroutine;
    }
  }

  return found;
}

// Asks the thread to quit and lets it (and the others) run until it has. It goes on even when nothing kicked
// it, as if its sleep had just ended, so that the page never sits out a wait
_Bool TSafeThread_Stop(void *thread, int ms) {
  if (!RUNNING(thread)) {
    reflashed_file_dialog_stop(thread);
    return 1;
  }
  QUIT(thread) = 1;
  double end = host_now() + ms;
  while (RUNNING(thread)) {
    Coroutine *coroutine = coroutine_of(thread);
    if (!coroutine || coroutine->is_running) {
      return 0;  // not one of ours, or the thread stops itself
    }
    _Bool has_begun = coroutine->frame != 0;
    if (!has_begun) {
      reflashed_sock_drop(coroutine->connecting);
      coroutine->connecting = 0;
      coroutine->thread = 0;
      RUNNING(thread) = 0;
      QUIT(thread) = 0;
      break;
    }
    run(coroutine);
    if (RUNNING(thread)) {
      run_ready();
    }
    if (host_now() >= end) {
      return 0;
    }
  }
  return 1;
}

// On the main thread (a coroutine is suspended there): the others run until one kicks it. The page cannot
// sleep: when none has anything to do, it is as if the time ran out
_Bool TThreadWait_Wait(void *wait, int ms) {
  double end = ms == -1 ? FOREVER : host_now() + (unsigned)ms;
  while (!KICKED(wait)) {
    _Bool any = run_ready();
    if (!KICKED(wait) && (!any || host_now() >= end)) {
      return 1;
    }
  }
  KICKED(wait) = 0;
  return 0;
}

// Sleeps where a coroutine cannot be suspended. On the main thread the others run meanwhile, and nobody
// really sleeps

void TThreadWait_DoSleep(int ms) {
  (void)ms;
  if (!current) {
    run_ready();
  }
}

void TThreadWait_DoYield(void) {
  if (!current) {
    run_ready();
  }
}

// a suspended coroutine does not go on (is_ready)
void TSafeThread_CheckForSuspend(void *thread) {
  (void)thread;
}
