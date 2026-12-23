// Audio Session (the C API): one session, always active, on the speaker.
#include "frameworks.h"

typedef void (*ASListener)(void *user, uint32_t id, uint32_t size, const void *data);

int AudioSessionInitialize(void *runLoop, void *mode, void *interruption, void *user) {
  (void)runLoop;
  (void)mode;
  (void)interruption;
  (void)user;
  return 0;
}

int AudioSessionAddPropertyListener(uint32_t id, ASListener l, void *user) {
  (void)id;
  (void)l;
  (void)user;
  return 0;
}
