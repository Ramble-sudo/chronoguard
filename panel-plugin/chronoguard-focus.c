/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 The Xfce development team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 *
 * Busy-scene detection. See chronoguard-focus.h for the contract.
 */

#include "chronoguard-focus.h"

#ifdef HAVE_LIBX11
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/scrnsaver.h>
#include <string.h>

static Display *focus_display = NULL;
static gboolean display_open_attempted = FALSE;

static Display *
focus_get_display (void)
{
  if (!display_open_attempted)
    {
      display_open_attempted = TRUE;
      focus_display = XOpenDisplay (NULL);
    }

  return focus_display;
}

/* Read a window property as a 32-bit integer array. Caller frees with XFree. */
static gboolean
get_cardinal_array (Display   *display,
                    Window     window,
                    Atom       property,
                    gulong   **out,
                    gint      *count)
{
  Atom          actual_type;
  gint          actual_format;
  gulong        nitems;
  gulong        bytes_after;
  guchar       *data = NULL;

  *out = NULL;
  *count = 0;

  if (XGetWindowProperty (display, window, property, 0, G_MAXLONG, False,
                          XA_CARDINAL, &actual_type, &actual_format,
                          &nitems, &bytes_after, &data) != Success)
    return FALSE;

  if (actual_type != XA_CARDINAL || actual_format != 32 || nitems == 0)
    {
      if (data != NULL)
        XFree (data);
      return FALSE;
    }

  *out = (gulong *) data;
  *count = (gint) nitems;
  return TRUE;
}

static Window
get_active_window (Display *display)
{
  Atom   property;
  gulong *data = NULL;
  gint    count = 0;
  Window  window = None;

  property = XInternAtom (display, "_NET_ACTIVE_WINDOW", True);
  if (property == None)
    return None;

  if (get_cardinal_array (display, DefaultRootWindow (display),
                          property, &data, &count))
    {
      window = (Window) data[0];
      XFree (data);
    }

  return window;
}

gchar *
chronoguard_focus_get_active_class (void)
{
  Display  *display;
  Window    window;
  XClassHint hint;
  gchar     *result = NULL;

  display = focus_get_display ();
  if (display == NULL)
    return NULL;

  window = get_active_window (display);
  if (window == None)
    return NULL;

  hint.res_name = NULL;
  hint.res_class = NULL;
  if (XGetClassHint (display, window, &hint))
    {
      /* Prefer res_class (the application name) over res_name (the instance) */
      const gchar *name = hint.res_class != NULL ? hint.res_class : hint.res_name;
      if (name != NULL)
        result = g_utf8_strdown (name, -1);

      if (hint.res_name != NULL)
        XFree (hint.res_name);
      if (hint.res_class != NULL)
        XFree (hint.res_class);
    }

  return result;
}

gboolean
chronoguard_focus_is_fullscreen (void)
{
  Display  *display;
  Window    window;
  Atom      state_atom;
  Atom      fullscreen_atom;
  gulong   *data = NULL;
  gint      count = 0;
  gint      i;
  gboolean  fullscreen = FALSE;

  display = focus_get_display ();
  if (display == NULL)
    return FALSE;

  window = get_active_window (display);
  if (window == None)
    return FALSE;

  state_atom = XInternAtom (display, "_NET_WM_STATE", True);
  fullscreen_atom = XInternAtom (display, "_NET_WM_STATE_FULLSCREEN", True);
  if (state_atom == None || fullscreen_atom == None)
    return FALSE;

  if (get_cardinal_array (display, window, state_atom, &data, &count))
    {
      for (i = 0; i < count; i++)
        {
          if ((Atom) data[i] == fullscreen_atom)
            {
              fullscreen = TRUE;
              break;
            }
        }
      XFree (data);
    }

  return fullscreen;
}

gboolean
chronoguard_focus_is_screen_locked (void)
{
  Display          *display;
  XScreenSaverInfo  info;

  display = focus_get_display ();
  if (display == NULL)
    return FALSE;

  if (!XScreenSaverQueryInfo (display, DefaultRootWindow (display), &info))
    return FALSE;

  /* ScreenSaverOn means the screen saver (and therefore usually the lock
   * screen) has taken over. ScreenSaverDisabled means it is turned off. */
  return info.state == ScreenSaverOn;
}

void
chronoguard_focus_shutdown (void)
{
  if (focus_display != NULL)
    {
      XCloseDisplay (focus_display);
      focus_display = NULL;
    }
  display_open_attempted = FALSE;
}

#else /* !HAVE_LIBX11 */

gchar *
chronoguard_focus_get_active_class (void)
{
  return NULL;
}

gboolean
chronoguard_focus_is_fullscreen (void)
{
  return FALSE;
}

gboolean
chronoguard_focus_is_screen_locked (void)
{
  return FALSE;
}

void
chronoguard_focus_shutdown (void)
{
}

#endif /* HAVE_LIBX11 */

/* The default list covers the common fullscreen / meeting / media / slideshow
 * apps on Linux. Users can edit this from the Eye protection tab. */
const gchar *
chronoguard_focus_default_list (void)
{
  return "zoom,teams,ms-teams,skype,meet,jitsi,obs,vlc,mpv,totem,"
         "celluloid,ffplay,impress,libreoffice,wps,et,kingsoft,"
         "xpdf,evince,okular,firefox,chrome,chromium";
}

/* Pure function: split list on , ; whitespace and test each token as a
 * case-insensitive substring of class_name. */
gboolean
chronoguard_focus_class_matches (const gchar *class_name,
                                 const gchar *list)
{
  gchar     **tokens;
  gchar      *needle;
  gboolean    matched = FALSE;
  gint        i;

  if (class_name == NULL || *class_name == '\0' ||
      list == NULL || *list == '\0')
    return FALSE;

  needle = g_utf8_strdown (class_name, -1);
  tokens = g_strsplit_set (list, ",; \t\n", -1);

  for (i = 0; tokens[i] != NULL && !matched; i++)
    {
      gchar *token = g_utf8_strdown (tokens[i], -1);

      if (*token != '\0' && strstr (needle, token) != NULL)
        matched = TRUE;

      g_free (token);
    }

  g_strfreev (tokens);
  g_free (needle);
  return matched;
}

gboolean
chronoguard_focus_is_busy (const gchar *app_list,
                           gboolean     detect_fullscreen,
                           gboolean     detect_apps,
                           gboolean     detect_screen_lock)
{
  if (detect_screen_lock && chronoguard_focus_is_screen_locked ())
    return TRUE;

  if (detect_fullscreen && chronoguard_focus_is_fullscreen ())
    return TRUE;

  if (detect_apps)
    {
      gchar *active_class = chronoguard_focus_get_active_class ();
      gboolean busy;

      busy = chronoguard_focus_class_matches (active_class, app_list);
      g_free (active_class);
      if (busy)
        return TRUE;
    }

  return FALSE;
}
