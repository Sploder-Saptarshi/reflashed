// RTMFPUtil::Object / Timer / ITimerList / CallbackTimer: the part of Adobe's RTMFP utility library that the
// AIR SDK ships without bitcode (the rest of RTMFPUtil - List, Data, SortedCollection, SimpleTimerList... -
// is in it). Layouts and vtable order come from AIR's own users: Object { vptr, refcount }, Timer { Object,
// fire time, interval, timer list, scheduled }, ITimerList vtable { ~, ~, TimerListDidChange, RemoveTimer,
// GetCurrentTime, FirstTimer, RemoveFirstTimer, InsertTimer } (see SimpleTimerList / RunLoopTimerList). Built
// as armv7 (ARM C++ ABI: ctors return this) and retargeted like AIR's modules.
namespace RTMFPUtil {

class Object {
public:
  Object();
  virtual ~Object();
  Object *Retain();
  Object *Release();

private:
  int m_refs;
};

Object::Object() : m_refs(1) {}

Object::~Object() {}

Object *Object::Retain() {
  m_refs++;
  return this;
}

Object *Object::Release() {
  if (--m_refs == 0) {
    delete this;
    return 0;
  }
  return this;
}

void RetainObject(void *o) {
  if (o) {
    ((Object *)o)->Retain();
  }
}

void ReleaseObject(void *o) {
  if (o) {
    ((Object *)o)->Release();
  }
}

class ITimerList;

class Timer : public Object {
public:
  Timer();
  virtual ~Timer();
  virtual void Fire(unsigned long now);
  static bool TimeIsBefore(unsigned long a, unsigned long b);
  bool IsDueBeforeTimer(Timer *o);
  bool SetNextFireTime(unsigned long t);
  bool Reschedule(int delay);
  void Cancel();
  unsigned long m_fire;
  int m_interval;
  ITimerList *m_list;
  bool m_scheduled;
};

class ITimerList {
public:
  virtual ~ITimerList() {}

  virtual void TimerListDidChange();
  virtual bool RemoveTimer(Timer *t) = 0;
  virtual unsigned long GetCurrentTime() = 0;
  virtual Timer *FirstTimer() = 0;
  virtual void RemoveFirstTimer() = 0;
  virtual bool InsertTimer(Timer *t) = 0;

  bool ScheduleTimer(Timer *t, int delay, int interval);
  int FireDueTimers();
  bool GetNextFireTime(unsigned long *when);
  int HowLongUntilFirstTimer(int maxWait);
};

void ITimerList::TimerListDidChange() {}

Timer::Timer() : m_fire(0), m_interval(0), m_list(0), m_scheduled(false) {}

Timer::~Timer() {
  Cancel();
}

void Timer::Fire(unsigned long now) {
  (void)now;
}

// the ms clock wraps
bool Timer::TimeIsBefore(unsigned long a, unsigned long b) {
  return (long)(a - b) < 0;
}

bool Timer::IsDueBeforeTimer(Timer *o) {
  return TimeIsBefore(m_fire, o->m_fire);
}

bool ITimerList::ScheduleTimer(Timer *t, int delay, int interval) {
  if (!t) {
    return false;
  }
  if (t->m_scheduled && t->m_list) {
    t->m_list->RemoveTimer(t);
  }
  t->m_list = this;
  t->m_interval = interval;
  t->m_fire = GetCurrentTime() + (delay > 0 ? delay : 0);
  t->m_scheduled = InsertTimer(t);
  return t->m_scheduled;
}

// fire every timer that is due now; repeating timers go back in at their next time
int ITimerList::FireDueTimers() {
  unsigned long now = GetCurrentTime();
  int fired = 0;
  for (Timer *t; (t = FirstTimer()) && !Timer::TimeIsBefore(now, t->m_fire);) {
    t->Retain();
    RemoveFirstTimer();
    t->m_scheduled = false;
    if (t->m_interval > 0) {
      t->m_fire += t->m_interval;
      if (Timer::TimeIsBefore(t->m_fire, now)) {
        t->m_fire = now + t->m_interval;
      }
      t->m_scheduled = InsertTimer(t);
    }
    t->Fire(now);
    fired++;
    t->Release();
  }
  return fired;
}

bool ITimerList::GetNextFireTime(unsigned long *when) {
  Timer *t = FirstTimer();
  if (!t) {
    return false;
  }
  if (when) {
    *when = t->m_fire;
  }
  return true;
}

int ITimerList::HowLongUntilFirstTimer(int maxWait) {
  Timer *t = FirstTimer();
  if (!t) {
    return maxWait;
  }
  long d = (long)(t->m_fire - GetCurrentTime());
  if (d < 0) {
    d = 0;
  }
  if (maxWait >= 0 && d > maxWait) {
    d = maxWait;
  }
  return (int)d;
}

bool Timer::SetNextFireTime(unsigned long t) {
  ITimerList *l = m_list;
  bool was = m_scheduled;
  if (was && l) {
    l->RemoveTimer(this);
  }
  m_fire = t;
  if (was && l) {
    m_scheduled = l->InsertTimer(this);
  }
  return true;
}

bool Timer::Reschedule(int delay) {
  if (!m_list) {
    return false;
  }
  return m_list->ScheduleTimer(this, delay, m_interval);
}

void Timer::Cancel() {
  if (m_scheduled && m_list) {
    m_list->RemoveTimer(this);
  }
  m_scheduled = false;
  m_interval = 0;
}

typedef void (*TimerCallback)(Timer *, unsigned long now, void *ctx);

class CallbackTimer : public Timer {
public:
  CallbackTimer(TimerCallback fn, void *ctx, bool flag);
  virtual void Fire(unsigned long now);

private:
  TimerCallback m_fn;
  void *m_ctx;
  // meaning not known from the callers (Instance::SetCallbackTimer passes it through); kept
  bool m_flag;
};

CallbackTimer::CallbackTimer(TimerCallback fn, void *ctx, bool flag) : m_fn(fn), m_ctx(ctx), m_flag(flag) {}

void CallbackTimer::Fire(unsigned long now) {
  if (m_fn) {
    m_fn(this, now, m_ctx);
  }
}

}  // namespace RTMFPUtil
