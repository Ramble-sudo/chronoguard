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
#include "chronoguard-audio.h"
#include "chronoguard-idle.h"

#include <gio/gio.h>

#ifdef HAVE_LIBX11
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/scrnsaver.h>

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

/* Read a 32-bit property into a newly allocated array.
 *
 * expected_type must be the type the property is actually stored as:
 * _NET_ACTIVE_WINDOW is XA_WINDOW and _NET_WM_STATE is XA_ATOM. Asking for
 * the wrong one makes XGetWindowProperty return Success with a different
 * actual_type, and the old code silently discarded that - which is why the
 * active window always read back as "none" and the application list never
 * matched anything. */
static gboolean
get_cardinal_array (Display   *display,
                    Window     window,
                    Atom       property,
                    Atom       expected_type,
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
                          expected_type, &actual_type, &actual_format,
                          &nitems, &bytes_after, &data) != Success)
    return FALSE;

  if (actual_type != expected_type || actual_format != 32 || nitems == 0)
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
                          property, XA_WINDOW, &data, &count))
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

  if (get_cardinal_array (display, window, state_atom, XA_ATOM, &data, &count))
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

/* Is the screen covered by a screensaver / lock screen?
 *
 * XScreenSaverQueryInfo().state is not a reliable answer on a modern desktop.
 * With xfce4-screensaver the X11 blanking timeout and the screensaver's own
 * idle timeout are separate mechanisms, and measured on XFCE 4.20:
 *
 *   - after `xfce4-screensaver` locked the session, state was still
 *     ScreenSaverOff (0) while the daemon's own GetActive() returned true, so
 *     a lock went undetected and the countdown kept running behind the lock;
 *   - after `xset s activate` (the X blank), state became ScreenSaverOn (1)
 *     while the screensaver daemon stayed inactive, so "on" did not mean
 *     "covered" either.
 *
 * So the daemon is asked first -- it is the component that knows whether a
 * screen is actually covering the desktop -- and the X11 state is only used as
 * a fallback when no screensaver service is reachable (bare X session,
 * xscreensaver running without a D-Bus service, etc.).
 *
 * NOTE: this answers "is the screen covered", not "is the session locked".
 * xfce4-screensaver 4.20.2 does not update logind's LockedHint and its D-Bus
 * interface has no separate lock query, so the two cannot be told apart here.
 * Callers therefore must not treat a positive answer as "the user is away":
 * a screensaver that starts on its own is exactly the idle case, which the
 * user's own chronoguard-idle-threshold-seconds governs. See
 * time_out_check_idle() for how the two are combined. */
static gboolean
screen_active_via_dbus (void)
{
  GDBusConnection *bus;
  GVariant        *reply;
  gboolean         active = FALSE;
  GError          *error = NULL;

  bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, NULL);
  if (bus == NULL)
    return FALSE;

  /* xfce4-screensaver and gnome-screensaver both expose GetActive here; the
   * call is cheap and the result is a plain boolean. */
  reply = g_dbus_connection_call_sync (
      bus, "org.xfce.ScreenSaver", "/org/xfce/ScreenSaver",
      "org.xfce.ScreenSaver", "GetActive", NULL, G_VARIANT_TYPE ("(b)"),
      G_DBUS_CALL_FLAGS_NO_AUTO_START, 200, NULL, &error);

  if (reply == NULL)
    {
      g_clear_error (&error);
      reply = g_dbus_connection_call_sync (
          bus, "org.gnome.ScreenSaver", "/org/gnome/ScreenSaver",
          "org.gnome.ScreenSaver", "GetActive", NULL, G_VARIANT_TYPE ("(b)"),
          G_DBUS_CALL_FLAGS_NO_AUTO_START, 200, NULL, &error);
    }

  if (reply != NULL)
    {
      g_variant_get (reply, "(b)", &active);
      g_variant_unref (reply);
    }
  else
    {
      g_clear_error (&error);
    }

  g_object_unref (bus);
  return active;
}


