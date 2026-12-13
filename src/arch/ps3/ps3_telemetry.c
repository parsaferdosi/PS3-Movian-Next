/*
 *  Copyright (C) 2007-2015 Lonelycoder AB
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/**
 * Per-video telemetry logger for the PlayStation 3 port.
 *
 * See ps3_telemetry.h for the rationale and the public API.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <inttypes.h>
#include <time.h>
#include <unistd.h>

#include <ppu-lv2.h>
#include <rsx/gcm_sys.h>

#include <libavcodec/avcodec.h>

#include "main.h"
#include "misc/minmax.h"
#include "misc/callout.h"
#include "fileaccess/fileaccess.h"
#include "arch/atomic.h"
#include "arch/threads.h"
#include "arch/ps3/ps3_threads.h"
#include "arch/ps3/ps3_telemetry.h"

#define TEL_EV_RING        512
#define TEL_EV_MSG         152
#define TEL_MAX_BYTES      (2 * 1024 * 1024)
#define TEL_STALL_MARK_MS  10000   /* how long a stall stays marked in the report */

/* Implemented in glw_ps3.c (RSX extent pool, values in 16-byte blocks). */
void glw_ps3_get_extent_stats(int *total_kb, int *avail_kb, int *fragments);

/* ------------------------------------------------------------------ */
/* Types                                                              */
/* ------------------------------------------------------------------ */

typedef struct tel_stat {
  uint64_t n;
  uint64_t sum;
  uint32_t min;
  uint32_t max;
  uint32_t tmin_ms;
  uint32_t tmax_ms;
  uint32_t last;
} tel_stat_t;

typedef struct tel_event {
  uint32_t seq;
  uint32_t t_ms;
  uint16_t cat;
  uint16_t len;
  char msg[TEL_EV_MSG];
} tel_event_t;

typedef struct tel_snap {
  tel_stat_t draw, flip, wait, frame;
  tel_stat_t vdec_submit, vdec_wait, pic_lat, audio;
  tel_stat_t lavc_send, lavc_recv, lavc_drain;
  uint64_t vdec_au, vdec_skip, vdec_pic, vdec_drop;
  uint64_t audio_frames, audio_underrun;
  uint64_t lavc_packets, lavc_frames, lavc_errors, lavc_eof;
  uint64_t spu_reported_us;
  uint32_t glw_frames;
  int64_t dt_us;
} tel_snap_t;

static atomic_t tel_active;

/* The report is buffered in RAM and written once when the session ends.
 * Writing to the memory stick (or waiting on a lock held by a writer) from
 * inside the 1 Hz callout stalled that thread for 50-60 seconds in testing,
 * which destroyed the sampling cadence. Keeping all report I/O out of the
 * sampler makes each ### SEC block a real one-second bucket. */
static char *tel_out;
static size_t tel_out_len;
static size_t tel_out_cap;

static struct {
  int inited;
  int truncated;
  void *fh;
  char path[512];

  int64_t t_start;
  int64_t last_sec_us;
  int64_t last_frame_us;
  uint32_t sec;
  uint32_t stall_mark_until_ms;

  /* Video identity (copied at begin) */
  char url[512];
  char container[64];
  char codec[64];
  int width, height;
  double fps;
  int hw_accel;
  int vdec_spus;
  int vdec_1080p60;
  int audio_channels;
  int audio_rate;
  int audio_mode;

  /* Current second */
  tel_stat_t s_draw, s_flip, s_wait, s_frame;
  tel_stat_t s_vdec_submit, s_vdec_wait, s_pic_lat, s_audio;
  tel_stat_t s_lavc_send, s_lavc_recv, s_lavc_drain;
  uint64_t s_vdec_au, s_vdec_skip, s_vdec_pic, s_vdec_drop;
  uint64_t s_audio_frames, s_audio_underrun;
  uint64_t s_lavc_packets, s_lavc_frames, s_lavc_errors, s_lavc_eof;
  uint64_t s_spu_reported_us;
  uint32_t s_glw_frames;

  /* Whole session */
  tel_stat_t t_draw, t_flip, t_wait, t_frame;
  tel_stat_t t_vdec_submit, t_vdec_wait, t_pic_lat, t_audio;
  tel_stat_t t_lavc_send, t_lavc_recv, t_lavc_drain;
  uint64_t t_vdec_au, t_vdec_skip, t_vdec_pic, t_vdec_drop;
  uint64_t t_audio_frames, t_audio_underrun;
  uint64_t t_lavc_packets, t_lavc_frames, t_lavc_errors, t_lavc_eof;
  uint64_t t_spu_reported_us;
  uint64_t t_glw_frames;

  /* Live state for the report */
  int vram_total_kb, vram_avail_kb, vram_frag;
  int threads;
  int sys_total_kb, sys_avail_kb;
  int fifo_get, fifo_put, fifo_get_prev;
  int pic_queue;
  int avdiff_code;
  int64_t avdiff_us;
} ps3_tel;

/* Captured before ps3_telemetry_begin(): the decoder is created first. */
static struct {
  int valid;
  int spus;
  int is_1080p60;
} tel_vdec_info;

static int tel_audio_ch;
static int tel_audio_rate;
static int tel_audio_mode = -1;

static hts_mutex_t tel_mutex;
static hts_mutex_t tel_io_mutex;
static hts_mutex_t tel_ev_mutex;

static tel_event_t tel_ring[TEL_EV_RING];
static atomic_t tel_ev_write;
static atomic_t tel_ev_read;
static atomic_t tel_ev_dropped;

static callout_t tel_callout;

static void ps3_telemetry_tick(callout_t *co, void *aux);

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

static void
tel_lock_init(void)
{
  if(ps3_tel.inited)
    return;
  hts_mutex_init(&tel_mutex);
  hts_mutex_init(&tel_io_mutex);
  hts_mutex_init(&tel_ev_mutex);
  ps3_tel.inited = 1;
}

static const char *
tel_cat_str(int cat)
{
  switch(cat) {
  case PS3_TELEM_CAT_SESSION: return "SESSION";
  case PS3_TELEM_CAT_GLW:     return "GLW";
  case PS3_TELEM_CAT_VDEC:    return "VDEC";
  case PS3_TELEM_CAT_AUDIO:   return "AUDIO";
  case PS3_TELEM_CAT_DEMUX:   return "DEMUX";
  case PS3_TELEM_CAT_TEXTURE: return "TEXTURE";
  case PS3_TELEM_CAT_SYNC:    return "SYNC";
  case PS3_TELEM_CAT_STALL:   return "STALL";
  default:                    return "MISC";
  }
}

static const char *
tel_codec_name(int id)
{
  switch(id) {
  case AV_CODEC_ID_H264:       return "h264";
  case AV_CODEC_ID_MPEG2VIDEO: return "mpeg2";
  case AV_CODEC_ID_MPEG1VIDEO: return "mpeg1";
  case AV_CODEC_ID_HEVC:       return "hevc";
  case AV_CODEC_ID_VP8:        return "vp8";
  case AV_CODEC_ID_VP9:        return "vp9";
  case AV_CODEC_ID_AV1:        return "av1";
  case AV_CODEC_ID_MPEG4:      return "mpeg4";
  default:                     return "codec";
  }
}

