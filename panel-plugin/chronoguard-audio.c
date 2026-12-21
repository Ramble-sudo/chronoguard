/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 The Xfce development team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 *
 * "Is something actually playing" detection. See chronoguard-audio.h.
 *
 * Implementation notes: a PulseAudio connection runs on a dedicated worker
 * thread and polls sink inputs once a second. "Playing" is not the same as
 * "a stream exists": browsers keep silent playback streams open for muted
 * tabs, autoplaying videos and WebAudio pages, which used to hold the break
 * countdown at "Paused (busy screen)" indefinitely. Instead, every sink that
 * carries an uncorked, unmuted, non-zero-volume stream gets a low-rate
 * peak-detect recording stream on its monitor source, and audio is reported
 * as playing only while a non-silent sample was seen in the last few
 * seconds. Muted streams and streams at zero volume are ignored up front
 * because they cannot be heard even before the signal is measured.
 *
 * The one-second plugin tick just reads an atomic integer.
 */

#include "chronoguard-audio.h"

#ifdef HAVE_LIBPULSE

#include <pulse/pulseaudio.h>
#include <string.h>

#define AUDIO_POLL_INTERVAL_US  (G_USEC_PER_SEC)
#define AUDIO_QUERY_TIMEOUT_MS  1000
#define AUDIO_RECONNECT_US      (3 * G_USEC_PER_SEC)
#define AUDIO_WARN_INTERVAL_US  (60 * G_USEC_PER_SEC)
#define AUDIO_MONITOR_RATE      20
#define AUDIO_LEVEL_THRESHOLD   1e-4   /* -80 dBFS: below this is silence */
#define AUDIO_SIGNAL_HOLD_US    (5 * G_USEC_PER_SEC)

static GThread      *audio_thread = NULL;
static gint          audio_playing = 0;
static volatile gint audio_quit = 0;
static gint          audio_started = 0;

typedef struct AudioState AudioState;

typedef struct
{
  AudioState *state;
  guint32     sink_index;
  gchar      *monitor_name;
  pa_stream  *stream;
  gboolean    failed;
} MonitoredSink;

struct AudioState
{
  pa_mainloop *mainloop;
  pa_context  *context;

  /* sink index -> monitor source name */
  GHashTable  *sink_names;
  /* sink index -> MonitoredSink *, one per sink with an active stream */
  GHashTable  *monitors;
  /* sink indices that carry an uncorked, unmuted, non-zero stream */
  GHashTable  *active_sinks;
  gint         active_streams;

  gint64       last_signal_us;
  gint64       last_warn_us;
  guint64      tick_count;
  gboolean     sink_query_failed;
  gboolean     input_query_failed;
  gboolean     warn_sink_unmonitored;
  gboolean     warn_monitor_failed;
};

/* ------------------------------------------------------------------ */
/* Signal measurement                                                  */
/* ------------------------------------------------------------------ */

/* Return TRUE when the block contains a sample whose magnitude exceeds the
 * silence threshold. The monitor stream asks for float32le, but the server
 * may negotiate another linear format, so the common ones are handled too.
 * PEAK_DETECT streams carry per-interval peak values as ordinary samples,
 * so the same scan works for them. */
