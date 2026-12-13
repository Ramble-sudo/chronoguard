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
 * Implementation notes: we keep one PulseAudio connection on a dedicated
 * worker thread and poll it every couple of seconds. Querying from the GTK
 * main loop would either block the UI or require an async state machine per
 * call; a single thread with a fixed cadence is both simpler and cheaper,
 * and the one-second plugin tick just reads an atomic integer.
 */

#include "chronoguard-audio.h"

#ifdef HAVE_LIBPULSE

#include <pulse/pulseaudio.h>
#include <string.h>

#define AUDIO_POLL_INTERVAL_US (2 * G_USEC_PER_SEC)

static pa_threaded_mainloop *audio_mainloop = NULL;
static pa_context           *audio_context = NULL;
static GThread              *audio_thread = NULL;
static gint                  audio_playing = 0;
static volatile gint         audio_quit = 0;
static gint                  audio_started = 0;

typedef struct
{
  gint running;
  gint failed;
} AudioQuery;

/* Runs on the mainloop thread for every playback stream. eol > 0 marks the
 * end of the list; eol < 0 reports a failure (server went away).
 *
 * pa_sink_input_info has no state field in libpulse, so "playing" means the
 * stream is not corked. A paused tab, a suspended player or a closed stream
 * is corked and therefore ignored; a muted-but-running video still counts
 * as busy, which is what we want for a meeting on mute. */
static void
audio_sink_input_cb (pa_context                *context,
                     const pa_sink_input_info  *info,
                     int                        eol,
                     void                      *userdata)
{
  AudioQuery *query = userdata;

  (void) context;

  if (eol < 0)
    query->failed = 1;
  else if (eol == 0 && info != NULL && !info->corked)
    query->running++;

  if (eol != 0)
    pa_threaded_mainloop_signal (audio_mainloop, 0);
}

static void
audio_context_state_cb (pa_context *context, void *userdata)
{
  (void) userdata;

  if (pa_context_get_state (context) == PA_CONTEXT_READY ||
      pa_context_get_state (context) == PA_CONTEXT_FAILED ||
      pa_context_get_state (context) == PA_CONTEXT_TERMINATED)
    pa_threaded_mainloop_signal (audio_mainloop, 0);
}

/* Wait on the mainloop until the context leaves the connecting state or the
 * timeout expires, so a missing sound server cannot wedge the thread. */
static gboolean
audio_wait_for_ready (gint timeout_ms)
{
  gint64 deadline = g_get_monotonic_time () + (gint64) timeout_ms * 1000;

  pa_threaded_mainloop_lock (audio_mainloop);
  while (!g_atomic_int_get (&audio_quit))
    {
      pa_context_state_t state = pa_context_get_state (audio_context);

      if (state == PA_CONTEXT_READY)
        {
          pa_threaded_mainloop_unlock (audio_mainloop);
          return TRUE;
        }
      if (!PA_CONTEXT_IS_GOOD (state))
        break;

      if (g_get_monotonic_time () >= deadline)
        break;

      pa_threaded_mainloop_wait (audio_mainloop);
    }
  pa_threaded_mainloop_unlock (audio_mainloop);
  return FALSE;
}

/* Ask the server for the sink-input list and wait for the enumeration to
 * finish. Returns TRUE when the answer is trustworthy. */
static gboolean
audio_query_once (void)
{
  AudioQuery   query = { 0, 0 };
  pa_operation *operation;

  pa_threaded_mainloop_lock (audio_mainloop);
  operation = pa_context_get_sink_input_info_list (audio_context,
                                                   audio_sink_input_cb,
                                                   &query);
  if (operation != NULL)
    {
      while (pa_operation_get_state (operation) == PA_OPERATION_RUNNING &&
             !g_atomic_int_get (&audio_quit))
        pa_threaded_mainloop_wait (audio_mainloop);

      pa_operation_unref (operation);
    }
  else
    {
      query.failed = 1;
    }
  pa_threaded_mainloop_unlock (audio_mainloop);

  if (query.failed)
    return FALSE;

  g_atomic_int_set (&audio_playing, query.running > 0 ? 1 : 0);
  return TRUE;
}

static gpointer
audio_worker (gpointer data)
{
  (void) data;

  audio_mainloop = pa_threaded_mainloop_new ();
  if (audio_mainloop == NULL)
    return NULL;

  audio_context = pa_context_new (pa_threaded_mainloop_get_api (audio_mainloop),
                                  "ChronoGuard");
  if (audio_context == NULL)
    {
      pa_threaded_mainloop_free (audio_mainloop);
      audio_mainloop = NULL;
      return NULL;
    }

  pa_context_set_state_callback (audio_context, audio_context_state_cb, NULL);

  if (pa_context_connect (audio_context, NULL, PA_CONTEXT_NOFLAGS, NULL) < 0)
    {
      pa_context_unref (audio_context);
      audio_context = NULL;
      pa_threaded_mainloop_free (audio_mainloop);
      audio_mainloop = NULL;
      return NULL;
    }

  if (pa_threaded_mainloop_start (audio_mainloop) < 0)
    {
      pa_context_disconnect (audio_context);
      pa_context_unref (audio_context);
      audio_context = NULL;
      pa_threaded_mainloop_free (audio_mainloop);
      audio_mainloop = NULL;
      return NULL;
    }

  if (!audio_wait_for_ready (2000))
    {
      /* No usable sound server: report "not playing" and stay quiet. */
      g_atomic_int_set (&audio_playing, 0);
      return NULL;
    }

  while (!g_atomic_int_get (&audio_quit))
    {
      if (!audio_query_once ())
        g_atomic_int_set (&audio_playing, 0);

      /* Sleep in small steps so shutdown stays responsive. */
      for (gint slept = 0;
           slept < AUDIO_POLL_INTERVAL_US / 1000 &&
           !g_atomic_int_get (&audio_quit);
           slept += 100)
        g_usleep (100 * 1000);
    }

  return NULL;
}

static void
audio_ensure_started (void)
{
  if (!g_atomic_int_compare_and_exchange (&audio_started, 0, 1))
    return;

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
  /* The worker owns the connection and runs for the lifetime of the
   * process; flagging it is enough because the panel unloads the plugin
   * only when it is shutting down. Joining would block up to one poll
   * interval for no benefit. */
  g_atomic_int_set (&audio_quit, 1);
  g_atomic_int_set (&audio_playing, 0);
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