static const char *
tel_speaker_name(int mode)
{
  switch(mode) {
  case 0: return "7.1";
  case 1: return "5.1";
  case 2: return "stereo";
  default: return "unknown";
  }
}

static void
tel_rel(uint32_t ms, char *buf, size_t len)
{
  uint32_t s = ms / 1000;
  snprintf(buf, len, "+%02u:%02u.%03u", s / 60, s % 60, ms % 1000);
}

static void
stat_add(tel_stat_t *s, uint32_t v, uint32_t rel_ms)
{
  if(s->n == 0) {
    s->min = s->max = v;
    s->tmin_ms = s->tmax_ms = rel_ms;
  } else {
    if(v < s->min) {
      s->min = v;
      s->tmin_ms = rel_ms;
    }
    if(v > s->max) {
      s->max = v;
      s->tmax_ms = rel_ms;
    }
  }
  s->n++;
  s->sum += v;
  s->last = v;
}

static void
stat_reset(tel_stat_t *s)
{
  memset(s, 0, sizeof(*s));
}

static void
stat_fmt(char *buf, size_t len, const char *label, const tel_stat_t *s)
{
  char mn[24], mx[24];
  if(s->n == 0) {
    snprintf(buf, len, "%s=-", label);
    return;
  }
  tel_rel(s->tmin_ms, mn, sizeof(mn));
  tel_rel(s->tmax_ms, mx, sizeof(mx));
  snprintf(buf, len,
           "%s=avg %u min %u@%s max %u@%s n=%" PRIu64,
           label, (unsigned)(s->sum / s->n),
           s->min, mn, s->max, mx, s->n);
}

/* Merge a per-second bucket into the session aggregate.  All timestamps are
 * already session-relative milliseconds, so min/max times transfer as-is. */
static void
stat_fold(tel_stat_t *dst, const tel_stat_t *src)
{
  if(src->n == 0)
    return;

  if(dst->n == 0) {
    *dst = *src;
    return;
  }

  if(src->min < dst->min) {
    dst->min = src->min;
    dst->tmin_ms = src->tmin_ms;
  }
  if(src->max > dst->max) {
    dst->max = src->max;
    dst->tmax_ms = src->tmax_ms;
  }
  dst->n += src->n;
  dst->sum += src->sum;
  dst->last = src->last;
}

/* ------------------------------------------------------------------ */
/* File output                                                        */
/* ------------------------------------------------------------------ */

static void
tel_reset_buffer(void)
{
  free(tel_out);
  tel_out = NULL;
  tel_out_len = 0;
  tel_out_cap = 0;
}

/* Called with tel_io_mutex held. The only file I/O of the whole session:
 * one write of the complete buffered report, then close. */
static void
tel_close_locked(void)
{
  if(ps3_tel.fh != NULL) {
    if(tel_out_len > 0 &&
       fa_write(ps3_tel.fh, tel_out, tel_out_len) != (int)tel_out_len) {
      TRACE(TRACE_ERROR, "TELEM", "Failed to write telemetry log %s",
            ps3_tel.path);
    }
    fa_close(ps3_tel.fh);
    ps3_tel.fh = NULL;
  }
  tel_reset_buffer();
}

static void
tel_write(const char *buf, size_t len)
{
  static const char note[] =
    "\n# [truncated: telemetry log size cap reached]\n";
  size_t need;

  if(len == 0 || ps3_tel.truncated)
    return;

  if(tel_out_len + len > TEL_MAX_BYTES) {
    /* Keep the truncation marker inside the cap if there is room. */
    if(tel_out_len + sizeof(note) - 1 <= TEL_MAX_BYTES) {
      memcpy(tel_out + tel_out_len, note, sizeof(note) - 1);
      tel_out_len += sizeof(note) - 1;
    }
    ps3_tel.truncated = 1;
    return;
  }

  need = tel_out_len + len;
  if(need > tel_out_cap) {
    size_t cap = tel_out_cap ? tel_out_cap : 16384;
    char *p;

    while(cap < need)
      cap *= 2;
    if(cap > TEL_MAX_BYTES)
      cap = TEL_MAX_BYTES;

    p = realloc(tel_out, cap);
    if(p == NULL) {
      ps3_tel.truncated = 1;
      return;
    }
    tel_out = p;
    tel_out_cap = cap;
  }

  memcpy(tel_out + tel_out_len, buf, len);
  tel_out_len += len;
}

static void
tel_printf(const char *fmt, ...)
{
  char buf[1024];
  va_list ap;
  int n;

  va_start(ap, fmt);
  n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);

  if(n > 0)
    tel_write(buf, (size_t)MIN((size_t)n, sizeof(buf) - 1));
}

/* ------------------------------------------------------------------ */
/* Path resolution                                                    */
/* ------------------------------------------------------------------ */

static void
tel_stem(const char *url, char *dst, size_t len)
{
  char *dot;

  dst[0] = 0;
  if(url == NULL)
    return;

  fa_url_get_last_component(dst, len, url);
  dot = strrchr(dst, '.');
  if(dot != NULL && dot != dst)
    *dot = 0;
  fa_sanitize_filename(dst);
  if(dst[0] == 0)
    snprintf(dst, len, "video");
}

/**
 * Build a collision-free path in @dir and open it for writing.
 * @dir must be a fa:// URL with a trailing slash (e.g. "file:///dev_hdd0/a/").
 */
static int
tel_open_in(const char *dir, const char *stem)
{
  char path[640];
  char errbuf[128];
  void *fh;
  int n;

  for(n = 0; n < 100; n++) {
    struct fa_stat fs;

    if(n == 0)
      snprintf(path, sizeof(path), "%s%s.telemetry.log", dir, stem);
    else
      snprintf(path, sizeof(path), "%s%s.telemetry-%d.log", dir, stem, n + 1);

    if(fa_stat(path, &fs, errbuf, sizeof(errbuf)))
      break; /* does not exist */
  }
  if(n == 100)
    return -1; /* all collision suffixes already exist */

  fh = fa_open_ex(path, errbuf, sizeof(errbuf), FA_WRITE, NULL);
  if(fh == NULL)
    return -1;

  snprintf(ps3_tel.path, sizeof(ps3_tel.path), "%s", path);
  ps3_tel.fh = fh;
  ps3_tel.truncated = 0;
  return 0;
}

static int
tel_open_file(const char *url)
{
  char parent[512];
  char stem[256];

  tel_stem(url, stem, sizeof(stem));

  /* Local media: write the log next to the video file. Both fa:// and plain
   * absolute paths are accepted by the file access layer for new files. */
  if(url != NULL && (!strncmp(url, "file://", 7) || url[0] == '/') &&
     fa_parent(parent, sizeof(parent), url) == 0) {
    if(tel_open_in(parent, stem) == 0)
      return 0;
  }

  /* Fallback: application cache directory (safe for SMB/BD/zip sources) */
  const char *cp = gconf.cache_path;
  if(cp != NULL && cp[0]) {
    char base[512];
    char dir[544];
    char errbuf[128];
    size_t bl;

    if(!strncmp(cp, "file://", 7))
      snprintf(base, sizeof(base), "%s", cp);
    else
      snprintf(base, sizeof(base), "file://%s", cp);

    bl = strlen(base);
    while(bl > 0 && base[bl - 1] == '/')
      base[--bl] = 0;

    snprintf(dir, sizeof(dir), "%s/telemetry", base);
    fa_makedirs(dir, errbuf, sizeof(errbuf));

    char withslash[560];
    snprintf(withslash, sizeof(withslash), "%s/", dir);
    if(tel_open_in(withslash, stem) == 0)
      return 0;
  }

  return -1;
}