static gboolean
audio_block_has_signal (const guint8         *data,
                        size_t                len,
                        const pa_sample_spec *spec)
{
  size_t i;
  gdouble value;

  if (data == NULL || len == 0 || spec == NULL)
    return FALSE;

  switch (spec->format)
    {
    case PA_SAMPLE_FLOAT32LE:
    case PA_SAMPLE_FLOAT32BE:
      for (i = 0; i + 4 <= len; i += 4)
        {
          guint32 raw;
          gfloat sample;

          memcpy (&raw, data + i, sizeof (raw));
          raw = spec->format == PA_SAMPLE_FLOAT32LE
                  ? GUINT32_FROM_LE (raw) : GUINT32_FROM_BE (raw);
          memcpy (&sample, &raw, sizeof (sample));
          value = sample;
          if (value > AUDIO_LEVEL_THRESHOLD || value < -AUDIO_LEVEL_THRESHOLD)
            return TRUE;
        }
      return FALSE;

    case PA_SAMPLE_S16LE:
    case PA_SAMPLE_S16BE:
      for (i = 0; i + 2 <= len; i += 2)
        {
          guint16 raw;
          gint16 sample;

          memcpy (&raw, data + i, sizeof (raw));
          raw = spec->format == PA_SAMPLE_S16LE
                  ? GUINT16_FROM_LE (raw) : GUINT16_FROM_BE (raw);
          memcpy (&sample, &raw, sizeof (sample));
          value = (gdouble) sample / 32768.0;
          if (value > AUDIO_LEVEL_THRESHOLD || value < -AUDIO_LEVEL_THRESHOLD)
            return TRUE;
        }
      return FALSE;

    case PA_SAMPLE_S32LE:
    case PA_SAMPLE_S32BE:
      for (i = 0; i + 4 <= len; i += 4)
        {
          guint32 raw;
          gint32 sample;

          memcpy (&raw, data + i, sizeof (raw));
          raw = spec->format == PA_SAMPLE_S32LE
                  ? GUINT32_FROM_LE (raw) : GUINT32_FROM_BE (raw);
          memcpy (&sample, &raw, sizeof (sample));
          value = (gdouble) sample / 2147483648.0;
          if (value > AUDIO_LEVEL_THRESHOLD || value < -AUDIO_LEVEL_THRESHOLD)
            return TRUE;
        }
      return FALSE;

    case PA_SAMPLE_U8:
      for (i = 0; i < len; i++)
        {
          value = ((gint) data[i] - 128) / 128.0;
          if (value > AUDIO_LEVEL_THRESHOLD || value < -AUDIO_LEVEL_THRESHOLD)
            return TRUE;
        }
      return FALSE;

    default:
      /* Unknown format: stay conservative and report signal, so a server
       * choosing an unexpected format does not silently disable detection. */
      return TRUE;
    }
}

static void
audio_monitor_read_cb (pa_stream *stream,
                       size_t     nbytes,
                       void      *userdata)
{
  MonitoredSink *monitor = userdata;
  const pa_sample_spec *spec;
  const void    *data;
  size_t         len;
  gboolean       signal_seen = FALSE;

  (void) nbytes;

  if (monitor == NULL || monitor->state == NULL)
    return;

  spec = pa_stream_get_sample_spec (stream);

  while (pa_stream_readable_size (stream) > 0)
    {
      if (pa_stream_peek (stream, &data, &len) < 0)
        break;

      if (!signal_seen && data != NULL && len > 0 &&
          audio_block_has_signal (data, len, spec))
        signal_seen = TRUE;

      pa_stream_drop (stream);
    }

  if (signal_seen)
    monitor->state->last_signal_us = g_get_monotonic_time ();
}

static void
audio_monitor_state_cb (pa_stream *stream,
                        void      *userdata)
{
  MonitoredSink    *monitor = userdata;
  pa_stream_state_t state;

  if (monitor == NULL)
    return;

  state = pa_stream_get_state (stream);
  if (state == PA_STREAM_FAILED || state == PA_STREAM_TERMINATED)
    monitor->failed = TRUE;
}

/* ------------------------------------------------------------------ */
/* Playback stream filtering                                           */
/* ------------------------------------------------------------------ */

/* A stream that is paused/corked, muted or at zero volume cannot be heard,
 * so it must not start a monitor or hold the countdown, even though the
 * server still lists it. */
static gboolean
audio_sink_input_is_audible_candidate (const pa_sink_input_info *info)
{
  guint i;

  if (info == NULL || info->corked)
    return FALSE;
  if (info->mute)
    return FALSE;

  if (info->has_volume)
    {
      for (i = 0; i < info->volume.channels; i++)
        {
          if (info->volume.values[i] > 0)
            return TRUE;
        }
      return FALSE;
    }

  return TRUE;
}

