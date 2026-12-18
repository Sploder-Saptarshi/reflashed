/* ALSA playback shim: the player dlopen()s libasound and opens a PCM playback device; here it is a sink whose samples are
   forwarded to the host (host_audio_write) and whose clock runs in real time, so the audio thread is paced like on hardware. */
#include "rt.h"
#include <time.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#define RV(x) (eax = (u32)(unsigned long)(x))
#define ARG(n) LD32(esp + 4 + 4 * (n))
__attribute__((import_module("env"), import_name("host_audio_write"))) void host_audio_write(const void *buf, int frames, int rate, int channels, int bytes);
void host_log(const char *);
void rt_block(void); /* libc_shim.c: block the current cooperative thread (returns on main) */
#define ALSA_H 0xc0c0a15au
#define PCM_H 0x0a15a000u
static const char *alsa_names[] = {
  "snd_asoundlib_version",
  "snd_async_handler_get_callback_private",
  "snd_async_handler_get_pcm",
  "snd_card_next",
  "snd_ctl_card_info",
  "snd_ctl_card_info_free",
  "snd_ctl_card_info_get_card",
  "snd_ctl_card_info_get_driver",
  "snd_ctl_card_info_get_id",
  "snd_ctl_card_info_get_longname",
  "snd_ctl_card_info_get_name",
  "snd_ctl_card_info_malloc",
  "snd_ctl_close",
  "snd_ctl_elem_info_clear",
  "snd_ctl_elem_info_free",
  "snd_ctl_elem_info_get_count",
  "snd_ctl_elem_info_get_item_name",
  "snd_ctl_elem_info_get_items",
  "snd_ctl_elem_info_get_max",
  "snd_ctl_elem_info_get_min",
  "snd_ctl_elem_info_get_step",
  "snd_ctl_elem_info_get_type",
  "snd_ctl_elem_info_is_inactive",
  "snd_ctl_elem_info_malloc",
  "snd_ctl_elem_info_set_item",
  "snd_ctl_elem_value_clear",
  "snd_ctl_elem_value_free",
  "snd_ctl_elem_value_get_boolean",
  "snd_ctl_elem_value_get_enumerated",
  "snd_ctl_elem_value_get_integer",
  "snd_ctl_elem_value_malloc",
  "snd_ctl_elem_value_set_boolean",
  "snd_ctl_elem_value_set_enumerated",
  "snd_ctl_elem_value_set_integer",
  "snd_ctl_open",
  "snd_ctl_pcm_info",
  "snd_ctl_pcm_next_device",
  "snd_device_name_free_hint",
  "snd_device_name_get_hint",
  "snd_device_name_hint",
  "snd_hctl_close",
  "snd_hctl_elem_get_interface",
  "snd_hctl_elem_get_name",
  "snd_hctl_elem_info",
  "snd_hctl_elem_next",
  "snd_hctl_elem_read",
  "snd_hctl_elem_write",
  "snd_hctl_first_elem",
  "snd_hctl_load",
  "snd_hctl_open",
  "snd_pcm_avail_update",
  "snd_pcm_close",
  "snd_pcm_delay",
  "snd_pcm_drop",
  "snd_pcm_frames_to_bytes",
  "snd_pcm_hw_params",
  "snd_pcm_hw_params_any",
  "snd_pcm_hw_params_free",
  "snd_pcm_hw_params_get_buffer_size",
  "snd_pcm_hw_params_get_period_size",
  "snd_pcm_hw_params_get_rate_max",
  "snd_pcm_hw_params_get_rate_min",
  "snd_pcm_hw_params_malloc",
  "snd_pcm_hw_params_set_access",
  "snd_pcm_hw_params_set_buffer_size",
  "snd_pcm_hw_params_set_buffer_size_max",
  "snd_pcm_hw_params_set_buffer_size_near",
  "snd_pcm_hw_params_set_buffer_time_near",
  "snd_pcm_hw_params_set_channels",
  "snd_pcm_hw_params_set_format",
  "snd_pcm_hw_params_set_period_size",
  "snd_pcm_hw_params_set_period_size_near",
  "snd_pcm_hw_params_set_period_time_near",
  "snd_pcm_hw_params_set_rate_near",
  "snd_pcm_hw_params_set_rate_resample",
  "snd_pcm_hw_params_sizeof",
  "snd_pcm_info",
  "snd_pcm_info_free",
  "snd_pcm_info_get_id",
  "snd_pcm_info_get_name",
  "snd_pcm_info_malloc",
  "snd_pcm_info_set_device",
  "snd_pcm_info_set_stream",
  "snd_pcm_info_set_subdevice",
  "snd_pcm_open",
  "snd_pcm_prepare",
  "snd_pcm_readi",
  "snd_pcm_resume",
  "snd_pcm_start",
  "snd_pcm_state",
  "snd_pcm_status",
  "snd_pcm_status_dump",
  "snd_pcm_status_malloc",
  "snd_pcm_status_sizeof",
  "snd_pcm_sw_params",
  "snd_pcm_sw_params_current",
  "snd_pcm_sw_params_free",
  "snd_pcm_sw_params_malloc",
  "snd_pcm_sw_params_set_avail_min",
  "snd_pcm_sw_params_set_start_threshold",
  "snd_pcm_sw_params_set_stop_threshold",
  "snd_pcm_sw_params_set_xfer_align",
  "snd_pcm_sw_params_sizeof",
  "snd_pcm_wait",
  "snd_pcm_writei",
  "snd_strerror",
  0 };
