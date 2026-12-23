// The timers that everything of these frameworks is scheduled on: fw_tick(), called by the page on every turn
// of its event loop, fires what is due.
#include "frameworks.h"

typedef struct ftimer {
  void *owner;
  double at;
  void (*fn)(void *);
  void *ctx;
  struct ftimer *next;
  int id;
} ftimer;

// in order of time; each belongs to the thread whose run loop fires it
static ftimer *timers;
static int timer_ids;
void host_wake_at(double ms);

int fw_timer_add_for(void *owner, double at, void (*fn)(void *), void *ctx) {
  ftimer *t = calloc(1, sizeof *t);
  t->owner = owner;
  t->at = at;
  t->fn = fn;
  t->ctx = ctx;
  t->id = ++timer_ids;
  ftimer **pp = &timers;
  while (*pp && (*pp)->at <= at) {
    pp = &(*pp)->next;
  }
  t->next = *pp;
  *pp = t;
  if (owner == fw_main()) {
    host_wake_at(at);
  } else {
    reflashed_loop_wake(owner);
  }
  return t->id;
}

int fw_timer_add(double at, void (*fn)(void *), void *ctx) {
  return fw_timer_add_for(fw_self(), at, fn, ctx);
}

void fw_timer_cancel(int id) {
  for (ftimer **pp = &timers; *pp; pp = &(*pp)->next) {
    if ((*pp)->id == id) {
      ftimer *t = *pp;
      *pp = t->next;
      free(t);
      return;
    }
  }
}

// a worker is gone: its timers will never be due
void fw_timers_drop(void *owner) {
  for (ftimer **pp = &timers; *pp;) {
    if ((*pp)->owner == owner) {
      ftimer *t = *pp;
      *pp = t->next;
      free(t);
    } else {
      pp = &(*pp)->next;
    }
  }
}

static ftimer **next_of(void *owner) {
  ftimer **pp = &timers;
  while (*pp && (*pp)->owner != owner) {
    pp = &(*pp)->next;
  }
  return pp;
}

// one turn of the calling thread's run loop; returns ms of its next timer (or -1)
double fw_loop_turn(void) {
  void *self = fw_self();
  BOOL mainloop = self == fw_main();
  ftimer **pp;
  double now = host_now();
  int guard = 0;
  while (*(pp = next_of(self)) && (*pp)->at <= now && guard++ < 1000) {
    ftimer *t = *pp;
    *pp = t->next;
    id pool = fw_pool_push();
    if (t->fn) {
      t->fn(t->ctx);
    }
    fw_pool_pop(pool);
    free(t);
  }
  id pool = fw_pool_push();
  fw_run_sources();
  fw_net_poll();
  if (mainloop) {
    fw_audio_poll();
  }
  fw_pool_pop(pool);
  ftimer *t = *next_of(self);
  double at = t ? t->at : -1;
  if (!mainloop && fw_net_busy()) {
    double soon = host_now() + 4;
    if (at < 0 || soon < at) {
      at = soon;
    }
  }
  return at;
}

// when the main thread's next timer is due (the host asks between frames, once there are workers)
double fw_next_timer(void) {
  ftimer *t = *next_of(fw_main());
  return t ? t->at : 1e300;
}

// called by the host on every turn of its event loop
double fw_tick(void) {
  // the player's background threads (platform/threads/background_threads.c)
  extern void reflashed_threads_run(void);
  reflashed_threads_run();
  return fw_loop_turn();
}

typedef struct {
  id target;
  SEL s;
  id arg;
  BOOL *done;
} later_t;

static void later_fire(void *c) {
  later_t *l = c;
  fw_perform(l->target, l->s, l->arg, nil);
  [l->target release];
  [l->arg release];
  if (l->done) {
    *l->done = YES;
  }
  free(l);
}

void fw_perform_later(id target, SEL s, id arg, double delayMs) {
  later_t *l = calloc(1, sizeof *l);
  l->target = [target retain];
  l->s = s;
  l->arg = [arg retain];
  fw_timer_add(host_now() + delayMs, later_fire, l);
}

void fw_perform_main(id target, SEL s, id arg, BOOL wait) {
  later_t *l = calloc(1, sizeof *l);
  l->target = [target retain];
  l->s = s;
  l->arg = [arg retain];
  BOOL done = NO;
  if (wait) {
    l->done = &done;
  }
  fw_timer_add_for(fw_main(), host_now(), later_fire, l);
  while (wait && !*(volatile BOOL *)&done) {
    extern int usleep(unsigned);
    usleep(1000);
  }
}