/* ------------------------------------------------------------------ */
/* PulseAudio plumbing                                                 */
/* ------------------------------------------------------------------ */

/* Wait up to timeout_ms for the main loop to have something to do, then
 * dispatch whatever is ready. Returns FALSE only when the main loop broke. */
static gboolean
audio_drive_once (AudioState *state,
                  gint        timeout_ms)
{
  if (pa_mainloop_prepare (state->mainloop, timeout_ms) < 0)
    return FALSE;
  if (pa_mainloop_poll (state->mainloop) < 0)
    return FALSE;
  if (pa_mainloop_dispatch (state->mainloop) < 0)
    return FALSE;
  return TRUE;
}

/* One non-blocking pass of the main loop. Operations whose completion
 * callback was just dispatched are only retired by a following iteration, so
 * the wait helpers pump this until the operation leaves RUNNING. */
static gboolean
audio_drive_pending (AudioState *state)
{
  if (pa_mainloop_prepare (state->mainloop, 0) < 0)
    return FALSE;
  if (pa_mainloop_poll (state->mainloop) < 0)
    return FALSE;
  if (pa_mainloop_dispatch (state->mainloop) < 0)
    return FALSE;
  return TRUE;
}

/* Pump the main loop until the operation finishes or the timeout expires.
 * The operation is always unreferenced before returning; unreferencing a
 * still running operation cancels it, so no callback fires afterwards. */
static gboolean
audio_wait_op (AudioState   *state,
               pa_operation *operation,
               gint          timeout_ms)
{
  gint64   deadline;
  gboolean done;

  if (operation == NULL)
    return FALSE;

  deadline = g_get_monotonic_time () + (gint64) timeout_ms * 1000;

  while (pa_operation_get_state (operation) == PA_OPERATION_RUNNING)
    {
      gint64 remaining;

      if (g_atomic_int_get (&audio_quit))
        break;

      remaining = deadline - g_get_monotonic_time ();
      if (remaining <= 0)
        break;

      if (!audio_drive_once (state, (gint) MIN (remaining / 1000, 20)))
        break;
      if (!audio_drive_pending (state))
        break;
    }

  done = pa_operation_get_state (operation) == PA_OPERATION_DONE;
  pa_operation_unref (operation);
  return done;
}

static void
audio_set_playing (gboolean playing)
{
  gint value = playing ? 1 : 0;

  if (g_atomic_int_get (&audio_playing) == value)
    return;

  g_atomic_int_set (&audio_playing, value);
  g_log (G_LOG_DOMAIN, G_LOG_LEVEL_DEBUG,
         "audio: playback %s", playing ? "detected" : "stopped");
}

/* Warn about a degraded monitoring path at most once a minute so a broken
 * sound server cannot fill the session log every second. */
static void
audio_warn_throttled (AudioState  *state,
                      gboolean    *flag,
                      gint64       now,
                      const gchar *message,
                      const gchar *detail)
{
  if (*flag && state->last_warn_us != 0 &&
      now - state->last_warn_us < AUDIO_WARN_INTERVAL_US)
    return;

  *flag = TRUE;
  state->last_warn_us = now;
  {
    gchar *text = detail != NULL
                    ? g_strdup_printf ("ChronoGuard: %s (%s)", message, detail)
                    : g_strdup_printf ("ChronoGuard: %s", message);
    g_warning ("%s", text);
    g_free (text);
  }
}

static void
audio_monitor_free (gpointer data)
{
  MonitoredSink *monitor = data;

  if (monitor == NULL)
    return;

  if (monitor->stream != NULL)
    {
      pa_stream_set_read_callback (monitor->stream, NULL, NULL);
      pa_stream_set_state_callback (monitor->stream, NULL, NULL);
      pa_stream_disconnect (monitor->stream);
      pa_stream_unref (monitor->stream);
    }

  g_free (monitor->monitor_name);
  g_free (monitor);
}

