/* diag-pause: report, once a second, every input the plugin uses to decide
 * whether to pause the break countdown, and which of them is actually true.
 *
 * Build (from the repository root):
 *   cc -o diag-pause tools/diag-pause.c \
 *      panel-plugin/chronoguard-focus.c panel-plugin/chronoguard-idle.c \
 *      panel-plugin/chronoguard-audio.c \
 *      -Ipanel-plugin \
 *      $(pkg-config --cflags --libs glib-2.0 gio-2.0 x11 xscrnsaver) \
 *      -DHAVE_LIBX11=1 -DHAVE_LIBPULSE=1 -pthread
 *
 * It reads the plugin's own rc file so the thresholds and switches are the
 * ones actually in use, then prints one line per second:
 *
 *   t=123 idle=752/900 fullscreen=0 apps=0 lock=0 audio=0  ->  PAUSE(idle)
 *
 * The verdict column mirrors time_out_check_idle() in chronoguard.c: idle
 * wins when idle >= threshold, otherwise any enabled busy-screen source
 * pauses the countdown. When the column stays "-" the countdown is running.
 */
#include <glib.h>
#include <gio/gio.h>
#include <libxfce4util/libxfce4util.h>
#include <stdio.h>
#include <string.h>

#include "chronoguard-focus.h"
#include "chronoguard-idle.h"
#include "chronoguard-audio.h"

/* The panel names the rc after the plugin id, e.g. chronoguard-6.rc, and the
 * number differs per installation. Pick the first match instead of assuming
 * one. Returns NULL when no panel instance has been configured yet. */
static gchar *
find_rc_file (void)
{
  gchar           *dir;
  GDir            *d;
  const gchar     *name;
  gchar           *found = NULL;

  dir = g_build_filename (g_get_user_config_dir (), "xfce4", "panel", NULL);
  d = g_dir_open (dir, 0, NULL);
  if (d != NULL)
    {
      while ((name = g_dir_read_name (d)) != NULL)
        {
          if (g_str_has_prefix (name, "chronoguard-") &&
              g_str_has_suffix (name, ".rc"))
            {
              found = g_build_filename (dir, name, NULL);
              break;
            }
        }
      g_dir_close (d);
    }
  g_free (dir);
  return found;
}

int
main (void)
{
  XfceRc  *rc;
  gchar   *filename;
  gchar   *app_list = NULL;
  gboolean idle_detection = TRUE;
  gint     idle_threshold = 900;
  gboolean focus_detection = TRUE;
  gboolean d_full = TRUE, d_apps = TRUE, d_lock = TRUE, d_audio = TRUE;
  gint     t;
  guint    last_verdict = 0;

  filename = find_rc_file ();
  rc = (filename != NULL) ? xfce_rc_simple_open (filename, TRUE) : NULL;  /* read-only */
  if (rc != NULL)
    {
      xfce_rc_set_group (rc, NULL);
      idle_detection  = xfce_rc_read_bool_entry (rc, "chronoguard-idle-detection", idle_detection);
      idle_threshold  = xfce_rc_read_int_entry  (rc, "chronoguard-idle-threshold-seconds", idle_threshold);
      focus_detection = xfce_rc_read_bool_entry (rc, "chronoguard-focus-detection", focus_detection);
      d_full  = xfce_rc_read_bool_entry (rc, "chronoguard-focus-detect-fullscreen", d_full);
      d_apps  = xfce_rc_read_bool_entry (rc, "chronoguard-focus-detect-apps", d_apps);
      d_lock  = xfce_rc_read_bool_entry (rc, "chronoguard-focus-detect-lock", d_lock);
      d_audio = xfce_rc_read_bool_entry (rc, "chronoguard-focus-detect-audio", d_audio);
      app_list = g_strdup (xfce_rc_read_entry (rc, "chronoguard-focus-app-list", ""));
      xfce_rc_close (rc);
    }

  printf ("rc: %s\n", filename != NULL ? filename : "(not found: using defaults)");
  printf ("config: idle=%s/%ds focus=%s full=%d apps=%d covered=%d audio=%d\n",
          idle_detection ? "on" : "off", idle_threshold,
          focus_detection ? "on" : "off",
          d_full, d_apps, d_lock, d_audio);
  printf ("app list: %s\n\n",
          (app_list != NULL && *app_list != '\0') ? app_list : "(built-in defaults)");
  fflush (stdout);

  if (app_list == NULL || *app_list == '\0')
    {
      g_free (app_list);
      app_list = g_strdup (chronoguard_focus_default_list ());
    }

  for (t = 0; t < 600; t++)
    {
      gint     idle = time_out_idle_get_seconds ();
      gboolean full = FALSE, apps = FALSE, lock = FALSE, audio = FALSE;
      gboolean interacting;
      gboolean is_doc;
      gboolean busy;
      guint    verdict;
      gchar   *class_name;

      /* Query each source separately so the output names the culprit. */
      class_name = chronoguard_focus_get_active_class ();
      full = d_full && chronoguard_focus_is_fullscreen ();
      apps = d_apps && class_name != NULL &&
             chronoguard_focus_class_matches (class_name, app_list);
      lock = chronoguard_focus_is_screen_locked ();
      audio = d_audio && chronoguard_audio_is_playing ();
      interacting = chronoguard_focus_user_is_active ();
      is_doc = chronoguard_focus_class_is_document_viewer (class_name);

      /* Mirrors chronoguard_focus_is_busy(): a fullscreen document viewer is
       * reading, not a presentation; otherwise fullscreen or audio decide on
       * their own, and a listed application counts only while the user is
       * actually interacting with it. A covered screen is reported for
       * information only - it is a consequence of being idle. */
      busy = focus_detection &&
             ((full && !is_doc) || audio || (apps && interacting));

      verdict = 0;
      if (idle_detection && idle >= idle_threshold)
        verdict |= 1;   /* PAUSE_REASON_IDLE */
      if (busy)
        verdict |= 2;   /* PAUSE_REASON_FOCUS */

      printf ("t=%3ds idle=%4d/%4d full=%d doc=%d audio=%d listed=%d inuse=%d"
              " covered=%d  ->  %s%s%s%s\n",
              t, idle, idle_threshold, full, is_doc, audio, apps, interacting,
              lock,
              verdict == 0 ? "(running)" : "PAUSE",
              (verdict & 1) ? "(idle)" : "",
              (verdict & 2) && full ? "(fullscreen)" : "",
              (verdict & 2) && audio ? "(audio)" : "",
              (verdict & 2) && !full && !audio ? "(app-in-use)" : "");
      fflush (stdout);

      if (class_name != NULL && (full || apps || audio))
        {
          printf ("        active window: %s\n", class_name);
          fflush (stdout);
        }

      g_free (class_name);

      if (verdict != last_verdict)
        last_verdict = verdict;

      g_usleep (G_USEC_PER_SEC);
    }

  g_free (app_list);
  g_free (filename);
  return 0;
}
