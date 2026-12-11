/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 The Xfce development team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 *
 * Idle time detection. On X11 we use the XScreenSaver extension, which
 * reports the time since the last keyboard/mouse input. On Wayland (or
 * when libX11 is disabled) there is no portable equivalent in this
 * plugin, so the feature gracefully degrades: is_available() returns
 * FALSE and get_seconds() always returns 0, meaning "never idle".
 */

#include "chronoguard-idle.h"

#ifdef HAVE_LIBX11
#include <X11/Xlib.h>
#include <X11/extensions/scrnsaver.h>

static Display *idle_display = NULL;
static gboolean display_open_attempted = FALSE;

static Display *
time_out_idle_get_display (void)
{
  if (!display_open_attempted)
    {
      display_open_attempted = TRUE;
      idle_display = XOpenDisplay (NULL);
    }

  return idle_display;
}

gboolean
time_out_idle_is_available (void)
{
  return time_out_idle_get_display () != NULL;
}

gint
time_out_idle_get_seconds (void)
{
  Display           *display;
  XScreenSaverInfo   info;
  gint               idle_seconds = 0;

  display = time_out_idle_get_display ();
  if (G_UNLIKELY (display == NULL))
    return 0;

  if (XScreenSaverQueryInfo (display, DefaultRootWindow (display), &info))
    idle_seconds = (gint) (info.idle / 1000);

  return idle_seconds;
}

void
time_out_idle_shutdown (void)
{
  if (idle_display != NULL)
    {
      XCloseDisplay (idle_display);
      idle_display = NULL;
    }
  display_open_attempted = FALSE;
}

#else /* !HAVE_LIBX11 */

gboolean
time_out_idle_is_available (void)
{
  return FALSE;
}

gint
time_out_idle_get_seconds (void)
{
  return 0;
}

void
time_out_idle_shutdown (void)
{
}

#endif /* HAVE_LIBX11 */