/* ------------------------------------------------------------------ */
/* Event ring                                                         */
/* ------------------------------------------------------------------ */

void
ps3_telemetry_event(ps3_telem_cat_t cat, const char *fmt, ...)
{
  tel_event_t *e;
  va_list ap;
  int w, r, n;

  /* The lock is taken first, then the session flag is checked while holding
   * it. ps3_telemetry_end() clears the flag before it drains the ring under
   * this same lock, so no event can land in a finalized session. */
  if(hts_mutex_trylock(&tel_ev_mutex)) {
    atomic_inc(&tel_ev_dropped);
    return;
  }

  if(!atomic_get(&tel_active)) {
    hts_mutex_unlock(&tel_ev_mutex);
    return;
  }

  w = atomic_get(&tel_ev_write);
  r = atomic_get(&tel_ev_read);

  if(w - r >= TEL_EV_RING) {
    atomic_inc(&tel_ev_dropped);
    hts_mutex_unlock(&tel_ev_mutex);
    return;
  }

  e = &tel_ring[w % TEL_EV_RING];
  e->seq = (uint32_t)w;
  e->t_ms = (uint32_t)((arch_get_ts() - ps3_tel.t_start) / 1000);
  e->cat = (uint16_t)cat;

  va_start(ap, fmt);
  n = vsnprintf(e->msg, sizeof(e->msg), fmt, ap);
  va_end(ap);

  e->len = (n < 0) ? 0 : (uint16_t)MIN((size_t)n, sizeof(e->msg) - 1);

  atomic_set(&tel_ev_write, w + 1);
  hts_mutex_unlock(&tel_ev_mutex);
}

/* Caller must hold tel_ev_mutex. Copy a batch out of the ring, release the
 * lock, then write. Writers only ever trylock, so a slow disk cannot block
 * the decoder: it just drops events while the drain holds the lock. */
static void
tel_drain_events_locked(void)
{
  for(;;) {
    tel_event_t copy[48];
    int n = 0;
    int w, r, i;

    w = atomic_get(&tel_ev_write);
    r = atomic_get(&tel_ev_read);

    while(r < w && n < 48) {
      tel_event_t *e = &tel_ring[r % TEL_EV_RING];
      if(e->seq == (uint32_t)r)
        copy[n++] = *e;
      r++;
    }
    atomic_set(&tel_ev_read, r);

    if(n == 0)
      return;

    hts_mutex_unlock(&tel_ev_mutex);
    for(i = 0; i < n; i++) {
      char ts[24];
      tel_rel(copy[i].t_ms, ts, sizeof(ts));
      tel_printf("[%s] %-7s %s\n", ts, tel_cat_str(copy[i].cat), copy[i].msg);
    }
    hts_mutex_lock(&tel_ev_mutex);
  }
}

static void
tel_drain_events(void)
{
  if(hts_mutex_trylock(&tel_ev_mutex))
    return;
  tel_drain_events_locked();
  hts_mutex_unlock(&tel_ev_mutex);
}

/* Final drain: blocking on the leaf lock is safe (producers hold it only for
 * a vsnprintf) and guarantees no accepted event is lost at session end. */
static void
tel_drain_events_final(void)
{
  hts_mutex_lock(&tel_ev_mutex);
  tel_drain_events_locked();
  hts_mutex_unlock(&tel_ev_mutex);
}

/* ------------------------------------------------------------------ */
/* Stall handling                                                     */
/* ------------------------------------------------------------------ */

static void
tel_stall(const char *why)
{
  uint32_t now_ms = (uint32_t)((arch_get_ts() - ps3_tel.t_start) / 1000);

  /* This marks a stall in the report; it does NOT change sampling rate. */
  hts_mutex_lock(&tel_mutex);
  if(ps3_tel.stall_mark_until_ms < now_ms + TEL_STALL_MARK_MS)
    ps3_tel.stall_mark_until_ms = now_ms + TEL_STALL_MARK_MS;
  hts_mutex_unlock(&tel_mutex);

  ps3_telemetry_event(PS3_TELEM_CAT_STALL, "STALL: %s", why);
}

/* ------------------------------------------------------------------ */
/* Sampling                                                           */
/* ------------------------------------------------------------------ */

static void
tel_sample_state(void)
{
  gcmControlRegister volatile *ctrl = gcmGetControlRegister();

  hts_mutex_lock(&tel_mutex);
  ps3_tel.fifo_get_prev = ps3_tel.fifo_get;
  ps3_tel.fifo_get = ctrl ? (int)ctrl->get : 0;
  ps3_tel.fifo_put = ctrl ? (int)ctrl->put : 0;

  glw_ps3_get_extent_stats(&ps3_tel.vram_total_kb, &ps3_tel.vram_avail_kb,
                           &ps3_tel.vram_frag);

  hts_mutex_lock(&thread_info_mutex);
  {
    thread_info_t *ti;
    int n = 0;
    LIST_FOREACH(ti, &threads, link)
      n++;
    ps3_tel.threads = n;
  }
  hts_mutex_unlock(&thread_info_mutex);

  struct {
    uint32_t total;
    uint32_t avail;
  } meminfo;

  if(!Lv2Syscall1(352, (uint64_t)&meminfo)) {
    ps3_tel.sys_total_kb = meminfo.total / 1024;
    ps3_tel.sys_avail_kb = meminfo.avail / 1024;
  }
  hts_mutex_unlock(&tel_mutex);
}

/* Take a snapshot of the current second, fold it into the session totals and
 * reset the per-second buckets.  Must be called with tel_mutex held. */