gboolean
chronoguard_focus_is_screen_locked (void)
{
  Display          *display;
  XScreenSaverInfo  info;

  if (screen_active_via_dbus ())
    return TRUE;

  display = focus_get_display ();
  if (display == NULL)
    return FALSE;

  if (!XScreenSaverQueryInfo (display, DefaultRootWindow (display), &info))
    return FALSE;

  /* Fallback only: on a plain X session this is the best signal available.
   * See the note above for why it is not trusted when the D-Bus answer came
   * back negative. */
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
 * apps on Linux. Users can edit this from the Miscellaneous tab.
 *
 * "obs-studio" replaces the old bare "obs": because matching used to be an
 * arbitrary substring test, "obs" also hit Obsidian and paused the countdown
 * for a note-taking app. Matching is now token based, so short entries such
 * as "et" (WPS Spreadsheets) can stay without colliding with "net" or
 * "budget". Browsers are handled separately below. */
const gchar *
chronoguard_focus_default_list (void)
{
  /* Meeting and media applications, plus the presentation and document
   * viewers that go fullscreen in a class of their own.
   *
   * Browsers are deliberately absent. A browser window is far more often a
   * document, a ticket or documentation than an interruption, and it is the
   * one class where "it is in front and I clicked recently" says nothing
   * about whether the work can be broken - a full-page reader is exactly
   * that. The cases where a browser really must not be interrupted are an
   * online meeting or a lecture, and those are caught by the fullscreen and
   * audio checks, which apply to every application regardless of this list.
   * Anyone who wants a specific browser to count can add it here. */
  return "zoom,teams,ms-teams,skype,meet,jitsi,obs-studio,vlc,mpv,totem,"
         "celluloid,ffplay,impress,libreoffice,wps,et,kingsoft,"
         "xpdf,evince,okular";
}

/* The list that shipped up to 2.1.1. Saved configurations carry it verbatim,
 * so dropping browsers from default_list() alone would not reach anyone who
 * ever opened the settings dialog. Used only to recognise "the user never
 * edited this", never to overwrite an edited list. */
const gchar *
chronoguard_focus_legacy_default_list (void)
{
  return "zoom,teams,ms-teams,skype,meet,jitsi,obs,vlc,mpv,totem,"
         "celluloid,ffplay,impress,libreoffice,wps,et,kingsoft,"
         "xpdf,evince,okular,firefox,chrome,chromium";
}

/* Classes that indicate a web browser. They only count as busy while
 * fullscreen: a normal browser window is far more often a page than a
 * meeting, and pausing for every browser foreground would make the
 * countdown useless. */
static const gchar * const browser_classes[] = {
  "firefox", "chrome", "chromium", "brave", "vivaldi", "opera", NULL
};

gboolean
chronoguard_focus_class_is_browser (const gchar *class_name)
{
  gint i;

  if (class_name == NULL || *class_name == '\0')
    return FALSE;

  for (i = 0; browser_classes[i] != NULL; i++)
    {
      if (chronoguard_focus_class_matches (class_name, browser_classes[i]))
        return TRUE;
    }

  return FALSE;
}

/* Split a class name or list entry into alphanumeric tokens. */
static gchar **
focus_tokenize (const gchar *text)
{
  gchar   *lower = g_utf8_strdown (text, -1);
  gchar   *cur = lower;
  GPtrArray *parts = g_ptr_array_new ();
  gchar  **result;

  while (*cur != '\0')
    {
      gchar *start;
      gsize  len;

      while (*cur != '\0' && !g_ascii_isalnum (*cur))
        cur++;
      if (*cur == '\0')
        break;

      start = cur;
      while (*cur != '\0' && g_ascii_isalnum (*cur))
        cur++;

      len = (gsize) (cur - start);
      g_ptr_array_add (parts, g_strndup (start, len));
    }

  g_ptr_array_add (parts, NULL);
  result = (gchar **) g_ptr_array_free (parts, FALSE);
  g_free (lower);
  return result;
}

/* Pure function: tokenise both sides and require a whole-token match, so
 * "obs" no longer hits "Obsidian" and "et" no longer hits "net".
 * A multi-token list entry must appear as a contiguous token sequence. */
gboolean
chronoguard_focus_class_matches (const gchar *class_name,
                                 const gchar *list)
{
  gchar  **class_tokens;
  gchar  **list_tokens;
  gboolean  matched = FALSE;
  gint      i;

  if (class_name == NULL || *class_name == '\0' ||
      list == NULL || *list == '\0')
    return FALSE;

  class_tokens = focus_tokenize (class_name);
  list_tokens = focus_tokenize (list);

  for (i = 0; list_tokens[i] != NULL && !matched; i++)
    {
      gchar *needle = list_tokens[i];
      gint   j;

      if (*needle == '\0')
        continue;

      for (j = 0; class_tokens[j] != NULL && !matched; j++)
        {
          if (g_strcmp0 (class_tokens[j], needle) == 0)
            matched = TRUE;
        }
    }

  g_strfreev (class_tokens);
  g_strfreev (list_tokens);
  return matched;
}

/* How recently the user must have typed or clicked for a listed application
 * to count as "being worked in" rather than merely "left open". One minute is
 * long enough to cover reading a paragraph or watching a slide without
 * touching anything, short enough that walking away from a Zoom window within
 * the same minute the countdown would have paused does not hold the clock. */
#define CHRONOGUARD_ACTIVE_WINDOW_SECONDS 60

gboolean
chronoguard_focus_user_is_active (void)
{
  return time_out_idle_get_seconds () < CHRONOGUARD_ACTIVE_WINDOW_SECONDS;
}

/* Document viewers, matched against WM_CLASS like the application list.
 *
 * A document viewer going fullscreen is not a reason to hold the countdown:
 * reading a PDF fullscreen is still reading, and the whole point of the
 * feature is work that cannot be interrupted, not "the window grew". A slide
 * show, a lecture video or a screen share all go fullscreen too, and those
 * definitely do count - so the class decides, not the size alone.
 *
 * Kept as a built-in list rather than another text box: the distinction is
 * about what a program is, not about a preference, and asking the user to
 * maintain two overlapping lists invites them to contradict each other. */
static const gchar * const document_viewer_classes[] = {
  "evince", "atril", "okular", "xpdf", "zathura", "mupdf", "qpdfview",
  "epdfview", "foliate", "calibre", "ebook-viewer", "mcomix",
  "org.gnome.evince", "org.gnome.documentviewer", NULL
};

gboolean
chronoguard_focus_class_is_document_viewer (const gchar *class_name)
{
  gint i;

  if (class_name == NULL || *class_name == '\0')
    return FALSE;

  for (i = 0; document_viewer_classes[i] != NULL; i++)
    {
      if (chronoguard_focus_class_matches (class_name,
                                           document_viewer_classes[i]))
        return TRUE;
    }

  return FALSE;
}

gboolean
chronoguard_focus_is_busy (const gchar *app_list,
                           gboolean     detect_fullscreen,
                           gboolean     detect_apps,
                           gboolean     detect_screen_lock,
                           gboolean     detect_audio)
{
  gchar   *active_class;
  gboolean fullscreen = FALSE;

  if (detect_screen_lock && chronoguard_focus_is_screen_locked ())
    return TRUE;

  /* Everything below needs the foreground window, so read it once. */
  active_class = chronoguard_focus_get_active_class ();

  if (detect_fullscreen || detect_apps)
    fullscreen = chronoguard_focus_is_fullscreen ();

  /* 1. A fullscreen foreground window: a slide show, a course video, a
   *    screen share, a presentation being given. Nothing can be interrupted
   *    less than something that owns the whole screen.
   *
   *    Exception: a document viewer in fullscreen. Reading a PDF fullscreen
   *    is still reading, and being interrupted to be told to take a break
   *    mid-sentence is worse than the break being late. Viewers are matched
   *    by class so a slide show or a video from the same class still counts
   *    less than the class does - see the note on the list above. */
  if (detect_fullscreen && fullscreen)
    {
      gboolean reading = chronoguard_focus_class_is_document_viewer (active_class);

      g_free (active_class);
      return !reading;
    }

  /* 2. Audio is actually playing: a meeting, a lecture, a video, a call.
   *    An idle player or a paused tab holds no uncorked stream, so "the
   *    player is open" does not qualify - only "sound is coming out". */
  if (detect_audio && chronoguard_audio_is_playing ())
    {
      g_free (active_class);
      return TRUE;
    }

  /* 3. A listed application in the foreground while the user is interacting
   *    with it.
   *
   *    This is the part that used to overreach: any listed class that was the
   *    active window counted as busy, so having Zoom open - in a lobby,
   *    reading chat, writing notes about a meeting - paused the countdown
   *    even though nothing was interrupting. "It is running" is not "it is
   *    being worked in".
   *
   *    Listed apps are now gated on the idle timer instead: they count only
   *    while the user has been actively typing or clicking recently, using
   *    the same idle value the countdown already reads. An app left in the
   *    foreground while the user is elsewhere no longer holds the clock, and
   *    case 2 still covers a muted meeting because the meeting keeps the
   *    user's hand on the mouse. */
  if (detect_apps && active_class != NULL &&
      chronoguard_focus_class_matches (active_class, app_list))
    {
      gboolean interacting = chronoguard_focus_user_is_active ();

      g_free (active_class);
      return interacting;
    }

  g_free (active_class);
  return FALSE;
}
