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
#pragma once

#include <stdint.h>

struct media_pipe;

/**
 * Per-video telemetry logger.
 *
 * Disabled by default. When enabled from Settings -> Developer, every video
 * playback session writes a human-readable log next to the media file (or into
 * the application cache for non-local URLs) containing:
 *
 *   - a one-line-per-second summary (frame timing, PPU/SPE estimates, state),
 *   - min/avg/max aggregates with timestamps for frame time and CPU load,
 *   - a line-by-line event trace of the demux/decode/present pipeline.
 *
 * PPU load is measured by instrumenting the real busy time of the pipeline
 * stages (UI draw, flip, AU submission, audio decode). The PlayStation 3
 * exposes no user-space CPU%/SPE% counter, so percent values are derived from
 * these timings. SPE load is derived from the serialized cellVdec AUDONE wait
 * and is therefore a *lower bound*; future SPU kernels can report exact busy
 * cycles through ps3_telemetry_spu_report().
 */

typedef enum {
  PS3_TELEM_CAT_SESSION = 0,
  PS3_TELEM_CAT_GLW,
  PS3_TELEM_CAT_VDEC,
  PS3_TELEM_CAT_AUDIO,
  PS3_TELEM_CAT_DEMUX,
  PS3_TELEM_CAT_TEXTURE,
  PS3_TELEM_CAT_SYNC,
  PS3_TELEM_CAT_STALL,
  PS3_TELEM_CAT_MISC,
} ps3_telem_cat_t;

/* Frame-drop reasons shared with the report */
#define PS3_TELEM_DROP_AVDIFF   0
#define PS3_TELEM_DROP_AUDIOLAG 1
#define PS3_TELEM_DROP_DELIVER  2
#define PS3_TELEM_DROP_DECIMATE 3
#define PS3_TELEM_DROP_FLUSH    4
#define PS3_TELEM_DROP_OTHER    5

/**
 * Must be called once during arch initialisation (after the callout thread is
 * running). Arms the 1 Hz sampler.
 */
void ps3_telemetry_init(void);

/**
 * Returns non-zero when a session is recording.
 */
int ps3_telemetry_active(void);

/**
 * Start/stop a recording session. Begin is called from the video backend once
 * a stream has been validated; end is called before teardown.
 */
void ps3_telemetry_begin(const char *url, struct media_pipe *mp,
                         const char *container, const char *codec,
                         int width, int height, double fps, int hw_accel);
void ps3_telemetry_end(void);

/* ---- Pipeline instrumentation ------------------------------------------ */

/* UI frame: draw command emission, flip submission and VSYNC wait (µs). */
void ps3_telemetry_glw_frame(uint32_t draw_us, uint32_t flip_us,
                             uint32_t wait_us);

/* Hardware video decoder state known at codec creation time. */
void ps3_telemetry_vdec_reset(void);
int  ps3_telemetry_vdec_is_hw(void);
void ps3_telemetry_vdec_open(int codec_id, int spu_threads, int is_1080p60);

/* One access unit submitted to cellVdec. submit_us is PPU time inside
 * vdecDecodeAu(); audone_us is the serialized SPU wait (lower bound). */
void ps3_telemetry_vdec_au(uint32_t bytes, int skipped, uint32_t submit_us,
                           uint32_t audone_us);

/* One decoded picture accepted from cellVdec (latency = submit -> picture). */
void ps3_telemetry_vdec_pic(uint32_t latency_us, int queue_len);

/* Audio decoder: one packet decode+resample pass on the PPU. */
void ps3_telemetry_audio_decode(uint32_t us, uint32_t bytes);
void ps3_telemetry_audio_config(int channels, int rate, int speaker_mode);
void ps3_telemetry_audio_underrun(void);

/* A/V sync verdict (AVDIFF_* code) and decoded frame drops. */
void ps3_telemetry_avdiff(int code, int64_t diff_us);
void ps3_telemetry_frame_drop(int reason);

/* Exact busy accounting from a co-operating SPU kernel. */
void ps3_telemetry_spu_report(int group_id, const char *name, int n_spus,
                              uint64_t busy_cycles, uint64_t frames);

/* ---- Event trace ------------------------------------------------------- */

/**
 * Append one line to the event ring. Safe to call from any thread; never
 * blocks the caller (drops the event if the ring or its lock is busy).
 */
void ps3_telemetry_event(ps3_telem_cat_t cat, const char *fmt, ...)
  __attribute__((format(printf, 2, 3)));

#define PS3_TELEM_EVT(cat, ...) do {           \
    if(ps3_telemetry_active())                 \
      ps3_telemetry_event(cat, __VA_ARGS__);   \
  } while(0)
