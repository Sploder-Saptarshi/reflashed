// libdispatch: every queue is served by the browser's one thread, in order, from the timer queue.
#include "frameworks.h"

double host_now(void);
int fw_timer_add_for(void *owner, double at, void (*fn)(void *), void *ctx);
void fw_timer_cancel(int id);
void *_Block_copy(const void *);
void _Block_release(const void *);

// kind 0 queue, 1 timer source
typedef struct dobj {
  int kind, refs;
  id label;
  int suspended;
} dobj;

typedef struct dsrc {
  dobj o;
  void (^handler)(void);
  void (^cancel)(void);
  double start, interval;
  int timer, cancelled, armed;
} dsrc;

dobj _dispatch_main_q = {0, 1 << 30, nil, 0};
const int _dispatch_source_type_timer = 1;
static dobj gq[3] = {{0, 1 << 30}, {0, 1 << 30}, {0, 1 << 30}};

void dispatch_release(dobj *o) {
  if (o && --o->refs == 0) {
    if (o->kind == 1) {
      dsrc *s = (dsrc *)o;
      if (s->timer) {
        fw_timer_cancel(s->timer);
      }
      if (s->handler) {
        _Block_release(s->handler);
      }
      if (s->cancel) {
        _Block_release(s->cancel);
      }
    }
    [o->label release];
    free(o);
  }
}

static void run_block(void *b) {
  id pool = fw_pool_push();
  ((void (^)(void))b)();
  fw_pool_pop(pool);
  _Block_release(b);
}

void dispatch_async(dobj *q, void (^b)(void)) {
  (void)q;
  fw_timer_add_for(fw_main(), host_now(), run_block, _Block_copy(b));
}

typedef void (*dfn)(void *);

typedef struct {
  dfn f;
  void *ctx;
} fcall;

// dispatch_time: nanoseconds on the page's monotonic clock; DISPATCH_TIME_NOW is 0, DISPATCH_TIME_FOREVER ~0
uint64_t dispatch_time(uint64_t when, int64_t delta) {
  if (when == ~0ULL) {
    return when;
  }
  double base = when ? (double)when : host_now() * 1e6;
  double t = base + (double)delta;
  return t < 1 ? 1 : (uint64_t)t;
}

dsrc *dispatch_source_create(const void *type, uintptr_t handle, unsigned long mask, dobj *q) {
  (void)handle;
  (void)mask;
  (void)q;
  if (type != &_dispatch_source_type_timer) {
    return 0;
  }
  dsrc *s = calloc(1, sizeof *s);
  s->o.kind = 1;
  s->o.refs = 1;
  s->o.suspended = 1;
  return s;
}

static void fire(void *p);

static void arm(dsrc *s, double at) {
  if (s->timer) {
    fw_timer_cancel(s->timer);
  }
  s->timer = fw_timer_add_for(fw_main(), at, fire, s);
  s->armed = 1;
}

static void fire(void *p) {
  dsrc *s = p;
  s->timer = 0;
  s->armed = 0;
  if (s->cancelled || s->o.suspended) {
    return;
  }
  if (s->interval > 0 && s->interval < 1e17) {
    double nx = s->start + s->interval;
    double now = host_now();
    while (nx <= now) {
      nx += s->interval;
    }
    s->start = nx;
    arm(s, nx);
  }
  if (s->handler) {
    id pool = fw_pool_push();
    s->handler();
    fw_pool_pop(pool);
  }
}

void dispatch_source_set_timer(dsrc *s, uint64_t start, uint64_t interval, uint64_t leeway) {
  (void)leeway;
  s->start = start == ~0ULL ? 1e300 : start / 1e6;
  s->interval = interval / 1e6;
  if (!s->o.suspended && !s->cancelled && s->start < 1e299) {
    arm(s, s->start);
  }
}

void dispatch_source_set_event_handler(dsrc *s, void (^h)(void)) {
  if (s->handler) {
    _Block_release(s->handler);
  }
  s->handler = h ? _Block_copy(h) : 0;
}

void dispatch_resume(dobj *o) {
  if (!o->suspended) {
    return;
  }
  o->suspended--;
  if (o->kind == 1 && !o->suspended) {
    dsrc *s = (dsrc *)o;
    if (!s->cancelled && !s->armed && s->start < 1e299) {
      arm(s, s->start);
    }
  }
}

void dispatch_source_cancel(dsrc *s) {
  if (s->cancelled) {
    return;
  }
  s->cancelled = 1;
  if (s->timer) {
    fw_timer_cancel(s->timer);
    s->timer = 0;
  }
  if (s->cancel) {
    void (^c)(void) = s->cancel;
    s->cancel = 0;
    dispatch_async(0, c);
    _Block_release(c);
  }
}