typedef struct { u32 rate, ch, fmt, buffer, period; } Hw;
static u32 hw_rate = 44100, hw_ch = 2, hw_fmt = 2, hw_buffer = 8192, hw_period = 2048;
static double t0; static long long written; static int started;
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
static long long played(void) { if (!started) return 0; long long p = (long long)((now_ms() - t0) * hw_rate / 1000.0); return p > written ? written : p; }
static int fmt_bytes(u32 f) { switch (f) { case 0: case 1: return 1; case 2: case 3: return 2; case 10: case 11: return 3; default: return 4; } }
u32 rt_alsa_handle(void) { return ALSA_H; }
u32 rt_alsa_sym(const char *n) { for (int i = 0; alsa_names[i]; i++) if (!strcmp(n, alsa_names[i])) return 0xf3000000u + 4 * i; return 0; }
int rt_alsa_call(u32 t) {
  int i = (t - 0xf3000000u) / 4; const char *n = alsa_names[i]; char b[96]; snprintf(b, sizeof b, "alsa %s", n); host_log(b);
  eax = 0;
  #define IS(s) (!strcmp(n, s))
  if (IS("snd_pcm_open")) { if (ARG(2) != 0) RV(-19); else { ST32(ARG(0), PCM_H); } }
  else if (IS("snd_pcm_hw_params_malloc") || IS("snd_pcm_sw_params_malloc") || IS("snd_pcm_status_malloc") || IS("snd_pcm_info_malloc")) { ST32(ARG(0), (u32)(unsigned long)calloc(1, 1024)); }
  else if (IS("snd_pcm_hw_params_sizeof") || IS("snd_pcm_sw_params_sizeof") || IS("snd_pcm_status_sizeof")) RV(1024);
  else if (IS("snd_pcm_hw_params_set_channels")) hw_ch = ARG(2);
  else if (IS("snd_pcm_hw_params_set_format")) hw_fmt = ARG(2);
  else if (IS("snd_pcm_hw_params_set_rate_near")) { hw_rate = LD32(ARG(2)); }
  else if (IS("snd_pcm_hw_params_set_buffer_size_near") || IS("snd_pcm_hw_params_set_buffer_size_max")) { hw_buffer = LD32(ARG(2)); }
  else if (IS("snd_pcm_hw_params_set_buffer_size")) hw_buffer = ARG(2);
  else if (IS("snd_pcm_hw_params_set_period_size_near")) { hw_period = LD32(ARG(2)); }
  else if (IS("snd_pcm_hw_params_set_period_size")) hw_period = ARG(2);
  else if (IS("snd_pcm_hw_params_set_buffer_time_near")) { u32 us = LD32(ARG(2)); hw_buffer = (u32)((unsigned long long)us * hw_rate / 1000000u); }
  else if (IS("snd_pcm_hw_params_set_period_time_near")) { u32 us = LD32(ARG(2)); hw_period = (u32)((unsigned long long)us * hw_rate / 1000000u); }
  else if (IS("snd_pcm_hw_params_get_buffer_size")) ST32(ARG(1), hw_buffer);
  else if (IS("snd_pcm_hw_params_get_period_size")) { ST32(ARG(1), hw_period); if (ARG(2)) ST32(ARG(2), 0); }
  else if (IS("snd_pcm_hw_params_get_rate_min")) { ST32(ARG(1), 8000); if (ARG(2)) ST32(ARG(2), 0); }
  else if (IS("snd_pcm_hw_params_get_rate_max")) { ST32(ARG(1), 48000); if (ARG(2)) ST32(ARG(2), 0); }
  else if (IS("snd_pcm_frames_to_bytes")) RV(ARG(1) * hw_ch * fmt_bytes(hw_fmt));
  else if (IS("snd_pcm_start") || IS("snd_pcm_prepare")) { }
  else if (IS("snd_pcm_state")) RV(started ? 3 : 2);
  else if (IS("snd_pcm_writei")) { u32 fr = ARG(2); if (!started) { started = 1; t0 = now_ms(); }
    host_audio_write((const void *)(unsigned long)ARG(1), fr, hw_rate, hw_ch, fmt_bytes(hw_fmt)); written += fr; RV(fr); }
  else if (IS("snd_pcm_avail_update")) { long long q = written - played(); long long a = (long long)hw_buffer - q; RV(a < 0 ? 0 : a); }
  else if (IS("snd_pcm_delay")) { ST32(ARG(1), (u32)(written - played())); }
  else if (IS("snd_pcm_wait")) { long long q = written - played(); if ((long long)hw_buffer - q < (long long)hw_period) rt_block(); RV(1); }
  else if (IS("snd_pcm_drop") || IS("snd_pcm_close")) { started = 0; written = 0; }
  else if (IS("snd_pcm_readi")) RV(-19);
  else if (IS("snd_card_next")) ST32(ARG(0), -1);
  else if (IS("snd_asoundlib_version")) { static char v[] = "1.1.0"; RV(v); }
  else if (IS("snd_device_name_hint") || IS("snd_ctl_open") || IS("snd_hctl_open") || IS("snd_pcm_info") || IS("snd_ctl_pcm_info") || IS("snd_ctl_card_info")) RV(-19);
  esp += 4; return 1;
}