/* Sink indices are small integers and zero is a valid one, while
 * GUINT_TO_POINTER (0) is NULL. Keys are stored biased by one so every sink
 * index, including zero, gets a non-NULL key. */
static inline gpointer
audio_sink_key (guint32 sink_index)
{
  return GUINT_TO_POINTER (sink_index + 1);
}

static inline guint32
audio_sink_key_decode (gpointer key)
{
  return GPOINTER_TO_UINT (key) - 1;
}

static gboolean
audio_ensure_monitor (AudioState  *state,
                      guint32      sink_index,
                      const gchar *monitor_name)
{
  MonitoredSink    *monitor;
  pa_sample_spec    spec;
  pa_stream_flags_t flags;
  pa_buffer_attr    attr;
  gpointer          key = audio_sink_key (sink_index);

  monitor = g_hash_table_lookup (state->monitors, key);
  if (monitor != NULL)
    {
      if (monitor->failed)
        return FALSE;
      if (g_strcmp0 (monitor->monitor_name, monitor_name) == 0)
        return TRUE;
      /* Same index, different source: the sink was recreated, replace it. */
      g_hash_table_remove (state->monitors, key);
    }

  monitor = g_new0 (MonitoredSink, 1);
  monitor->state = state;
  monitor->sink_index = sink_index;
  monitor->monitor_name = g_strdup (monitor_name);

  spec.format = PA_SAMPLE_FLOAT32LE;
  spec.rate = AUDIO_MONITOR_RATE;
  spec.channels = 1;

  monitor->stream = pa_stream_new (state->context, "ChronoGuard audio monitor",
                                   &spec, NULL);
  if (monitor->stream == NULL)
    {
      g_free (monitor->monitor_name);
      g_free (monitor);
      return FALSE;
    }

  pa_stream_set_read_callback (monitor->stream, audio_monitor_read_cb, monitor);
  pa_stream_set_state_callback (monitor->stream, audio_monitor_state_cb, monitor);

  /* PEAK_DETECT gives the peak of each interval instead of resampled audio,
   * which is exactly what "is anything audible" needs at 20 Hz. DONT_MOVE
   * keeps the monitor pinned when the default source changes, and
   * DONT_INHIBIT_AUTO_SUSPEND lets an otherwise idle sink suspend. */
  flags = PA_STREAM_PEAK_DETECT | PA_STREAM_DONT_MOVE |
          PA_STREAM_ADJUST_LATENCY | PA_STREAM_DONT_INHIBIT_AUTO_SUSPEND;

  /* One float sample per 50 ms: ask for two of them per fragment so the
   * read callback fires promptly instead of coalescing seconds of audio. */
  attr.maxlength = (guint32) -1;
  attr.tlength = (guint32) -1;
  attr.prebuf = (guint32) -1;
  attr.minreq = (guint32) -1;
  attr.fragsize = pa_usec_to_bytes (2 * G_USEC_PER_SEC / AUDIO_MONITOR_RATE,
                                    &spec);

  if (pa_stream_connect_record (monitor->stream, monitor_name, &attr, flags) < 0)
    {
      pa_stream_set_read_callback (monitor->stream, NULL, NULL);
      pa_stream_set_state_callback (monitor->stream, NULL, NULL);
      pa_stream_unref (monitor->stream);
      g_free (monitor->monitor_name);
      g_free (monitor);
      return FALSE;
    }

  g_hash_table_insert (state->monitors, key, monitor);
  return TRUE;
}

static void
audio_sink_info_cb (pa_context         *context,
                    const pa_sink_info *info,
                    int                 eol,
                    void               *userdata)
{
  AudioState *state = userdata;

  (void) context;

  if (eol < 0)
    {
      state->sink_query_failed = TRUE;
      return;
    }

  if (eol > 0 || info == NULL)
    return;

  if (info->monitor_source_name != NULL)
    g_hash_table_insert (state->sink_names,
                         audio_sink_key (info->index),
                         g_strdup (info->monitor_source_name));
}