static void
tel_capture_locked(uint32_t dt_us, tel_snap_t *sn)
{
  memset(sn, 0, sizeof(*sn));

  sn->draw        = ps3_tel.s_draw;
  sn->flip        = ps3_tel.s_flip;
  sn->wait        = ps3_tel.s_wait;
  sn->frame       = ps3_tel.s_frame;
  sn->vdec_submit = ps3_tel.s_vdec_submit;
  sn->vdec_wait   = ps3_tel.s_vdec_wait;
  sn->pic_lat     = ps3_tel.s_pic_lat;
  sn->audio       = ps3_tel.s_audio;
  sn->lavc_send   = ps3_tel.s_lavc_send;
  sn->lavc_recv   = ps3_tel.s_lavc_recv;
  sn->lavc_drain  = ps3_tel.s_lavc_drain;
  sn->vdec_au     = ps3_tel.s_vdec_au;
  sn->vdec_skip   = ps3_tel.s_vdec_skip;
  sn->vdec_pic    = ps3_tel.s_vdec_pic;
  sn->vdec_drop   = ps3_tel.s_vdec_drop;
  sn->audio_frames   = ps3_tel.s_audio_frames;
  sn->audio_underrun = ps3_tel.s_audio_underrun;
  sn->lavc_packets   = ps3_tel.s_lavc_packets;
  sn->lavc_frames    = ps3_tel.s_lavc_frames;
  sn->lavc_errors    = ps3_tel.s_lavc_errors;
  sn->lavc_eof       = ps3_tel.s_lavc_eof;
  sn->spu_reported_us = ps3_tel.s_spu_reported_us;
  sn->glw_frames  = ps3_tel.s_glw_frames;
  sn->dt_us       = dt_us;

  /* No utilization is computed: stage times can overlap across threads and
   * PS3 exposes no valid per-core/SPE busy-time counter. */

  /* Fold raw buckets into the session */
  stat_fold(&ps3_tel.t_draw, &sn->draw);
  stat_fold(&ps3_tel.t_flip, &sn->flip);
  stat_fold(&ps3_tel.t_wait, &sn->wait);
  stat_fold(&ps3_tel.t_frame, &sn->frame);
  stat_fold(&ps3_tel.t_vdec_submit, &sn->vdec_submit);
  stat_fold(&ps3_tel.t_vdec_wait, &sn->vdec_wait);
  stat_fold(&ps3_tel.t_pic_lat, &sn->pic_lat);
  stat_fold(&ps3_tel.t_audio, &sn->audio);
  stat_fold(&ps3_tel.t_lavc_send, &sn->lavc_send);
  stat_fold(&ps3_tel.t_lavc_recv, &sn->lavc_recv);
  stat_fold(&ps3_tel.t_lavc_drain, &sn->lavc_drain);

  ps3_tel.t_vdec_au       += sn->vdec_au;
  ps3_tel.t_vdec_skip     += sn->vdec_skip;
  ps3_tel.t_vdec_pic      += sn->vdec_pic;
  ps3_tel.t_vdec_drop     += sn->vdec_drop;
  ps3_tel.t_audio_frames  += sn->audio_frames;
  ps3_tel.t_audio_underrun+= sn->audio_underrun;
  ps3_tel.t_lavc_packets  += sn->lavc_packets;
  ps3_tel.t_lavc_frames   += sn->lavc_frames;
  ps3_tel.t_lavc_errors   += sn->lavc_errors;
  ps3_tel.t_lavc_eof      += sn->lavc_eof;
  ps3_tel.t_spu_reported_us += sn->spu_reported_us;
  ps3_tel.t_glw_frames    += sn->glw_frames;

  /* Reset per-second buckets */
  stat_reset(&ps3_tel.s_draw);
  stat_reset(&ps3_tel.s_flip);
  stat_reset(&ps3_tel.s_wait);
  stat_reset(&ps3_tel.s_frame);
  stat_reset(&ps3_tel.s_vdec_submit);
  stat_reset(&ps3_tel.s_vdec_wait);
  stat_reset(&ps3_tel.s_pic_lat);
  stat_reset(&ps3_tel.s_audio);
  stat_reset(&ps3_tel.s_lavc_send);
  stat_reset(&ps3_tel.s_lavc_recv);
  stat_reset(&ps3_tel.s_lavc_drain);

  ps3_tel.s_vdec_au = ps3_tel.s_vdec_skip = ps3_tel.s_vdec_pic = 0;
  ps3_tel.s_vdec_drop = 0;
  ps3_tel.s_audio_frames = ps3_tel.s_audio_underrun = 0;
  ps3_tel.s_lavc_packets = ps3_tel.s_lavc_frames = 0;
  ps3_tel.s_lavc_errors = ps3_tel.s_lavc_eof = 0;
  ps3_tel.s_spu_reported_us = 0;
  ps3_tel.s_glw_frames = 0;
}

/* ------------------------------------------------------------------ */
/* Report writers                                                     */
/* ------------------------------------------------------------------ */

static void
tel_write_header_locked(void)
{
  char when[64];
  time_t t = time(NULL);
  char *cs = ctime(&t);
  char *nl;

  snprintf(when, sizeof(when), "%s", cs ? cs : "?");
  nl = strchr(when, '\n');
  if(nl)
    *nl = 0;

  tel_printf("# Movian Next - per-video telemetry (experimental)\n");
  tel_printf("# generated : %s\n", when);
  tel_printf("# url       : %s\n", ps3_tel.url);
  tel_printf("# container : %s\n",
             ps3_tel.container[0] ? ps3_tel.container : "unknown");
  tel_printf("# codec     : %s  %dx%d @ %.3f fps\n",
             ps3_tel.codec[0] ? ps3_tel.codec : "unknown",
             ps3_tel.width, ps3_tel.height, ps3_tel.fps);
  tel_printf("# decode    : %s\n", ps3_tel.hw_accel
             ? "cellVdec (SPE hardware)" : "libav (PPU software)");
  if(ps3_tel.hw_accel)
    tel_printf("# spus      : %d (1080p60=%d)\n", ps3_tel.vdec_spus,
               ps3_tel.vdec_1080p60);
  if(ps3_tel.audio_channels > 0)
    tel_printf("# audio     : %d ch @ %d Hz (speaker=%s)\n",
               ps3_tel.audio_channels, ps3_tel.audio_rate,
               tel_speaker_name(ps3_tel.audio_mode));
  else
    tel_printf("# audio     : configured after start (see AUDIO events)\n");
  tel_printf("# units     : all *_us are wall-clock microseconds (mftb) of the"
             " named stage\n");
  tel_printf("# accuracy  : PPU/SPE utilization is NOT measured on PS3 (no valid"
             " user-space counter)\n");
  tel_printf("#             stage times may overlap across threads; do not sum"
             " them into a CPU total\n");
  tel_printf("#             audone_wait_us = submit -> AUDONE latency (queue +"
             " scheduling + decode), NOT SPE busy\n");
  tel_printf("#             spu_reported_us = kernel-reported cycles / 3.2GHz;"
             " raw data, not utilization\n");
  tel_printf("# buffering : report is held in RAM and flushed once at session"
             " end (no file I/O in the 1 Hz sampler)\n");
  tel_printf("# columns   : [time] CAT message | ### SEC per-second |"
             " ## ROLLING aggregates\n");

  tel_printf("\n## PIPELINE\n");
  tel_printf("demux    : FFmpeg libavformat on Cell PPE\n");
  tel_printf("video    : %s\n", ps3_tel.hw_accel
             ? "cellVdec SPU microkernel -> YUV420 in RSX GDDR3"
             : "libavcodec software decode on Cell PPE -> RSX GDDR3");
  tel_printf("present  : RSX YUV->RGB fragment shader, double buffered VSYNC\n");
  tel_printf("audio    : libavcodec + libswresample + AltiVec mix, 48kHz FLT\n");
  tel_printf("subtitle : libass/overlay on PPE (when present)\n");

  tel_printf("\n## EVENTS\n");
}

