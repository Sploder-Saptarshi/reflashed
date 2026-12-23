// ScriptObject::SetSlot (AVM1) wants to know whether an object of the new prototype chain has event handlers:
// the first one with some, or null. The chain may be a circle (o.__proto__ = o); AVM1's other walks stop
// after 255 objects as well. events at 40
struct obj {
  char a[12];
  struct obj *proto;
  char b[24];
  int events;
};

struct obj *reflashed_proto_events(struct obj **first) {
  struct obj *o = *first;
  for (int i = 0; o && i < 256; i++, o = o->proto) {
    if (o->events) {
      return o;
    }
  }
  return 0;
}