static void
audio_sink_input_cb (pa_context               *context,
                     const pa_sink_input_info *info,
                     int                       eol,
                     void                     *userdata)
{
  AudioState *state = userdata;

  (void) context;

  if (eol < 0)
    {
      state->input_query_failed = TRUE;
      return;
    }

  if (eol > 0 || info == NULL)
    return;

  if (!audio_sink_input_is_audible_candidate (info))
    return;

  state->active_streams++;
  g_hash_table_add (state->active_sinks, audio_sink_key (info->sink));
}

/* Rebuild sink index -> monitor source name. On failure the previous map is
 * kept: a transient error must not discard a working table. */
static void
audio_refresh_sink_names (AudioState *state)
{
  GHashTable   *fresh;
  GHashTable   *old;
  pa_operation *operation;

  fresh = g_hash_table_new_full (g_direct_hash, g_direct_equal, NULL, g_free);
  old = state->sink_names;
  state->sink_names = fresh;
  state->sink_query_failed = FALSE;

  operation = pa_context_get_sink_info_list (state->context,
                                             audio_sink_info_cb, state);
  if (!audio_wait_op (state, operation, AUDIO_QUERY_TIMEOUT_MS) ||
      state->sink_query_failed)
    {
      state->sink_names = old;
      g_hash_table_destroy (fresh);
    }
  else
    {
      g_hash_table_destroy (old);
    }
}

/* Collect the sinks that carry at least one audible playback stream.
 * Returns FALSE when the query failed. */
static gboolean
audio_refresh_active_sinks (AudioState *state)
{
  GHashTable   *fresh;
  GHashTable   *old;
  pa_operation *operation;
  gboolean      ok;

  fresh = g_hash_table_new (g_direct_hash, g_direct_equal);
  old = state->active_sinks;
  state->active_sinks = fresh;
  state->active_streams = 0;
  state->input_query_failed = FALSE;

  operation = pa_context_get_sink_input_info_list (state->context,
                                                   audio_sink_input_cb,
                                                   state);
  ok = audio_wait_op (state, operation, AUDIO_QUERY_TIMEOUT_MS);
  if (!ok || state->input_query_failed)
    {
      state->active_sinks = old;
      g_hash_table_destroy (fresh);
      return FALSE;
    }

  g_hash_table_destroy (old);
  return TRUE;
}