static void
tel_write_second(const tel_snap_t *sn, uint32_t rel_ms)
{
  char ts[24];
  char b[256];
  double fps = sn->dt_us ? (sn->glw_frames * 1000000.0 / (double)sn->dt_us)
                         : 0.0;
  int get_delta = ps3_tel.fifo_get - ps3_tel.fifo_get_prev;
  int stall_marked = (ps3_tel.stall_mark_until_ms > rel_ms);

  tel_rel(rel_ms, ts, sizeof(ts));

  tel_printf("\n### SEC %u %s dt=%" PRId64 "us frames=%u fps=%.2f%s\n",
             ps3_tel.sec, ts, sn->dt_us, sn->glw_frames, fps,
             stall_marked ? " [STALL-MARK]" : "");

  stat_fmt(b, sizeof(b), "frame_us", &sn->frame);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "draw_us", &sn->draw);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "flip_us", &sn->flip);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "vsync_wait_us", &sn->wait);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "vdec_submit_us", &sn->vdec_submit);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "audone_wait_us", &sn->vdec_wait);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "pic_latency_us", &sn->pic_lat);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "audio_decode_us", &sn->audio);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "lavc_send_us", &sn->lavc_send);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "lavc_recv_us", &sn->lavc_recv);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "lavc_drain_us", &sn->lavc_drain);
  tel_printf("  %s\n", b);

  tel_printf("  lavc packets=%" PRIu64 " frames=%" PRIu64 " errors=%" PRIu64
             " eof=%" PRIu64 "\n",
             sn->lavc_packets, sn->lavc_frames, sn->lavc_errors, sn->lavc_eof);
  tel_printf("  utilization: not measured (PS3 has no valid user-space PPU/SPE"
             " counter)\n");
  tel_printf("  vdec au=%" PRIu64 " skip=%" PRIu64 " pics=%" PRIu64
             " drops=%" PRIu64 " queue=%d\n",
             sn->vdec_au, sn->vdec_skip, sn->vdec_pic, sn->vdec_drop,
             ps3_tel.pic_queue);
  tel_printf("  audio frames=%" PRIu64 " underruns=%" PRIu64 "\n",
             sn->audio_frames, sn->audio_underrun);
  tel_printf("  state vram=%d/%d KB frag=%d threads=%d sysmem=%d/%d KB"
             " fifo get=0x%x put=0x%x (+%d) avdiff=%d\n",
             ps3_tel.vram_avail_kb, ps3_tel.vram_total_kb, ps3_tel.vram_frag,
             ps3_tel.threads, ps3_tel.sys_avail_kb, ps3_tel.sys_total_kb,
             ps3_tel.fifo_get, ps3_tel.fifo_put, get_delta,
             ps3_tel.avdiff_code);
}

static void
tel_write_rolling(uint32_t rel_ms)
{
  char ts[24];
  char b[256];

  tel_rel(rel_ms, ts, sizeof(ts));
  tel_printf("\n## ROLLING %s (session totals)\n", ts);

  stat_fmt(b, sizeof(b), "frame_us", &ps3_tel.t_frame);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "draw_us", &ps3_tel.t_draw);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "flip_us", &ps3_tel.t_flip);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "vsync_wait_us", &ps3_tel.t_wait);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "vdec_submit_us", &ps3_tel.t_vdec_submit);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "audone_wait_us", &ps3_tel.t_vdec_wait);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "pic_latency_us", &ps3_tel.t_pic_lat);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "lavc_send_us", &ps3_tel.t_lavc_send);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "lavc_recv_us", &ps3_tel.t_lavc_recv);
  tel_printf("  %s\n", b);
  stat_fmt(b, sizeof(b), "lavc_drain_us", &ps3_tel.t_lavc_drain);
  tel_printf("  %s\n", b);
  tel_printf("  lavc packets=%" PRIu64 " frames=%" PRIu64 " errors=%" PRIu64
             " eof=%" PRIu64 "\n",
             ps3_tel.t_lavc_packets, ps3_tel.t_lavc_frames,
             ps3_tel.t_lavc_errors, ps3_tel.t_lavc_eof);
}

static void
tel_write_summary_locked(int64_t dur_us)
{
  /* dur_us comes from the same timestamp used by the TRACE line, so the
   * file and movian-0.log cannot disagree after a slow flush. */
  double dur = dur_us / 1000000.0;
  char b[256];

  tel_printf("\n## SUMMARY\n");
  tel_printf("duration: %.3f s\n", dur);
  if(dur > 0)
    tel_printf("frames: %" PRIu64 " (%.2f fps)\n", ps3_tel.t_glw_frames,
               ps3_tel.t_glw_frames / dur);

  stat_fmt(b, sizeof(b), "frame_us", &ps3_tel.t_frame);
  tel_printf("%s\n", b);
  stat_fmt(b, sizeof(b), "draw_us", &ps3_tel.t_draw);
  tel_printf("%s\n", b);
  stat_fmt(b, sizeof(b), "flip_us", &ps3_tel.t_flip);
  tel_printf("%s\n", b);
  stat_fmt(b, sizeof(b), "vsync_wait_us", &ps3_tel.t_wait);
  tel_printf("%s\n", b);
  stat_fmt(b, sizeof(b), "vdec_submit_us", &ps3_tel.t_vdec_submit);
  tel_printf("%s\n", b);
  stat_fmt(b, sizeof(b), "audone_wait_us", &ps3_tel.t_vdec_wait);
  tel_printf("%s\n", b);
  stat_fmt(b, sizeof(b), "pic_latency_us", &ps3_tel.t_pic_lat);
  tel_printf("%s\n", b);
  stat_fmt(b, sizeof(b), "audio_decode_us", &ps3_tel.t_audio);
  tel_printf("%s\n", b);
  stat_fmt(b, sizeof(b), "lavc_send_us", &ps3_tel.t_lavc_send);
  tel_printf("%s\n", b);
  stat_fmt(b, sizeof(b), "lavc_recv_us", &ps3_tel.t_lavc_recv);
  tel_printf("%s\n", b);
  stat_fmt(b, sizeof(b), "lavc_drain_us", &ps3_tel.t_lavc_drain);
  tel_printf("%s\n", b);

  tel_printf("lavc packets=%" PRIu64 " frames=%" PRIu64 " errors=%" PRIu64
             " eof=%" PRIu64 "\n",
             ps3_tel.t_lavc_packets, ps3_tel.t_lavc_frames,
             ps3_tel.t_lavc_errors, ps3_tel.t_lavc_eof);
  tel_printf("utilization: not measured (PS3 has no valid user-space PPU/SPE"
             " counter)\n");

  tel_printf("vdec_au=%" PRIu64 " skipped=%" PRIu64 " pictures=%" PRIu64
             " drops=%" PRIu64 "\n",
             ps3_tel.t_vdec_au, ps3_tel.t_vdec_skip, ps3_tel.t_vdec_pic,
             ps3_tel.t_vdec_drop);
  tel_printf("audio_frames=%" PRIu64 " underruns=%" PRIu64 "\n",
             ps3_tel.t_audio_frames, ps3_tel.t_audio_underrun);
  tel_printf("spu_reported_us=%" PRIu64 " (cycles/3.2GHz; not utilization)\n",
             ps3_tel.t_spu_reported_us);
  tel_printf("events_dropped=%d\n", atomic_get(&tel_ev_dropped));
  tel_printf("log: %s%s\n", ps3_tel.path,
             ps3_tel.truncated ? " (truncated)" : "");
}

/* ------------------------------------------------------------------ */
/* Initialisation                                                     */
/* ------------------------------------------------------------------ */

void
ps3_telemetry_init(void)
{
  tel_lock_init();
  callout_arm(&tel_callout, ps3_telemetry_tick, NULL, 1);
}

