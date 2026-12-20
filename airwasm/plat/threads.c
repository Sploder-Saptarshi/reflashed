// TSafeThread::Start: the page has one thread (pthread_create says EAGAIN), so a TSafeThread never runs. A socket's
// connect runs on one (PlatformSocket::ThreadMain: resolve the name, connect, then return); it is short, so it runs
// here to completion and PlatformSocket::Poll on the main thread then reports how it went. AIR's own Start is
// air_orig_TSafeThreadStart (tools/air/irpatch.txt).
void _ZN14PlatformSocket10ThreadMainEPv(void *arg);
void air_orig_TSafeThreadStart(void *t, void (*f)(void *), void *arg, int pri, const char *name, unsigned stack, void *list);
void _ZN11TSafeThread5StartEPFvPvES0_NS_9EPriorityEPKcjP10ThreadList(void *t, void (*f)(void *), void *arg, int pri, const char *name, unsigned stack, void *list) {
  if (f == _ZN14PlatformSocket10ThreadMainEPv) { f(arg); return; }
  air_orig_TSafeThreadStart(t, f, arg, pri, name, stack, list);
}