static void
audio_tick (AudioState *state)
{
  GHashTableIter iter;
  gpointer       key;
  gpointer       value;
  gint64         now;
  gint           unmonitored = 0;
  gboolean       playing;
  pa_context_state_t context_state;

  state->tick_count++;
  now = g_get_monotonic_time ();

  context_state = pa_context_get_state (state->context);
  if (context_state != PA_CONTEXT_READY)
    {
      audio_set_playing (FALSE);
      return;
    }

  if (state->tick_count == 1 || (state->tick_count % 10) == 0)
    audio_refresh_sink_names (state);

  if (!audio_refresh_active_sinks (state))
    {
      audio_set_playing (FALSE);
      return;
    }

  if (state->active_streams == 0)
    {
      g_hash_table_remove_all (state->monitors);
      state->last_signal_us = 0;
      audio_set_playing (FALSE);
      return;
    }

  /* A stream can appear on a sink that did not exist at the last table
   * refresh. Refresh right away when an active sink has no monitor name. */
  {
    gboolean missing_name = FALSE;

    g_hash_table_iter_init (&iter, state->active_sinks);
    while (g_hash_table_iter_next (&iter, &key, &value))
      {
        if (g_hash_table_lookup (state->sink_names, key) == NULL)
          {
            missing_name = TRUE;
            break;
          }
      }

    if (missing_name)
      audio_refresh_sink_names (state);
  }

  /* Make sure every active sink has a working monitor stream. A monitor
   * that failed asynchronously is dropped here and retried next tick. */
  g_hash_table_iter_init (&iter, state->monitors);
  while (g_hash_table_iter_next (&iter, &key, &value))
    {
      MonitoredSink *monitor = value;

      if (monitor->failed)
        {
          audio_warn_throttled (state, &state->warn_monitor_failed, now,
                                "audio monitor stream failed; retrying",
                                NULL);
          g_hash_table_iter_remove (&iter);
        }
      else if (!g_hash_table_contains (state->active_sinks, key))
        {
          g_hash_table_iter_remove (&iter);
        }
    }

  g_hash_table_iter_init (&iter, state->active_sinks);
  while (g_hash_table_iter_next (&iter, &key, &value))
    {
      guint32      sink_index = audio_sink_key_decode (key);
      const gchar *monitor_name;

      monitor_name = g_hash_table_lookup (state->sink_names, key);
      if (monitor_name == NULL ||
          !audio_ensure_monitor (state, sink_index, monitor_name))
        {
          unmonitored++;
          continue;
        }

      /* The monitor may have failed between creation and now. */
      {
        MonitoredSink *monitor = g_hash_table_lookup (state->monitors, key);
        if (monitor != NULL && monitor->failed)
          unmonitored++;
      }
    }

  if (unmonitored > 0)
    {
      /* The sound server does not let us measure the signal on some sink.
       * Fall back to the old stream-presence rule for this tick only, so a
       * transient failure does not stop audio detection altogether. */
      audio_warn_throttled (state, &state->warn_sink_unmonitored, now,
                            "audio level monitoring unavailable for an output "
                            "device; using stream state",
                            pa_strerror (pa_context_errno (state->context)));
      audio_set_playing (state->active_streams > 0);
      return;
    }

  if (g_hash_table_size (state->monitors) == 0)
    state->last_signal_us = 0;

  playing = state->last_signal_us != 0 &&
            (now - state->last_signal_us) <= AUDIO_SIGNAL_HOLD_US;

  audio_set_playing (playing);
}

static gboolean
audio_wait_for_ready (AudioState *state,
                      gint        timeout_ms)
{
  gint64 deadline = g_get_monotonic_time () + (gint64) timeout_ms * 1000;

  while (!g_atomic_int_get (&audio_quit))
    {
      pa_context_state_t context_state = pa_context_get_state (state->context);
      gint64             remaining;
      gint               step;

      if (context_state == PA_CONTEXT_READY)
        return TRUE;
      if (!PA_CONTEXT_IS_GOOD (context_state))
        return FALSE;

      remaining = deadline - g_get_monotonic_time ();
      if (remaining <= 0)
        return FALSE;

      step = (gint) MIN (remaining / 1000, 20);
      if (!audio_drive_once (state, step))
        return FALSE;
      if (!audio_drive_pending (state))
        return FALSE;
    }

  return FALSE;
}

static void
audio_sleep_interruptible (gint64 duration_us)
{
  gint64 end = g_get_monotonic_time () + duration_us;

  while (!g_atomic_int_get (&audio_quit))
    {
      gint64 remaining = end - g_get_monotonic_time ();
      if (remaining <= 0)
        break;
      g_usleep ((gulong) MIN (remaining, 100 * 1000));
    }
}

static void
audio_context_drop (AudioState *state)
{
  if (state->monitors != NULL)
    g_hash_table_remove_all (state->monitors);
  if (state->active_sinks != NULL)
    g_hash_table_remove_all (state->active_sinks);
  if (state->sink_names != NULL)
    g_hash_table_remove_all (state->sink_names);

  state->active_streams = 0;
  state->last_signal_us = 0;
  state->tick_count = 0;

  if (state->context != NULL)
    {
      pa_context_set_state_callback (state->context, NULL, NULL);
      pa_context_disconnect (state->context);
      pa_context_unref (state->context);
      state->context = NULL;
    }
}