static void
tel_reset_locked(void)
{
  stat_reset(&ps3_tel.s_draw);
  stat_reset(&ps3_tel.s_flip);
  stat_reset(&ps3_tel.s_wait);
  stat_reset(&ps3_tel.s_frame);
  stat_reset(&ps3_tel.s_vdec_submit);
  stat_reset(&ps3_tel.s_vdec_wait);
  stat_reset(&ps3_tel.s_pic_lat);
  stat_reset(&ps3_tel.s_audio);
  stat_reset(&ps3_tel.s_lavc_send);
  stat_reset(&ps3_tel.s_lavc_recv);
  stat_reset(&ps3_tel.s_lavc_drain);
  stat_reset(&ps3_tel.t_draw);
  stat_reset(&ps3_tel.t_flip);
  stat_reset(&ps3_tel.t_wait);
  stat_reset(&ps3_tel.t_frame);
  stat_reset(&ps3_tel.t_vdec_submit);
  stat_reset(&ps3_tel.t_vdec_wait);
  stat_reset(&ps3_tel.t_pic_lat);
  stat_reset(&ps3_tel.t_audio);
  stat_reset(&ps3_tel.t_lavc_send);
  stat_reset(&ps3_tel.t_lavc_recv);
  stat_reset(&ps3_tel.t_lavc_drain);

  ps3_tel.s_vdec_au = ps3_tel.s_vdec_skip = ps3_tel.s_vdec_pic = 0;
  ps3_tel.s_vdec_drop = 0;
  ps3_tel.s_audio_frames = ps3_tel.s_audio_underrun = 0;
  ps3_tel.s_lavc_packets = ps3_tel.s_lavc_frames = 0;
  ps3_tel.s_lavc_errors = ps3_tel.s_lavc_eof = 0;
  ps3_tel.s_spu_reported_us = 0;
  ps3_tel.s_glw_frames = 0;

  ps3_tel.t_vdec_au = ps3_tel.t_vdec_skip = ps3_tel.t_vdec_pic = 0;
  ps3_tel.t_vdec_drop = 0;
  ps3_tel.t_audio_frames = ps3_tel.t_audio_underrun = 0;
  ps3_tel.t_lavc_packets = ps3_tel.t_lavc_frames = 0;
  ps3_tel.t_lavc_errors = ps3_tel.t_lavc_eof = 0;
  ps3_tel.t_spu_reported_us = 0;
  ps3_tel.t_glw_frames = 0;
}

/* ------------------------------------------------------------------ */
/* Public lifecycle                                                   */
/* ------------------------------------------------------------------ */

int
ps3_telemetry_active(void)
{
  return gconf.ps3_video_telemetry && atomic_get(&tel_active);
}

void
ps3_telemetry_begin(const char *url, struct media_pipe *mp,
                    const char *container, const char *codec,
                    int width, int height, double fps, int hw_accel)
{
  (void)mp;

  if(!gconf.ps3_video_telemetry)
    return;

  tel_lock_init();

  hts_mutex_lock(&tel_io_mutex);

  if(atomic_get(&tel_active)) {
    /* A previous session was never ended: flush and close it cleanly.
     * Producers see the flag before they touch the ring or the stats. */
    tel_close_locked();
    atomic_set(&tel_active, 0);
  } else {
    /* Discard any buffer left over from an aborted session. */
    tel_reset_buffer();
  }

  /* Reset the ring while holding its leaf lock, so no producer can write an
   * event into a half-reset session. */
  hts_mutex_lock(&tel_ev_mutex);
  atomic_set(&tel_ev_write, 0);
  atomic_set(&tel_ev_read, 0);
  atomic_set(&tel_ev_dropped, 0);
  hts_mutex_unlock(&tel_ev_mutex);

  hts_mutex_lock(&tel_mutex);
  tel_reset_locked();

  snprintf(ps3_tel.url, sizeof(ps3_tel.url), "%s", url ? url : "");
  snprintf(ps3_tel.container, sizeof(ps3_tel.container), "%s",
           container ? container : "");
  snprintf(ps3_tel.codec, sizeof(ps3_tel.codec), "%s", codec ? codec : "");
  ps3_tel.width = width;
  ps3_tel.height = height;
  ps3_tel.fps = fps;
  ps3_tel.hw_accel = hw_accel;
  ps3_tel.vdec_spus = tel_vdec_info.valid ? tel_vdec_info.spus : 0;
  ps3_tel.vdec_1080p60 = tel_vdec_info.valid ? tel_vdec_info.is_1080p60 : 0;
  ps3_tel.audio_channels = tel_audio_ch;
  ps3_tel.audio_rate = tel_audio_rate;
  ps3_tel.audio_mode = tel_audio_mode;

  ps3_tel.vram_total_kb = ps3_tel.vram_avail_kb = 0;
  ps3_tel.vram_frag = 0;
  ps3_tel.threads = 0;
  ps3_tel.sys_total_kb = ps3_tel.sys_avail_kb = 0;
  ps3_tel.fifo_get = ps3_tel.fifo_put = ps3_tel.fifo_get_prev = 0;
  ps3_tel.pic_queue = 0;
  ps3_tel.avdiff_code = -1;
  ps3_tel.avdiff_us = 0;
  ps3_tel.path[0] = 0;
  ps3_tel.fh = NULL;
  ps3_tel.truncated = 0;

  ps3_tel.t_start = arch_get_ts();
  ps3_tel.last_sec_us = ps3_tel.t_start;
  ps3_tel.last_frame_us = ps3_tel.t_start;
  ps3_tel.sec = 0;
  ps3_tel.stall_mark_until_ms = 0;

  hts_mutex_unlock(&tel_mutex);

  tel_sample_state();

  if(tel_open_file(url) != 0) {
    hts_mutex_unlock(&tel_io_mutex);
    TRACE(TRACE_ERROR, "TELEM", "Unable to create telemetry log for %s", url);
    return;
  }

  tel_write_header_locked();
  atomic_set(&tel_active, 1);
  hts_mutex_unlock(&tel_io_mutex);

  ps3_telemetry_event(PS3_TELEM_CAT_SESSION,
                      "session start codec=%s %dx%d@%.3ffps hw=%d spus=%d",
                      ps3_tel.codec, width, height, fps, hw_accel,
                      ps3_tel.vdec_spus);

  TRACE(TRACE_INFO, "TELEM",
        "session start %s | %s %dx%d %.3ffps hw=%d -> %s",
        url, ps3_tel.codec, width, height, fps, hw_accel, ps3_tel.path);
}

void
ps3_telemetry_end(void)
{
  tel_snap_t sn;
  int64_t now;
  uint32_t dt, rel_ms;
  uint64_t frames;
  double dur;

  if(!atomic_get(&tel_active))
    return;

  tel_lock_init();

  now = arch_get_ts();
  dt = (uint32_t)(now - ps3_tel.last_sec_us);
  if(dt == 0)
    dt = 1;
  rel_ms = (uint32_t)((now - ps3_tel.t_start) / 1000);

  hts_mutex_lock(&tel_mutex);
  /* Clear the flag while holding tel_mutex: producers re-check it here before
   * adding to the buckets we are about to snapshot. */
  atomic_set(&tel_active, 0);
  tel_capture_locked(dt, &sn);
  hts_mutex_unlock(&tel_mutex);

  hts_mutex_lock(&tel_io_mutex);
  tel_drain_events_final();
  tel_write_second(&sn, rel_ms);
  tel_write_summary_locked(now - ps3_tel.t_start);
  tel_close_locked();
  hts_mutex_unlock(&tel_io_mutex);

  frames = ps3_tel.t_glw_frames;
  dur = (now - ps3_tel.t_start) / 1000000.0;

  TRACE(TRACE_INFO, "TELEM",
        "session end %.1fs frames=%" PRIu64 " (%.1ffps)"
        " lavc pkts=%" PRIu64 " frames=%" PRIu64 " err=%" PRIu64
        " events_dropped=%d log=%s",
        dur, frames, dur > 0 ? frames / dur : 0.0,
        ps3_tel.t_lavc_packets, ps3_tel.t_lavc_frames, ps3_tel.t_lavc_errors,
        atomic_get(&tel_ev_dropped), ps3_tel.path);
}

