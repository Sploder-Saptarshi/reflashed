// Everything since the last key frame whose pictures aren't all out yet
#include "h264.h"
#include <string.h>
#include "libavutil/mem.h"

void h264_keep(H264 *t, KeptPacket about, const uint8_t *data) {
  KeptPacket *packet = av_malloc(sizeof *packet + about.size);
  if (!packet) {
    return;
  }
  *packet = about;
  packet->next = 0;
  memcpy(packet->data, data, about.size);
  if (!t->kept) {
    t->keptEnd = &t->kept;
  }
  *t->keptEnd = packet;
  t->keptEnd = &packet->next;
}

void h264_set_kept_config(H264 *t, const uint8_t *config, int size) {
  av_freep(&t->keptConfig);
  t->keptConfig = av_malloc(size);
  memcpy(t->keptConfig, config, t->keptConfigSize = size);
}

void h264_drop_first(H264 *t) {
  KeptPacket *first = t->kept;
  if (first->isConfig) {
    h264_set_kept_config(t, first->data, first->size);
  }
  t->kept = first->next;
  av_free(first);
}

void h264_drop_all(H264 *t) {
  while (t->kept) {
    h264_drop_first(t);
  }
}

// The pictures up to pts are out: what lies before the last key frame of those isn't needed any more
void h264_drop_shown(H264 *t, int pts) {
  KeptPacket *key = 0;
  t->lastShown = pts;
  for (KeptPacket *packet = t->kept; packet; packet = packet->next) {
    if (packet->isKey && packet->pts <= pts) {
      key = packet;
    }
  }
  while (key && t->kept != key) {
    h264_drop_first(t);
  }
}