static gboolean
audio_context_connect (AudioState *state)
{
  audio_context_drop (state);

  state->context = pa_context_new (pa_mainloop_get_api (state->mainloop),
                                   "ChronoGuard");
  if (state->context == NULL)
    return FALSE;

  if (pa_context_connect (state->context, NULL, PA_CONTEXT_NOFLAGS, NULL) < 0)
    return FALSE;

  return audio_wait_for_ready (state, 2000);
}

static gpointer
audio_worker (gpointer data)
{
  AudioState state;
  gint64     next_tick;

  (void) data;

  memset (&state, 0, sizeof (state));
  state.mainloop = pa_mainloop_new ();
  if (state.mainloop == NULL)
    return NULL;

  state.sink_names = g_hash_table_new_full (g_direct_hash, g_direct_equal,
                                            NULL, g_free);
  state.monitors = g_hash_table_new_full (g_direct_hash, g_direct_equal,
                                          NULL, audio_monitor_free);
  state.active_sinks = g_hash_table_new (g_direct_hash, g_direct_equal);

  next_tick = g_get_monotonic_time ();

  while (!g_atomic_int_get (&audio_quit))
    {
      gint64 now;
      gint64 remaining;
      gint   timeout_ms;

      /* Connect, and reconnect after the sound server goes away. */
      if (state.context == NULL ||
          !PA_CONTEXT_IS_GOOD (pa_context_get_state (state.context)))
        {
          if (!audio_context_connect (&state))
            {
              audio_set_playing (FALSE);
              audio_sleep_interruptible (AUDIO_RECONNECT_US);
              continue;
            }
          next_tick = g_get_monotonic_time ();
        }

      now = g_get_monotonic_time ();
      if (now >= next_tick)
        {
          audio_tick (&state);
          next_tick = now + AUDIO_POLL_INTERVAL_US;
        }

      now = g_get_monotonic_time ();
      remaining = next_tick - now;
      if (remaining < 0)
        remaining = 0;
      timeout_ms = (gint) MIN (remaining / 1000, 100);
      if (!audio_drive_once (&state, timeout_ms))
        audio_sleep_interruptible (AUDIO_RECONNECT_US);
    }

  audio_context_drop (&state);
  g_hash_table_destroy (state.monitors);
  g_hash_table_destroy (state.active_sinks);
  g_hash_table_destroy (state.sink_names);
  pa_mainloop_free (state.mainloop);
  return NULL;
}

static void
audio_ensure_started (void)
{
  if (!g_atomic_int_compare_and_exchange (&audio_started, 0, 1))
    return;

  g_atomic_int_set (&audio_quit, 0);
  audio_thread = g_thread_new ("chronoguard-audio", audio_worker, NULL);
}

gboolean
chronoguard_audio_supported (void)
{
  return TRUE;
}

gboolean
chronoguard_audio_is_playing (void)
{
  audio_ensure_started ();
  return g_atomic_int_get (&audio_playing) > 0;
}

void
chronoguard_audio_shutdown (void)
{
  /* Wait for the worker to leave its main loop before returning: the panel
   * unloads (dlclose) the module right after "free-data", and a worker that
   * still runs plugin code after that would jump into unmapped memory.
   * Every wait in the worker is interruptible in ~100 ms steps, so joining
   * is quick. */
  g_atomic_int_set (&audio_quit, 1);
  g_atomic_int_set (&audio_playing, 0);

  if (audio_thread != NULL)
    {
      g_thread_join (audio_thread);
      audio_thread = NULL;
    }

  g_atomic_int_set (&audio_started, 0);
  g_atomic_int_set (&audio_quit, 0);
}

#else /* !HAVE_LIBPULSE */

gboolean
chronoguard_audio_supported (void)
{
  return FALSE;
}

gboolean
chronoguard_audio_is_playing (void)
{
  return FALSE;
}

void
chronoguard_audio_shutdown (void)
{
}

#endif /* HAVE_LIBPULSE */