/* ------------------------------------------------------------------ */
/* Sampler (1 Hz callout)                                             */
/* ------------------------------------------------------------------ */

static void
ps3_telemetry_tick(callout_t *co, void *aux)
{
  tel_snap_t sn;
  int64_t now;
  uint32_t dt, rel_ms;
  char b1[256];
  double fps;

  callout_arm(&tel_callout, ps3_telemetry_tick, NULL, 1);

  if(!atomic_get(&tel_active) || !gconf.ps3_video_telemetry)
    return;

  now = arch_get_ts();
  dt = (uint32_t)(now - ps3_tel.last_sec_us);
  if(dt == 0)
    dt = 1;
  ps3_tel.last_sec_us = now;
  rel_ms = (uint32_t)((now - ps3_tel.t_start) / 1000);

  tel_sample_state();

  hts_mutex_lock(&tel_mutex);
  ps3_tel.sec++;
  tel_capture_locked(dt, &sn);
  hts_mutex_unlock(&tel_mutex);

  hts_mutex_lock(&tel_io_mutex);
  if(ps3_tel.fh != NULL) {
    tel_drain_events();
    tel_write_second(&sn, rel_ms);
    if((ps3_tel.sec % 10) == 0)
      tel_write_rolling(rel_ms);
  }
  hts_mutex_unlock(&tel_io_mutex);

  /* Stall heuristics: these only mark the report, they do not raise the
   * sampling rate (there is no second, faster sampler in this build). */
  if(sn.wait.max > 100000)
    tel_stall("vsync wait max > 100 ms");
  if(sn.vdec_wait.max > 150000)
    tel_stall("cellVdec AUDONE max > 150 ms");
  if(sn.frame.max > 250000)
    tel_stall("frame period max > 250 ms");
  if(sn.glw_frames && ps3_tel.fifo_get == ps3_tel.fifo_get_prev)
    tel_stall("RSX FIFO GET not advancing");

  /* One-line mirror into movian-0.log */
  fps = sn.dt_us ? (sn.glw_frames * 1000000.0 / (double)sn.dt_us) : 0.0;

  stat_fmt(b1, sizeof(b1), "frame", &sn.frame);

  TRACE(TRACE_INFO, "TELEM",
        "sec=%u fps=%.1f %s draw=%uus wait=%uus"
        " lavc pkts=%" PRIu64 " frames=%" PRIu64 " err=%" PRIu64
        " vdec au=%" PRIu64 " skip=%" PRIu64 " audone=%uus q=%d"
        " vram=%d/%dKB fifo=%x/%x mem=%d/%dKB",
        ps3_tel.sec, fps, b1,
        (unsigned)(sn.draw.n ? sn.draw.sum / sn.draw.n : 0),
        (unsigned)(sn.wait.n ? sn.wait.sum / sn.wait.n : 0),
        sn.lavc_packets, sn.lavc_frames, sn.lavc_errors,
        sn.vdec_au, sn.vdec_skip,
        (unsigned)(sn.vdec_wait.n ? sn.vdec_wait.sum / sn.vdec_wait.n : 0),
        ps3_tel.pic_queue,
        ps3_tel.vram_avail_kb, ps3_tel.vram_total_kb,
        ps3_tel.fifo_get, ps3_tel.fifo_put,
        ps3_tel.sys_avail_kb, ps3_tel.sys_total_kb);
}

/* ------------------------------------------------------------------ */
/* Public instrumentation                                             */
/* ------------------------------------------------------------------ */

void
ps3_telemetry_vdec_reset(void)
{
  tel_lock_init();
  hts_mutex_lock(&tel_mutex);
  tel_vdec_info.valid = 0;
  tel_vdec_info.spus = 0;
  tel_vdec_info.is_1080p60 = 0;
  hts_mutex_unlock(&tel_mutex);
}

int
ps3_telemetry_vdec_is_hw(void)
{
  int r;

  tel_lock_init();
  hts_mutex_lock(&tel_mutex);
  r = tel_vdec_info.valid;
  hts_mutex_unlock(&tel_mutex);
  return r;
}

void
ps3_telemetry_vdec_open(int codec_id, int spu_threads, int is_1080p60)
{
  tel_lock_init();
  hts_mutex_lock(&tel_mutex);
  tel_vdec_info.valid = 1;
  tel_vdec_info.spus = spu_threads;
  tel_vdec_info.is_1080p60 = is_1080p60;
  hts_mutex_unlock(&tel_mutex);

  ps3_telemetry_event(PS3_TELEM_CAT_VDEC,
                      "vdec open codec=%s spus=%d 1080p60=%d",
                      tel_codec_name(codec_id), spu_threads, is_1080p60);
}

void
ps3_telemetry_audio_config(int channels, int rate, int speaker_mode)
{
  tel_lock_init();
  hts_mutex_lock(&tel_mutex);
  tel_audio_ch = channels;
  tel_audio_rate = rate;
  tel_audio_mode = speaker_mode;
  hts_mutex_unlock(&tel_mutex);

  ps3_telemetry_event(PS3_TELEM_CAT_AUDIO,
                      "audio config channels=%d rate=%d speaker=%s",
                      channels, rate, tel_speaker_name(speaker_mode));
}

void
ps3_telemetry_glw_frame(uint32_t draw_us, uint32_t flip_us, uint32_t wait_us)
{
  int64_t now;
  uint32_t period, rel_ms;

  if(!ps3_telemetry_active())
    return;

  tel_lock_init();
  now = arch_get_ts();
  period = (uint32_t)(now - ps3_tel.last_frame_us);
  ps3_tel.last_frame_us = now;
  if(period == 0 || period > 5000000)
    period = draw_us + flip_us + wait_us;
  rel_ms = (uint32_t)((now - ps3_tel.t_start) / 1000);

  hts_mutex_lock(&tel_mutex);
  if(!atomic_get(&tel_active)) {
    hts_mutex_unlock(&tel_mutex);
    return;
  }
  stat_add(&ps3_tel.s_draw, draw_us, rel_ms);
  stat_add(&ps3_tel.s_flip, flip_us, rel_ms);
  stat_add(&ps3_tel.s_wait, wait_us, rel_ms);
  stat_add(&ps3_tel.s_frame, period, rel_ms);
  ps3_tel.s_glw_frames++;
  hts_mutex_unlock(&tel_mutex);

  if(wait_us > 100000)
    tel_stall("flip wait > 100 ms");
}

