/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 The Xfce development team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * "Is something actually playing" detection, used by the busy-screen
 * logic so that a browser playing a video or an online meeting counts as
 * busy while the same browser showing a static page does not.
 *
 * The check talks to PulseAudio (or pipewire-pulse) and counts sink
 * inputs whose state is RUNNING. Flows that are merely open but paused or
 * idle are ignored, so a muted/paused tab does not hold the countdown.
 * When libpulse is not available at build time, or no sound server is
 * reachable, the check reports "not playing" and the countdown keeps
 * running exactly as before.
 */

#ifndef __CHRONOGUARD_AUDIO_H__
#define __CHRONOGUARD_AUDIO_H__

#include <glib.h>

G_BEGIN_DECLS

/* TRUE when at least one playback stream is currently running. The result
 * is cached for a short while, so calling this from the one-second tick is
 * cheap even if several call sites ask in the same second. */
gboolean chronoguard_audio_is_playing (void);

/* TRUE when the build actually includes a working backend. Lets the
 * settings dialog disable the option instead of pretending it works. */
gboolean chronoguard_audio_supported (void);

void     chronoguard_audio_shutdown (void);

G_END_DECLS

#endif /* !__CHRONOGUARD_AUDIO_H__ */