void
ps3_telemetry_vdec_au(uint32_t bytes, int skipped, uint32_t submit_us,
                      uint32_t audone_wait_us)
{
  uint32_t rel_ms;

  if(!ps3_telemetry_active())
    return;

  tel_lock_init();
  rel_ms = (uint32_t)((arch_get_ts() - ps3_tel.t_start) / 1000);

  hts_mutex_lock(&tel_mutex);
  if(!atomic_get(&tel_active)) {
    hts_mutex_unlock(&tel_mutex);
    return;
  }
  stat_add(&ps3_tel.s_vdec_submit, submit_us, rel_ms);
  if(audone_wait_us)
    stat_add(&ps3_tel.s_vdec_wait, audone_wait_us, rel_ms);
  ps3_tel.s_vdec_au++;
  if(skipped)
    ps3_tel.s_vdec_skip++;
  hts_mutex_unlock(&tel_mutex);

  ps3_telemetry_event(PS3_TELEM_CAT_VDEC,
                      "au bytes=%u skip=%d submit=%uus audone_wait=%uus",
                      bytes, skipped, submit_us, audone_wait_us);

  if(audone_wait_us > 150000)
    tel_stall("cellVdec AUDONE > 150 ms");
}

void
ps3_telemetry_vdec_pic(uint32_t latency_us, int queue_len)
{
  uint32_t rel_ms;

  if(!ps3_telemetry_active())
    return;

  tel_lock_init();
  rel_ms = (uint32_t)((arch_get_ts() - ps3_tel.t_start) / 1000);

  hts_mutex_lock(&tel_mutex);
  if(!atomic_get(&tel_active)) {
    hts_mutex_unlock(&tel_mutex);
    return;
  }
  stat_add(&ps3_tel.s_pic_lat, latency_us, rel_ms);
  ps3_tel.s_vdec_pic++;
  ps3_tel.pic_queue = queue_len;
  hts_mutex_unlock(&tel_mutex);

  ps3_telemetry_event(PS3_TELEM_CAT_VDEC,
                      "picture latency=%uus queue=%d", latency_us, queue_len);
}

void
ps3_telemetry_audio_decode(uint32_t us, uint32_t bytes)
{
  uint32_t rel_ms;

  if(!ps3_telemetry_active())
    return;

  tel_lock_init();
  rel_ms = (uint32_t)((arch_get_ts() - ps3_tel.t_start) / 1000);

  hts_mutex_lock(&tel_mutex);
  if(!atomic_get(&tel_active)) {
    hts_mutex_unlock(&tel_mutex);
    return;
  }
  stat_add(&ps3_tel.s_audio, us, rel_ms);
  ps3_tel.s_audio_frames++;
  hts_mutex_unlock(&tel_mutex);

  if(us > 50000)
    ps3_telemetry_event(PS3_TELEM_CAT_AUDIO,
                        "slow audio decode %uus bytes=%u", us, bytes);
}

void
ps3_telemetry_audio_underrun(void)
{
  if(!ps3_telemetry_active())
    return;

  tel_lock_init();
  hts_mutex_lock(&tel_mutex);
  if(!atomic_get(&tel_active)) {
    hts_mutex_unlock(&tel_mutex);
    return;
  }
  ps3_tel.s_audio_underrun++;
  hts_mutex_unlock(&tel_mutex);

  ps3_telemetry_event(PS3_TELEM_CAT_AUDIO, "audio underrun");
}

void
ps3_telemetry_avdiff(int code, int64_t diff_us)
{
  static const char *names[] = {
    "locked", "hold", "drop", "incorrect epoch", "no lock"
  };

  const char *changed = NULL;

  if(!ps3_telemetry_active())
    return;

  tel_lock_init();
  hts_mutex_lock(&tel_mutex);
  if(!atomic_get(&tel_active)) {
    hts_mutex_unlock(&tel_mutex);
    return;
  }
  if(code != ps3_tel.avdiff_code) {
    changed = (code >= 0 && code < 5) ? names[code] : "?";
    ps3_tel.avdiff_code = code;
  }
  ps3_tel.avdiff_us = diff_us;
  hts_mutex_unlock(&tel_mutex);

  if(changed != NULL)
    ps3_telemetry_event(PS3_TELEM_CAT_SYNC,
                        "avdiff code=%d (%s) diff=%" PRId64 "us",
                        code, changed, diff_us);
}

void
ps3_telemetry_frame_drop(int reason)
{
  static const char *names[] = {
    "avdiff", "audiolag", "deliver", "decimate", "flush", "other"
  };
  const char *n = (reason >= 0 && reason < 6) ? names[reason] : "other";

  if(!ps3_telemetry_active())
    return;

  tel_lock_init();
  hts_mutex_lock(&tel_mutex);
  if(!atomic_get(&tel_active)) {
    hts_mutex_unlock(&tel_mutex);
    return;
  }
  ps3_tel.s_vdec_drop++;
  hts_mutex_unlock(&tel_mutex);

  ps3_telemetry_event(PS3_TELEM_CAT_SYNC, "frame drop reason=%s", n);
}

void
ps3_telemetry_spu_report(int group_id, const char *name, int n_spus,
                         uint64_t busy_cycles, uint64_t frames)
{
  /* busy_cycles is defined as the sum of active cycles over all n_spus
   * workers since the previous report. Divide by the SPU clock to get
   * microseconds; no utilization percentage is derived from it. */
  uint64_t us = busy_cycles / 3200; /* SPU runs at 3.2 GHz */

  if(!ps3_telemetry_active())
    return;

  tel_lock_init();
  hts_mutex_lock(&tel_mutex);
  if(!atomic_get(&tel_active)) {
    hts_mutex_unlock(&tel_mutex);
    return;
  }
  ps3_tel.s_spu_reported_us += us;
  hts_mutex_unlock(&tel_mutex);

  ps3_telemetry_event(PS3_TELEM_CAT_MISC,
                      "spu group=%d name=%s spus=%d busy=%" PRIu64
                      "cycles (%" PRIu64 "us) frames=%" PRIu64,
                      group_id, name ? name : "?", n_spus, busy_cycles, us,
                      frames);
}

void
ps3_telemetry_lavc(uint32_t send_us, uint32_t recv_us, uint32_t drain_us,
                   uint32_t packets, uint32_t frames, uint32_t errors,
                   int eof)
{
  uint32_t rel_ms;

  if(!ps3_telemetry_active())
    return;

  tel_lock_init();
  rel_ms = (uint32_t)((arch_get_ts() - ps3_tel.t_start) / 1000);

  hts_mutex_lock(&tel_mutex);
  if(!atomic_get(&tel_active)) {
    hts_mutex_unlock(&tel_mutex);
    return;
  }
  if(send_us)
    stat_add(&ps3_tel.s_lavc_send, send_us, rel_ms);
  if(recv_us)
    stat_add(&ps3_tel.s_lavc_recv, recv_us, rel_ms);
  if(drain_us)
    stat_add(&ps3_tel.s_lavc_drain, drain_us, rel_ms);
  ps3_tel.s_lavc_packets += packets;
  ps3_tel.s_lavc_frames  += frames;
  ps3_tel.s_lavc_errors  += errors;
  if(eof)
    ps3_tel.s_lavc_eof++;
  hts_mutex_unlock(&tel_mutex);

  /* One event per drain, never one per packet or per decoded frame. */
  if(eof)
    ps3_telemetry_event(PS3_TELEM_CAT_DEMUX,
                        "lavc drain frames=%u errors=%u us=%u",
                        frames, errors, drain_us);
}
