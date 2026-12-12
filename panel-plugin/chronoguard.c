/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2007 Jannis Pohlmann <jannis@xfce.org>
 * Copyright (c) 2010 Florian Rivoal <frivoal@xfce.org>
 * 
 * This program is free software; you can redistribute it and/or 
 * modify it under the terms of the GNU General Public License as 
 * published by the Free Software Foundation; either version 2 of 
 * the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU 
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public 
 * License along with this program; if not, write to the 
 * Free Software Foundation, Inc., 59 Temple Place - Suite 330, 
 * Boston, MA 02111-1307, USA.
 */

#ifdef HAVE_XFCE_REVISION_H
#include "xfce-revision.h"
#endif

#include <gtk/gtk.h>
#include <libxfce4util/libxfce4util.h>
#include <libxfce4ui/libxfce4ui.h>
#include <libxfce4panel/libxfce4panel.h>

#include "chronoguard.h"
#include "chronoguard-countdown.h"
#include "chronoguard-lock-screen.h"
#include "chronoguard-idle.h"
#include "chronoguard-focus.h"
#include "chronoguard-alarm.h"
#include "chronoguard-alarm-ui.h"



/* Default settings */
#define DEFAULT_ENABLED                    TRUE
#define DEFAULT_ALLOW_POSTPONE             TRUE
#define DEFAULT_AUTO_RESUME                FALSE
#define DEFAULT_DISPLAY_TIME               TRUE
#define DEFAULT_DISPLAY_ICON               TRUE
#define DEFAULT_BREAK_COUNTDOWN_SECONDS    1800 /* 30 minutes */
#define DEFAULT_LOCK_COUNTDOWN_SECONDS      300 /*  5 minutes */
#define DEFAULT_POSTPONE_COUNTDOWN_SECONDS  120 /*  2 minutes */

/* New settings (enhanced fork) */
#define DEFAULT_IDLE_DETECTION             TRUE  /* pause countdown while user is away */
#define DEFAULT_IDLE_THRESHOLD_SECONDS      300  /* 5 minutes of inactivity */
#define DEFAULT_PREBREAK_SECONDS             30  /* warn 30s before the break */
#define DEFAULT_STRICT_MODE                FALSE /* no postpone / no skip */
#define DEFAULT_BREAK_ACTION                0    /* 0 = lock window, 1 = screensaver, 2 = image */
#define DEFAULT_SKIP_DISABLE_SECONDS        2    /* disable skip/postpone for first 2s of a break */
#define DEFAULT_FADE_IN                    TRUE  /* fade the break window in */
#define DEFAULT_FADE_IN_DURATION_MS        1500  /* fade-in duration in milliseconds */
#define DEFAULT_RANDOM_MESSAGES            TRUE  /* show a random break message */
#define DEFAULT_PERSIST_STATE              FALSE /* persist countdown state across restarts */
#define DEFAULT_ALLOW_CANCEL               TRUE  /* allow cancelling the current break */
#define DEFAULT_CANCEL_WINDOW_SECONDS      10   /* cancel window at break start */
#define DEFAULT_POSTPONE_WINDOW_SECONDS    10   /* postpone button window at break start */
#define DEFAULT_BREAK_WINDOW_LANGUAGE      0    /* 0 = auto, 1 = English, 2 = 简体中文 */

/* Global UI language: 0 = follow system, 1 = English, 2 = 简体中文 */
#define DEFAULT_UI_LANGUAGE                0
#define DEFAULT_DISPLAY_REMINDER           TRUE
/* TRUE = panel shows the countdown, FALSE = panel shows the target clock time */
#define DEFAULT_BREAK_COUNTDOWN_MODE       TRUE
#define DEFAULT_REMINDER_COUNTDOWN_MODE    TRUE

/* When a break ends and the user is still away, keep the screen covered by
 * starting the screensaver instead of unlocking. */
#define DEFAULT_RESUME_SCREENSAVER         FALSE
#define DEFAULT_RESUME_IDLE_SECONDS         20   /* still idle after the break = away */

/* Number of random break messages (defined in chronoguard-lock-screen.c) */
#define BREAK_MESSAGE_COUNT 6

/* Break action values */
#define BREAK_ACTION_WINDOW       0
#define BREAK_ACTION_SCREENSAVER  1
#define BREAK_ACTION_IMAGE        2

/* Reasons the break countdown can be held. Independent bits so that, e.g.,
 * leaving fullscreen while still idle cannot resume the countdown. */
#define PAUSE_REASON_IDLE          (1u << 0)
#define PAUSE_REASON_FOCUS         (1u << 1)

/* Defaults for busy-screen detection. On by default, with all three sources
 * enabled; the app list can be edited in the Eye protection tab. */
#define DEFAULT_FOCUS_DETECTION         TRUE
#define DEFAULT_FOCUS_DETECT_FULLSCREEN TRUE
#define DEFAULT_FOCUS_DETECT_APPS       TRUE
#define DEFAULT_FOCUS_DETECT_LOCK       TRUE

/* Messages shown at random during a break are defined in
 * chronoguard-lock-screen.c (bilingual); here we only need the count. */



/* Plugin structure */
struct _TimeOutPlugin
{
  XfcePanelPlugin   *plugin;
  GtkWidget         *settings_dialog;

  /* Right-click menu items, kept so language changes can relabel them */
  GtkWidget         *menu_add_reminder;
  GtkWidget         *menu_take_break;
  GtkWidget         *menu_reset_timer;
  GtkWidget         *menu_enabled;

  /* Countdown until a break happens */
  TimeOutCountdown  *break_countdown;

  /* Countdown until the break is over */
  TimeOutCountdown  *lock_countdown;

  /* Countdown settings */
  gint               break_countdown_seconds;
  gint               lock_countdown_seconds;
  gint               postpone_countdown_seconds;
  guint              enabled : 1;
  /* display_time owns the panel's time text: checked shows h:mm:ss (seconds
   * always included), unchecked shows only the icon. It replaces the old
   * "display remaining time" + "display seconds" + "display hours" trio,
   * which overlapped and left "icon and time cannot both be hidden" with no
   * single switch to explain it. */
  guint              display_time : 1;
  guint              display_icon : 1;
  guint              allow_postpone : 1;
  guint              auto_resume : 1;

  /* Enhanced settings */
  guint              idle_detection : 1;      /* pause countdown while away */
  /* Busy-scene detection: pause the break countdown while a fullscreen app,
   * a meeting app, or the screensaver/lock screen owns the display. */
  guint              focus_detection : 1;
  guint              focus_detect_fullscreen : 1;
  guint              focus_detect_apps : 1;
  guint              focus_detect_screen_lock : 1;
  gchar             *focus_app_list;          /* editable WM_CLASS token list */
  guint              strict_mode : 1;         /* disallow postpone and lock buttons */
  gint               idle_threshold_seconds;  /* inactivity time that pauses the timer */
  gint               prebreak_seconds;        /* 0 disables the pre-break notice */
  gint               break_action;            /* BREAK_ACTION_* */
  gchar             *break_image_path;        /* image shown during breaks */
  gint               skip_disable_seconds;    /* skip/postpone disabled period at break start */
  guint              fade_in : 1;             /* fade the break window in */
  gint               fade_in_duration_ms;     /* fade-in duration in milliseconds */
  guint              random_messages : 1;     /* show a random message during breaks */
  guint              persist_state : 1;       /* persist countdown state across restarts */
  guint              allow_cancel : 1;        /* allow cancelling the current break */
  gint               cancel_window_seconds;   /* cancel window at break start (0 = keep) */
  gint               postpone_window_seconds; /* postpone button window at break start (0 = keep) */
  gint               break_window_language;   /* 0 = auto, 1 = English, 2 = 简体中文 */

  /* Global UI language + reminder display */
  gint               ui_language;             /* 0 = follow system, 1 = English, 2 = 简体中文 */
  guint              display_reminder : 1;    /* show next reminder countdown in the panel */
  guint              break_countdown_mode : 1;/* panel break group: countdown vs. clock time */
  guint              reminder_countdown_mode : 1; /* panel reminder group: countdown vs. clock */

  /* Auto-resume screensaver: when the break ends while the user is still idle,
   * activate the screensaver instead of unlocking the screen. */
  guint              resume_screensaver : 1;
  gint               resume_idle_seconds;     /* idle time that counts as "still away" */

  /* Timed reminders (alarm engine) */
  ChronoGuardAlarmEngine *alarm_engine;
  guint                   reminder_update_id; /* 1s tick for the panel reminder display */

  /* Runtime pause arbitration. Several independent reasons can hold the break
   * countdown (user idle, fullscreen/meeting app, screen locked). Each owner
   * sets/clears only its own bit; reconcile() is the single place that actually
   * pauses or resumes, so one owner can never resume what another paused. */
  guint              pause_reasons;           /* bitmask of PAUSE_REASON_* */
  guint              countdown_paused_by_us : 1; /* we (not another caller) paused it */
  guint              prebreak_notified : 1;   /* pre-break notice already shown this round */
  guint              prebreak_timeout_id;     /* legacy auto-hide source id (kept for cleanup) */
  guint              skip_disable_timeout_id; /* source id to re-enable skip/postpone */
  guint              fade_in_timeout_id;      /* source id for the fade-in animation */
  gint               fade_in_elapsed_ms;      /* elapsed time of the current fade-in */
  guint              cancel_window_timeout_id;/* source id to hide the cancel button */
  guint              postpone_window_timeout_id;/* source id to hide the postpone button */

  /* Lock screen to be shown during breaks */
  TimeOutLockScreen *lock_screen;

  /* Pre-break notification window */
  GtkWidget         *prebreak_window;

  /* Plugin widgets */
  GtkWidget         *ebox;
  GtkWidget         *hvbox;
  GtkWidget         *time_label;
  GtkWidget         *panel_icon;

  /* Next-reminder display in the panel */
  GtkWidget         *reminder_icon;
  GtkWidget         *reminder_label;
};



/* Function prototypes */
void                  chronoguard_apply_ui_language              (gint               lang);
static gboolean       time_out_reminder_update_tick               (gpointer           user_data);
static void           time_out_refresh_reminder_display           (TimeOutPlugin     *time_out);
static void           time_out_add_reminder                       (GtkMenuItem       *item,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_construct                          (XfcePanelPlugin   *plugin);
static TimeOutPlugin *time_out_new                                (XfcePanelPlugin   *plugin);
static void           time_out_free                               (XfcePanelPlugin   *plugin,
                                                                   TimeOutPlugin     *time_out);
static gboolean       time_out_size_changed                       (XfcePanelPlugin   *plugin,
                                                                   gint               size,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_mode_changed                       (XfcePanelPlugin   *plugin,
                                                                   XfcePanelPluginMode mode,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_about                              (XfcePanelPlugin   *plugin);
static GtkWidget*     time_out_wrap_tab                            (GtkWidget         *page);
static void           time_out_configure                          (XfcePanelPlugin   *plugin,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_end_configure                      (GtkDialog         *dialog,
                                                                   gint               response_id,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_lock_countdown_minutes_changed     (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_lock_countdown_seconds_changed     (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_postpone_countdown_minutes_changed (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_postpone_countdown_seconds_changed (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_allow_postpone_toggled             (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_auto_resume_toggled                (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_display_time_toggled               (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_display_icon_toggled               (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_load_settings                      (TimeOutPlugin     *time_out);
static void           time_out_save_settings                      (TimeOutPlugin     *time_out);
/* Adapter for ChronoGuardSaveFunc: the reminders tab only knows a gpointer, so
 * it cannot call time_out_save_settings() directly. */
static void           time_out_save_settings_cb                   (gpointer           user_data);
static void           time_out_save_cb                            (XfcePanelPlugin   *plugin,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_idle_threshold_changed             (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_prebreak_changed                   (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_idle_detection_toggled             (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_strict_mode_toggled                (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_break_action_changed               (GtkComboBox       *combo,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_image_file_set                     (GtkFileChooserButton *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_skip_disable_changed               (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_fade_in_toggled                    (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_fade_duration_changed              (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_random_messages_toggled            (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_persist_state_toggled              (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_allow_cancel_toggled               (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_cancel_window_changed              (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_postpone_window_changed            (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_ui_language_changed               (GtkComboBox       *combo,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_break_window_language_changed      (GtkComboBox       *combo,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_break_countdown_mode_toggled       (GtkToggleButton   *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_reminder_countdown_mode_toggled    (GtkToggleButton   *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_resume_screensaver_toggled         (GtkToggleButton   *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_resume_idle_seconds_changed        (GtkSpinButton     *spin,
                                                                   TimeOutPlugin     *time_out);
static gboolean       time_out_rebuild_configure_for_language    (gpointer           user_data);
static void           time_out_display_reminder_toggled          (GtkToggleButton   *button,
                                                                   TimeOutPlugin     *time_out);
static gboolean       time_out_check_idle                         (gpointer           user_data);
static void           time_out_reconcile_pause                    (TimeOutPlugin     *time_out);
static void           time_out_focus_toggled                      (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_focus_option_toggled               (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_focus_app_list_changed             (GtkEntry          *entry,
                                                                   TimeOutPlugin     *time_out);
static gboolean       time_out_is_screen_busy                     (gpointer           user_data);
static void           time_out_show_prebreak_notice               (TimeOutPlugin     *time_out);
static void           time_out_dismiss_prebreak                   (TimeOutPlugin     *time_out);
static void           time_out_prebreak_postpone_clicked          (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_prebreak_skip_clicked              (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_prebreak_start_clicked             (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_take_break                         (GtkMenuItem       *menu_item,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_enabled_toggled                    (GtkCheckMenuItem  *menu_item,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_reset_timer                        (GtkMenuItem       *menu_item,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_start_break_countdown              (TimeOutPlugin     *time_out,
                                                                   gint               seconds);
static void           time_out_stop_break_countdown               (TimeOutPlugin     *time_out);
static void           time_out_start_lock_countdown               (TimeOutPlugin     *time_out);
static void           time_out_stop_lock_countdown                (TimeOutPlugin     *time_out);
static void           time_out_postpone                           (TimeOutLockScreen *lock_screen,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_lock                               (TimeOutLockScreen *lock_screen,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_resume                             (TimeOutLockScreen *lock_screen,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_cancel                             (TimeOutLockScreen *lock_screen,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_break_countdown_update             (TimeOutCountdown  *countdown,
                                                                   gint               seconds_remaining,
                                                                   TimeOutPlugin     *plugin);
static void           time_out_break_countdown_finish             (TimeOutCountdown  *countdown,
                                                                   TimeOutPlugin     *plugin);
static void           time_out_lock_countdown_update              (TimeOutCountdown  *countdown,
                                                                   gint               seconds_remaining,
                                                                   TimeOutPlugin     *plugin);
static void           time_out_lock_countdown_finish              (TimeOutCountdown  *countdown,
                                                                   TimeOutPlugin     *plugin);
static gboolean       time_out_reenable_skip                      (gpointer           user_data);
static gboolean       time_out_fade_in_step                       (gpointer           user_data);
static gboolean       time_out_hide_cancel_button                 (gpointer           user_data);
static gboolean       time_out_hide_postpone_button               (gpointer           user_data);
static void           time_out_start_screensaver                  (void);
static void           time_out_persist_runtime_state              (TimeOutPlugin     *time_out);



/* Register the plugin */
XFCE_PANEL_PLUGIN_REGISTER (time_out_construct);



/* Apply the global UI language by switching the process locale used by
 * gettext. 0 = follow system (restore LANG), 1 = English, 2 = 简体中文.
 * Newly created UI text (dialog, tooltips, notifications) then uses the
 * selected language. */
void
chronoguard_apply_ui_language (gint lang)
{
  const gchar *env_lang;
  static gchar *saved_language = NULL;
  static gboolean saved = FALSE;

  /* Remember the original LANGUAGE once, so "follow system" can restore it. */
  if (!saved)
    {
      const gchar *orig = g_getenv ("LANGUAGE");
      saved_language = orig != NULL ? g_strdup (orig) : NULL;
      saved = TRUE;
    }

  /* gettext gives the LANGUAGE environment variable priority over setlocale,
   * so it must be updated too (many desktops set LANGUAGE explicitly). */
  if (lang == 1)
    {
      setlocale (LC_ALL, "C");
      g_setenv ("LANGUAGE", "en_US:en", TRUE);
    }
  else if (lang == 2)
    {
      setlocale (LC_ALL, "zh_CN.UTF-8");
      g_setenv ("LANGUAGE", "zh_CN:zh", TRUE);
    }
  else
    {
      /* Follow system: restore the original LANGUAGE and locale */
      env_lang = g_getenv ("LC_ALL");
      if (env_lang == NULL || *env_lang == '\0')
        env_lang = g_getenv ("LANG");
      setlocale (LC_ALL, env_lang != NULL ? env_lang : "");
      if (saved_language != NULL)
        g_setenv ("LANGUAGE", saved_language, TRUE);
      else
        g_unsetenv ("LANGUAGE");
    }
}

/* Apply the saved language before any translatable widget is created, so
 * panel labels and the right-click menu also start in the right language. */
static void
chronoguard_apply_saved_ui_language (XfcePanelPlugin *plugin)
{
  XfceRc *rc;
  gchar  *filename;
  gint    lang = DEFAULT_UI_LANGUAGE;

  filename = xfce_panel_plugin_save_location (plugin, FALSE);
  if (filename != NULL)
    {
      rc = xfce_rc_simple_open (filename, TRUE);
      if (rc != NULL)
        {
          /* The language key lives at the top level; see time_out_save_settings()
           * for why the group pointer has to be cleared explicitly. */
          xfce_rc_set_group (rc, NULL);
          lang = xfce_rc_read_int_entry (rc, "chronoguard-ui-language", lang);
          xfce_rc_close (rc);
        }
      g_free (filename);
    }

  chronoguard_apply_ui_language (lang);
}

/* Format a wall-clock time (seconds from now) as HH:MM in the panel. */
static gchar *
time_out_format_clock_time (gint seconds_from_now)
{
  GDateTime *now;
  GDateTime *target;
  gchar     *text;

  now = g_date_time_new_now_local ();
  target = g_date_time_add_seconds (now, seconds_from_now);

  /* Use the 24h clock form the user configured in their locale where possible */
  text = g_date_time_format (target, "%H:%M");

  g_date_time_unref (target);
  g_date_time_unref (now);

  return text;
}

/* Set a label's text only when it actually changes. In clock mode the panel
 * text stays identical for a whole minute while the tick runs every second,
 * so comparing first avoids a pointless relayout each tick. */
static void
time_out_label_set_text_if_changed (GtkWidget  *label,
                                    const gchar *text)
{
  const gchar *current;

  if (label == NULL || text == NULL)
    return;

  current = gtk_label_get_text (GTK_LABEL (label));
  if (g_strcmp0 (current, text) != 0)
    gtk_label_set_text (GTK_LABEL (label), text);
}

/* Format a remaining time for the narrow panel label. Seconds are always
 * shown now: the old "display seconds" switch only affected the reminder and
 * confusingly left the break's sub-minute display inconsistent. The format is
 * always h:mm:ss -- even below an hour it reads "0:08:12" rather than "8:12" --
 * so both panel groups look the same and a 24 hour reminder never degenerates
 * into the unreadable "1439:39". */
static gchar *
time_out_format_panel_remaining (gint seconds_remaining)
{
  gint hours, minutes, secs;

  if (seconds_remaining < 0)
    seconds_remaining = 0;

  hours = seconds_remaining / 3600;
  minutes = (seconds_remaining % 3600) / 60;
  secs = seconds_remaining % 60;
  return g_strdup_printf ("%02d:%02d:%02d", hours, minutes, secs);
}

/* Write the break group's label for a given remaining time, honouring the
 * user's choice between a countdown and the clock time of the break. */
static void
time_out_update_panel_time_label (TimeOutPlugin *time_out,
                                  gint           seconds_remaining)
{
  if (time_out->time_label == NULL)
    return;

  if (time_out->break_countdown_mode)
    {
      gchar *text = time_out_format_panel_remaining (seconds_remaining);
      time_out_label_set_text_if_changed (time_out->time_label, text);
      g_free (text);
    }
  else
    {
      gchar *clock_text = time_out_format_clock_time (seconds_remaining);
      time_out_label_set_text_if_changed (time_out->time_label, clock_text);
      g_free (clock_text);
    }
}

/* Tooltips are per-widget in GTK, but the panel puts all four children (break
 * icon, break label, reminder icon, reminder label) in ONE event box. A tooltip
 * set on that box therefore covers the whole plugin, which is why hovering the
 * reminder used to show the break countdown. Each group now gets its own
 * tooltip, and the box keeps none so it cannot shadow them. */
static void
time_out_set_reminder_tooltip (TimeOutPlugin *time_out, const gchar *text)
{
  if (time_out->reminder_icon != NULL)
    gtk_widget_set_tooltip_text (time_out->reminder_icon, text);
  if (time_out->reminder_label != NULL)
    gtk_widget_set_tooltip_text (time_out->reminder_label, text);
}

/* Tooltip for the break group: its own countdown, never the reminder's. */
static void
time_out_set_break_tooltip (TimeOutPlugin *time_out, const gchar *text)
{
  if (time_out->panel_icon != NULL)
    gtk_widget_set_tooltip_text (time_out->panel_icon, text);
  if (time_out->time_label != NULL)
    gtk_widget_set_tooltip_text (time_out->time_label, text);
}

/* Refresh the panel's "next reminder" icon+label from the alarm engine. */
static void
time_out_refresh_reminder_display (TimeOutPlugin *time_out)
{
  ChronoGuardAlarm *alarm;
  gint remaining;

  if (time_out->reminder_label == NULL)
    return;

  if (!time_out->display_reminder)
    {
      gtk_label_set_text (GTK_LABEL (time_out->reminder_label), "");
      time_out_set_reminder_tooltip (time_out, NULL);
      return;
    }

  alarm = chronoguard_alarm_engine_get_next_active (time_out->alarm_engine);
  if (alarm == NULL || (remaining = chronoguard_alarm_get_remaining (alarm)) < 0)
    {
      /* No reminder configured/running yet: keep the group visible with a
       * neutral placeholder instead of an empty label. In clock mode a zero
       * countdown would be wrong, so show a dash placeholder there. */
      gtk_label_set_text (GTK_LABEL (time_out->reminder_label),
                          time_out->reminder_countdown_mode ? "0:00:00" : "--:--");
      time_out_set_reminder_tooltip (time_out, NULL);
      return;
    }

  if (!time_out->reminder_countdown_mode)
    {
      /* Show the target clock time instead of the remaining seconds. */
      gchar *clock_text = time_out_format_clock_time (remaining);
      time_out_label_set_text_if_changed (time_out->reminder_label, clock_text);
      g_free (clock_text);
    }
  else
    {
      gchar *text = time_out_format_panel_remaining (remaining);
      time_out_label_set_text_if_changed (time_out->reminder_label, text);
      g_free (text);
    }

  /* The reminder group describes itself in its tooltip. It used to inherit the
   * break group's tooltip from the shared event box, so hovering over the
   * reminder showed the break countdown. */
  {
    /* The tooltip follows the same mode as the label: in clock mode it names
     * the time of day ("Lunch - 13:00"), otherwise the remaining time
     * ("Lunch - 0:25:10 left"). Showing a countdown under a label that reads
     * "13:00" would contradict what is on screen. */
    gchar *hint;

    if (time_out->reminder_countdown_mode)
      {
        gchar *left = time_out_format_panel_remaining (remaining);
        hint = g_strdup_printf (_("%s - %s left"),
                                chronoguard_alarm_get_name (alarm), left);
        g_free (left);
      }
    else
      {
        gchar *clock_text = time_out_format_clock_time (remaining);
        hint = g_strdup_printf ("%s - %s",
                                chronoguard_alarm_get_name (alarm), clock_text);
        g_free (clock_text);
      }

    time_out_set_reminder_tooltip (time_out, hint);
    g_free (hint);
  }
}

/* One-second tick that keeps the reminder countdown up to date. It runs for the
 * whole lifetime of the plugin: an alarm can be started from the panel menu, the
 * configuration dialog or a chained "then start" link, so a tick that removed
 * itself whenever no alarm happened to be running would never come back and the
 * panel would silently stop counting. Refreshing is cheap - the label text is
 * only reassigned when it actually changes. */
static gboolean
time_out_reminder_update_tick (gpointer user_data)
{
  TimeOutPlugin *time_out = user_data;

  if (G_UNLIKELY (time_out->reminder_label == NULL))
    return G_SOURCE_CONTINUE;

  time_out_refresh_reminder_display (time_out);
  return G_SOURCE_CONTINUE;
}

static TimeOutPlugin*
time_out_new (XfcePanelPlugin *plugin)
{
  TimeOutPlugin *time_out;
  GtkOrientation orientation;

  /* Allocate memory for the plugin structure */
  time_out = g_slice_new0 (TimeOutPlugin);

  /* Store pointer to the plugin */
  time_out->plugin = plugin;

  /* Enhanced settings defaults (overridden by load_settings) */
  time_out->idle_detection = DEFAULT_IDLE_DETECTION;
  time_out->idle_threshold_seconds = DEFAULT_IDLE_THRESHOLD_SECONDS;
  time_out->focus_detection = TRUE;
  time_out->focus_detect_fullscreen = TRUE;
  time_out->focus_detect_apps = TRUE;
  time_out->focus_detect_screen_lock = TRUE;
  time_out->focus_app_list = NULL;
  time_out->prebreak_seconds = DEFAULT_PREBREAK_SECONDS;
  time_out->strict_mode = DEFAULT_STRICT_MODE;
  time_out->break_action = DEFAULT_BREAK_ACTION;
  time_out->break_image_path = NULL;
  time_out->skip_disable_seconds = DEFAULT_SKIP_DISABLE_SECONDS;
  time_out->fade_in = DEFAULT_FADE_IN;
  time_out->fade_in_duration_ms = DEFAULT_FADE_IN_DURATION_MS;
  time_out->random_messages = DEFAULT_RANDOM_MESSAGES;
  time_out->persist_state = DEFAULT_PERSIST_STATE;
  time_out->allow_cancel = DEFAULT_ALLOW_CANCEL;
  time_out->cancel_window_seconds = DEFAULT_CANCEL_WINDOW_SECONDS;
  time_out->postpone_window_seconds = DEFAULT_POSTPONE_WINDOW_SECONDS;
  time_out->break_window_language = DEFAULT_BREAK_WINDOW_LANGUAGE;
  time_out->ui_language = DEFAULT_UI_LANGUAGE;
  time_out->display_reminder = DEFAULT_DISPLAY_REMINDER;
  time_out->break_countdown_mode = DEFAULT_BREAK_COUNTDOWN_MODE;
  time_out->reminder_countdown_mode = DEFAULT_REMINDER_COUNTDOWN_MODE;
  time_out->resume_screensaver = DEFAULT_RESUME_SCREENSAVER;
  time_out->resume_idle_seconds = DEFAULT_RESUME_IDLE_SECONDS;
  time_out->alarm_engine = chronoguard_alarm_engine_new ();
  time_out->reminder_update_id = 0;
  time_out->reminder_icon = NULL;
  time_out->reminder_label = NULL;
  time_out->pause_reasons = 0;
  time_out->countdown_paused_by_us = FALSE;
  time_out->prebreak_notified = FALSE;
  time_out->prebreak_timeout_id = 0;
  time_out->skip_disable_timeout_id = 0;
  time_out->fade_in_timeout_id = 0;
  time_out->fade_in_elapsed_ms = 0;
  time_out->cancel_window_timeout_id = 0;
  time_out->postpone_window_timeout_id = 0;
  time_out->prebreak_window = NULL;

  /* Create lock screen */
  time_out->lock_screen = time_out_lock_screen_new ();

  /* Connect to 'postpone' signal of the lock screen */
  g_signal_connect (G_OBJECT (time_out->lock_screen), "postpone", G_CALLBACK (time_out_postpone), time_out);

  /* Connect to 'lock' signal of the lock screen */
  g_signal_connect (G_OBJECT (time_out->lock_screen), "lock", G_CALLBACK (time_out_lock), time_out);

  /* Connect to 'resume' signal of the lock screen */
  g_signal_connect (G_OBJECT (time_out->lock_screen), "resume", G_CALLBACK (time_out_resume), time_out);

  /* Connect to 'cancel' signal of the lock screen */
  g_signal_connect (G_OBJECT (time_out->lock_screen), "cancel", G_CALLBACK (time_out_cancel), time_out);

  /* Create countdowns */
  time_out->break_countdown = time_out_countdown_new ();
  time_out->lock_countdown = time_out_countdown_new ();

  /* Connect to break countdown signals */
  g_signal_connect (G_OBJECT (time_out->break_countdown), "update", G_CALLBACK (time_out_break_countdown_update), time_out);
  g_signal_connect (G_OBJECT (time_out->break_countdown), "finish", G_CALLBACK (time_out_break_countdown_finish), time_out);

  /* Connect to lock countdown signals */
  g_signal_connect (G_OBJECT (time_out->lock_countdown), "update", G_CALLBACK (time_out_lock_countdown_update), time_out);
  g_signal_connect (G_OBJECT (time_out->lock_countdown), "finish", G_CALLBACK (time_out_lock_countdown_finish), time_out);

  /* Get the current orientation */
  if (xfce_panel_plugin_get_mode (plugin) == XFCE_PANEL_PLUGIN_MODE_HORIZONTAL)
    orientation = GTK_ORIENTATION_HORIZONTAL;
  else
    orientation = GTK_ORIENTATION_VERTICAL;

  /* Create event box to catch user events */
  time_out->ebox = gtk_event_box_new ();
  gtk_event_box_set_visible_window(GTK_EVENT_BOX(time_out->ebox), FALSE);
  gtk_widget_show (time_out->ebox);

  /* Create flexible box which can do both, horizontal and vertical layout */
  time_out->hvbox = gtk_box_new (orientation, 2);
  gtk_container_add (GTK_CONTAINER (time_out->ebox), time_out->hvbox);
  gtk_widget_show (time_out->hvbox);

  /* Create break-time icon: a coffee cup conveys "time for a break". */
  time_out->panel_icon = gtk_image_new_from_icon_name ("chronoguard-break", GTK_ICON_SIZE_DIALOG);
  gtk_image_set_pixel_size (GTK_IMAGE (time_out->panel_icon), xfce_panel_plugin_get_icon_size (time_out->plugin));
  gtk_box_pack_start (GTK_BOX (time_out->hvbox), time_out->panel_icon, TRUE, TRUE, 0);
  gtk_widget_show (time_out->panel_icon);

  /* Create label for displaying the remaining time until the next break */
  time_out->time_label = gtk_label_new (_("Inactive"));
  gtk_label_set_xalign (GTK_LABEL (time_out->time_label), 0.5);
  gtk_label_set_yalign (GTK_LABEL (time_out->time_label), 0.5);
  gtk_box_pack_start (GTK_BOX (time_out->hvbox), time_out->time_label, TRUE, TRUE, 0);
  gtk_widget_show (time_out->time_label);

  /* Create the next-reminder icon (same eye icon) + countdown label */
  /* Use a distinct clock/alarm icon so the reminder group is visually
   * separable from the break-time (eye) icon next to it. */
  time_out->reminder_icon = gtk_image_new_from_icon_name ("appointment-new", GTK_ICON_SIZE_DIALOG);
  gtk_image_set_pixel_size (GTK_IMAGE (time_out->reminder_icon),
                            xfce_panel_plugin_get_icon_size (time_out->plugin));
  gtk_box_pack_start (GTK_BOX (time_out->hvbox), time_out->reminder_icon, TRUE, TRUE, 0);
  gtk_widget_set_no_show_all (time_out->reminder_icon, TRUE);

  time_out->reminder_label = gtk_label_new ("");
  gtk_label_set_xalign (GTK_LABEL (time_out->reminder_label), 0.5);
  gtk_label_set_yalign (GTK_LABEL (time_out->reminder_label), 0.5);
  gtk_box_pack_start (GTK_BOX (time_out->hvbox), time_out->reminder_label, TRUE, TRUE, 0);
  gtk_widget_set_no_show_all (time_out->reminder_label, TRUE);
  gtk_widget_set_visible (time_out->reminder_icon, time_out->display_reminder);
  gtk_widget_set_visible (time_out->reminder_label, time_out->display_reminder);

  return time_out;
}



static void
time_out_free (XfcePanelPlugin *plugin,
               TimeOutPlugin   *time_out)
{
  /* Cancel any pending pre-break notice */
  time_out_dismiss_prebreak (time_out);

  /* Persist the current countdown state if requested */
  time_out_persist_runtime_state (time_out);

  /* Cancel pending skip-disable / fade-in timers */
  if (time_out->skip_disable_timeout_id != 0)
    g_source_remove (time_out->skip_disable_timeout_id);
  if (time_out->fade_in_timeout_id != 0)
    g_source_remove (time_out->fade_in_timeout_id);
  if (time_out->cancel_window_timeout_id != 0)
    g_source_remove (time_out->cancel_window_timeout_id);
  if (time_out->postpone_window_timeout_id != 0)
    g_source_remove (time_out->postpone_window_timeout_id);
  if (time_out->reminder_update_id != 0)
    g_source_remove (time_out->reminder_update_id);

  /* Free the alarm engine */
  if (time_out->alarm_engine != NULL)
    chronoguard_alarm_engine_free (time_out->alarm_engine);

  /* Stop the countdowns */
  g_object_unref (time_out->break_countdown);
  g_object_unref (time_out->lock_countdown);

  /* Destroy lock screen */
  g_object_unref (time_out->lock_screen);

  /* Close the X11 display used for idle / focus detection */
  time_out_idle_shutdown ();
  chronoguard_focus_shutdown ();

  /* Free enhanced settings */
  g_free (time_out->break_image_path);
  g_free (time_out->focus_app_list);

  /* Destroy the plugin widgets */
  gtk_widget_destroy (time_out->hvbox);

  /* Free the plugin structure */
  g_slice_free (TimeOutPlugin, time_out);
}



static void
time_out_construct (XfcePanelPlugin *plugin)
{
  TimeOutPlugin *time_out;
  GtkWidget     *menu_item;

  /* Setup translation domain */
  xfce_textdomain (GETTEXT_PACKAGE, PACKAGE_LOCALE_DIR, "UTF-8");

  /* Apply the saved global language before creating any translatable UI. */
  chronoguard_apply_saved_ui_language (plugin);

  /* Create the plugin */
  time_out = time_out_new (plugin);

  /* Load the settings */
  time_out_load_settings (time_out);

  /* Let the reminder engine ask us whether the screen is busy at fire time,
   * so notifications can go to the notification area during a presentation. */
  chronoguard_alarm_engine_set_busy_check (time_out->alarm_engine,
                                           time_out_is_screen_busy, time_out);

  /* Apply the display switches after loading. The reminder group combines its
   * own switch with the global icon/time ones, so all three must be honoured
   * here or a saved "time hidden" setting would come back visible. */
  gtk_widget_set_visible (time_out->time_label, time_out->display_time);
  if (time_out->panel_icon != NULL)
    gtk_widget_set_visible (time_out->panel_icon, time_out->display_icon);
  if (time_out->reminder_icon != NULL)
    gtk_widget_set_visible (time_out->reminder_icon,
                            time_out->display_reminder && time_out->display_icon);
  if (time_out->reminder_label != NULL)
    gtk_widget_set_visible (time_out->reminder_label,
                            time_out->display_reminder && time_out->display_time);

  /* Add the event box to the panel */
  gtk_container_add (GTK_CONTAINER (plugin), time_out->ebox);

  /* Create menu item for adding a timed reminder */
  menu_item = time_out->menu_add_reminder =
      gtk_menu_item_new_with_label (_("Add reminder..."));
  xfce_panel_plugin_menu_insert_item (plugin, GTK_MENU_ITEM (menu_item));
  gtk_widget_show (GTK_WIDGET (menu_item));
  g_signal_connect (G_OBJECT (menu_item), "activate", G_CALLBACK (time_out_add_reminder), time_out);

  /* Create menu item for taking an instant break */
  menu_item = time_out->menu_take_break =
      gtk_menu_item_new_with_label (_("Take a break"));
  xfce_panel_plugin_menu_insert_item (plugin, GTK_MENU_ITEM (menu_item));
  gtk_widget_show (GTK_WIDGET (menu_item));

  /* Connect to the menu item to react on break requests */
  g_signal_connect (G_OBJECT (menu_item), "activate", G_CALLBACK (time_out_take_break), time_out);

  /* Create menu item for resetting the timer */
  menu_item = time_out->menu_reset_timer =
      gtk_menu_item_new_with_label (_("Reset timer"));
  xfce_panel_plugin_menu_insert_item (plugin, GTK_MENU_ITEM (menu_item));
  gtk_widget_show (GTK_WIDGET (menu_item));

  /* Connect to the menu item to react on reset requests */
  g_signal_connect (G_OBJECT (menu_item), "activate", G_CALLBACK (time_out_reset_timer), time_out);

  /* Create menu item for enabling/disabling the countdown */
  menu_item = time_out->menu_enabled =
      gtk_check_menu_item_new_with_label (_("Enabled"));
  xfce_panel_plugin_menu_insert_item (plugin, GTK_MENU_ITEM (menu_item));
  gtk_widget_show (GTK_WIDGET (menu_item));

  /* Connect to the check menu item to react on toggle events */
  g_signal_connect (G_OBJECT (menu_item), "toggled", G_CALLBACK (time_out_enabled_toggled), time_out);

  /* Set enabled state according to the settings */
  gtk_check_menu_item_set_active (GTK_CHECK_MENU_ITEM (menu_item), time_out->enabled);

  /* Connect plugin signals */
  g_signal_connect (G_OBJECT (plugin), "free-data", G_CALLBACK (time_out_free), time_out);
  g_signal_connect (G_OBJECT (plugin), "size-changed", G_CALLBACK (time_out_size_changed), time_out);
  g_signal_connect (G_OBJECT (plugin), "configure-plugin", G_CALLBACK (time_out_configure), time_out);
  /* The panel asks the plugin to save before it writes its own layout (logout,
   * "save session", a panel restart from the settings dialog). Without this
   * handler those events dropped every setting that had not been saved by a
   * settings handler already, which is how a whole configuration could vanish. */
  g_signal_connect (G_OBJECT (plugin), "save", G_CALLBACK (time_out_save_cb), time_out);
  g_signal_connect (G_OBJECT (plugin), "mode-changed", G_CALLBACK (time_out_mode_changed), time_out);
  g_signal_connect (G_OBJECT (plugin), "about", G_CALLBACK (time_out_about), NULL);

  /* Display the configure menu item */
  xfce_panel_plugin_menu_show_configure (plugin);

  /* Display the about menu item */
  xfce_panel_plugin_menu_show_about (plugin);

  /* Start break countdown if the plugin is active. If state persistence is
   * enabled and a saved running countdown exists, restore its position. */
  if (G_LIKELY (time_out->enabled))
    {
      gint    restored = 0;
      gboolean was_running = FALSE;

      if (time_out->persist_state)
        {
          XfceRc *rc;
          gchar  *filename = xfce_panel_plugin_save_location (plugin, FALSE);
          if (G_LIKELY (filename != NULL))
            {
              rc = xfce_rc_simple_open (filename, TRUE);
              if (G_LIKELY (rc != NULL))
                {
                  xfce_rc_set_group (rc, NULL);
                  restored = xfce_rc_read_int_entry (rc, "chronoguard-state-remaining-seconds", 0);
                  was_running = xfce_rc_read_bool_entry (rc, "chronoguard-state-running", FALSE);
                  xfce_rc_close (rc);
                }
              g_free (filename);
            }
        }

      if (was_running && restored > 0)
        time_out_start_break_countdown (time_out, restored);
      else
        time_out_start_break_countdown (time_out, time_out->break_countdown_seconds);
    }

  /* Poll idle time once per second to pause the timer while the user is away.
   * Always install the source so that toggling the option at runtime works;
   * the callback itself is a cheap no-op when the feature is off. */
  g_timeout_add_seconds (1, time_out_check_idle, time_out);

  /* Start all reminders flagged "auto start" and install the panel reminder
   * refresh tick. The tick stays installed for the lifetime of the plugin, so
   * an alarm started later from the dialog or the menu is picked up at once. */
  chronoguard_alarm_engine_start_auto (time_out->alarm_engine);
  if (time_out->reminder_update_id == 0)
    {
      time_out->reminder_update_id = g_timeout_add (1000,
                                                    time_out_reminder_update_tick,
                                                    time_out);
    }
  time_out_refresh_reminder_display (time_out);
}



static void
time_out_add_reminder (GtkMenuItem   *menu_item,
                       TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);

  chronoguard_alarm_ui_add (NULL, time_out->alarm_engine);
  time_out_save_settings (time_out);

  if (time_out->reminder_update_id == 0)
    time_out->reminder_update_id = g_timeout_add (1000,
                                                  time_out_reminder_update_tick,
                                                  time_out);
  time_out_refresh_reminder_display (time_out);
  (void) menu_item;
}

static void 
time_out_take_break (GtkMenuItem   *menu_item,
                     TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_MENU_ITEM (menu_item));
  g_return_if_fail (time_out != NULL);

  /* Stop break countdown */
  time_out_stop_break_countdown (time_out);

  /* Start lock countdown */
  time_out_start_lock_countdown (time_out);
}



static void 
time_out_enabled_toggled (GtkCheckMenuItem *menu_item,
                          TimeOutPlugin    *time_out)
{
  g_return_if_fail (GTK_IS_CHECK_MENU_ITEM (menu_item));
  g_return_if_fail (time_out != NULL);

  /* Set enabled state */
  time_out->enabled = gtk_check_menu_item_get_active (menu_item);

  if (time_out->enabled) 
    {
      /* Start/continue the break countdown */
      time_out_start_break_countdown (time_out, time_out->break_countdown_seconds);
    }
  else
    {
      /* Dismiss a pending pre-break notice so a paused plugin cannot leave a
       * floating "about to start" window behind. */
      time_out_dismiss_prebreak (time_out);
      time_out->prebreak_notified = FALSE;

      /* Update tooltips */
      time_out_set_break_tooltip (time_out, _("Paused"));
      /* Pause break countdown */
      time_out_countdown_pause (time_out->break_countdown);
    }

  /* Save plugin configuration */
  time_out_save_settings (time_out);
}

static void 
time_out_reset_timer(GtkMenuItem *menu_item,
                    TimeOutPlugin    *time_out)
{
  g_return_if_fail (GTK_IS_MENU_ITEM (menu_item));
  g_return_if_fail (time_out != NULL);

  /* Dismiss any pending pre-break notice and give this round a fresh one */
  time_out_dismiss_prebreak (time_out);
  time_out->prebreak_notified = FALSE;

  time_out_countdown_stop (time_out->break_countdown);
  time_out_countdown_start (time_out->break_countdown, time_out->break_countdown_seconds);
  /* if we're not enabled, we need to update the timer */
  if(!time_out->enabled)
  {
      time_out_break_countdown_update(time_out->break_countdown, time_out->break_countdown_seconds, time_out);
      /* keep it paused, however */
      time_out_countdown_pause (time_out->break_countdown);
  }
}

static gboolean
time_out_size_changed (XfcePanelPlugin *plugin,
                       gint             size,
                       TimeOutPlugin   *time_out)
{
  g_return_val_if_fail (plugin != NULL, FALSE);
  g_return_val_if_fail (time_out != NULL, FALSE);

  /* Update icon size */
  gtk_image_set_pixel_size (GTK_IMAGE (time_out->panel_icon),
			    xfce_panel_plugin_get_icon_size(time_out->plugin));

  /* Update widget size */
  if (xfce_panel_plugin_get_mode (plugin) == XFCE_PANEL_PLUGIN_MODE_HORIZONTAL)
    gtk_widget_set_size_request (GTK_WIDGET (plugin), -1, size);
  else
    gtk_widget_set_size_request (GTK_WIDGET (plugin), size, -1);

  /* We handled the orientation */
  return TRUE;
}



static void
time_out_mode_changed (XfcePanelPlugin     *plugin,
                       XfcePanelPluginMode  mode,
                       TimeOutPlugin       *time_out)
{
  g_return_if_fail (plugin != NULL);
  g_return_if_fail (time_out != NULL);

  /* Apply orientation to hvbox */
  gtk_orientable_set_orientation (GTK_ORIENTABLE(time_out->hvbox),
                                  mode == XFCE_PANEL_PLUGIN_MODE_HORIZONTAL ?
                                    GTK_ORIENTATION_HORIZONTAL :
                                    GTK_ORIENTATION_VERTICAL);
}

static void
time_out_about (XfcePanelPlugin *plugin)
{
  static const gchar *authors[] =
  {
    "Jannis Pohlmann <jannis@xfce.org>",
    "Florian Rivoal <frivoal@xfce.org>",
    NULL
  };

#if LIBXFCE4PANEL_CHECK_VERSION(4, 21, 4)
  xfce_panel_gtk_show_about_dialog (
#else
  gtk_show_about_dialog (NULL,
#endif
                         "authors", authors,
                         "comments", _("Xfce Panel plugin for taking a break from computer work every now and then."),
                         "destroy-with-parent", TRUE,
                         "logo-icon-name", "chronoguard",
                         "program-name", PACKAGE_NAME,
                         "version", VERSION_FULL,
                         "translator-credits", _("translator-credits"),
                         "license", XFCE_LICENSE_GPL,
                         "website", "https://docs.xfce.org/panel-plugins/chronoguard",
                         "copyright", "Copyright \302\251 2007-" COPYRIGHT_YEAR " The Xfce development team",
                         NULL);
}

/* Wrap a tab page in a scrolled window whose minimum height is small, so that
 * a tall page (e.g. timed reminders) does not force the whole preferences
 * dialog to grow.  The dialog can then be resized freely and tall pages simply
 * scroll internally. */
static GtkWidget*
time_out_wrap_tab (GtkWidget *page)
{
  GtkWidget *sw = gtk_scrolled_window_new (NULL, NULL);

  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (sw),
                                  GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_min_content_height (GTK_SCROLLED_WINDOW (sw), 260);
  gtk_container_add (GTK_CONTAINER (sw), page);
  gtk_widget_show (sw);

  return sw;
}

static void
time_out_configure (XfcePanelPlugin *plugin,
                    TimeOutPlugin   *time_out)
{
  GtkWidget *dialog;
  GtkWidget *notebook;
  GtkWidget *page;
  GtkWidget *framebox;
  GtkWidget *bin;
  GtkWidget *grid;
  GtkWidget *vbox;
  GtkWidget *label;
  GtkWidget *spin;
  GtkWidget *combo;
  GtkWidget *checkbutton;
  GtkWidget *filebutton;
  GtkWidget *sep;
  GtkWidget *entry;
  GtkWidget *resume_check;
  GtkWidget *resume_label;

  g_return_if_fail (plugin != NULL);
  g_return_if_fail (time_out != NULL);

  if (time_out->settings_dialog != NULL)
    {
      gtk_window_present (GTK_WINDOW (time_out->settings_dialog));
      return;
    }

  /* Pause break timer for the time we're configuring */
  if (G_LIKELY (time_out_countdown_get_running (time_out->break_countdown)))
    time_out_countdown_pause (time_out->break_countdown);

  /* Create properties dialog */
  time_out->settings_dialog = dialog = xfce_titled_dialog_new_with_mixed_buttons (_("ChronoGuard"),
    NULL, GTK_DIALOG_DESTROY_WITH_PARENT,
    "window-close", _("_Close"), GTK_RESPONSE_OK,
    NULL);
  g_object_add_weak_pointer (G_OBJECT (time_out->settings_dialog), (gpointer *) &time_out->settings_dialog);

  g_object_set_data (G_OBJECT (plugin), "dialog", dialog);
  g_signal_connect (dialog, "response", G_CALLBACK (time_out_end_configure), time_out);

  gtk_window_set_icon_name (GTK_WINDOW (dialog), "chronoguard");
  gtk_window_set_position (GTK_WINDOW (dialog), GTK_WIN_POS_CENTER);
  gtk_window_set_default_size (GTK_WINDOW (dialog), 560, 480);

  notebook = gtk_notebook_new ();
  gtk_notebook_set_tab_pos (GTK_NOTEBOOK (notebook), GTK_POS_TOP);
  gtk_container_set_border_width (GTK_CONTAINER (notebook), 6);
  gtk_box_pack_start (GTK_BOX (gtk_dialog_get_content_area (GTK_DIALOG (dialog))), notebook, TRUE, TRUE, 0);
  g_object_set_data (G_OBJECT (dialog), "settings-notebook", notebook);
  gtk_widget_show (notebook);

  /* ============================================================
   * Tab 1: Display (Appearance) + global language + reminder switch
   * ============================================================ */
  page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_container_set_border_width (GTK_CONTAINER (page), 6);
  gtk_notebook_append_page (GTK_NOTEBOOK (notebook), time_out_wrap_tab (page), gtk_label_new (_("Display")));
  gtk_widget_show (page);

  /* Appearance frame */
  framebox = xfce_gtk_frame_box_new (_("Appearance"), &bin);
  gtk_container_set_border_width (GTK_CONTAINER (framebox), 6);
  gtk_box_pack_start (GTK_BOX (page), framebox, FALSE, TRUE, 0);
  gtk_widget_show (framebox);

  vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_container_add (GTK_CONTAINER (bin), vbox);
  gtk_widget_show (vbox);

  label = gtk_label_new (_("Note: Icon and time cannot be hidden simultaneously."));
  gtk_widget_set_halign (label, GTK_ALIGN_START);
  gtk_container_add (GTK_CONTAINER (vbox), label);
  gtk_widget_show (label);

  checkbutton = gtk_check_button_new_with_label (_("Display icon"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->display_icon);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_display_icon_toggled), time_out);
  gtk_container_add (GTK_CONTAINER (vbox), checkbutton);
  gtk_widget_show (checkbutton);

  /* One switch for the panel's time text. Checked = h:mm:ss with seconds
   * always shown; unchecked = the group shows only its icon. */
  checkbutton = gtk_check_button_new_with_label (_("Display time"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->display_time);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_display_time_toggled), time_out);
  gtk_container_add (GTK_CONTAINER (vbox), checkbutton);
  gtk_widget_show (checkbutton);

  sep = gtk_separator_new (GTK_ORIENTATION_HORIZONTAL);
  gtk_box_pack_start (GTK_BOX (page), sep, FALSE, TRUE, 0);
  gtk_widget_show (sep);

  /* Global language frame */
  framebox = xfce_gtk_frame_box_new (_("Language"), &bin);
  gtk_container_set_border_width (GTK_CONTAINER (framebox), 6);
  gtk_box_pack_start (GTK_BOX (page), framebox, FALSE, TRUE, 0);
  gtk_widget_show (framebox);

  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
  gtk_container_add (GTK_CONTAINER (bin), grid);
  gtk_widget_show (grid);

  label = gtk_label_new (_("Interface language:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 0, 1, 1);
  gtk_widget_show (label);
  combo = gtk_combo_box_text_new ();
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo), _("Follow system language"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo), _("English"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo), _("Simplified Chinese"));
  gtk_combo_box_set_active (GTK_COMBO_BOX (combo), time_out->ui_language);
  g_signal_connect (combo, "changed", G_CALLBACK (time_out_ui_language_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), combo, 1, 0, 1, 1);
  gtk_widget_set_hexpand (combo, TRUE);
  gtk_widget_show (combo);

  /* The break window has its own language: it is shown on top of everything
   * during a break, so it may need a different language than the UI. */
  label = gtk_label_new (_("Break window language:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 1, 1, 1);
  gtk_widget_show (label);
  combo = gtk_combo_box_text_new ();
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo), _("Follow system language"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo), _("English"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo), _("Simplified Chinese"));
  if (time_out->break_window_language < 0 ||
      time_out->break_window_language > TIME_OUT_LANG_ZH)
    time_out->break_window_language = TIME_OUT_LANG_AUTO;
  gtk_combo_box_set_active (GTK_COMBO_BOX (combo), time_out->break_window_language);
  g_signal_connect (combo, "changed", G_CALLBACK (time_out_break_window_language_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), combo, 1, 1, 1, 1);
  gtk_widget_set_hexpand (combo, TRUE);
  gtk_widget_show (combo);

  sep = gtk_separator_new (GTK_ORIENTATION_HORIZONTAL);
  gtk_box_pack_start (GTK_BOX (page), sep, FALSE, TRUE, 0);
  gtk_widget_show (sep);

  /* Panel time display: one switch per group. Checked = countdown,
   unchecked = the clock time at which the event happens. */
  framebox = xfce_gtk_frame_box_new (_("Panel time display"), &bin);
  gtk_container_set_border_width (GTK_CONTAINER (framebox), 6);
  gtk_box_pack_start (GTK_BOX (page), framebox, FALSE, TRUE, 0);
  gtk_widget_show (framebox);

  vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_container_add (GTK_CONTAINER (bin), vbox);
  gtk_widget_show (vbox);

  checkbutton = gtk_check_button_new_with_label (
      _("Show the break time as a countdown"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->break_countdown_mode);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_break_countdown_mode_toggled), time_out);
  gtk_container_add (GTK_CONTAINER (vbox), checkbutton);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (
      _("Show the reminder time as a countdown"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->reminder_countdown_mode);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_reminder_countdown_mode_toggled), time_out);
  gtk_container_add (GTK_CONTAINER (vbox), checkbutton);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (
      _("Show the next reminder in the panel"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->display_reminder);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_display_reminder_toggled), time_out);
  gtk_container_add (GTK_CONTAINER (vbox), checkbutton);
  gtk_widget_show (checkbutton);

  /* ============================================================
   * Tab 2: Eye protection (time settings + behaviour + smart breaks)
   * ============================================================ */
  page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_container_set_border_width (GTK_CONTAINER (page), 6);
  gtk_notebook_append_page (GTK_NOTEBOOK (notebook), time_out_wrap_tab (page), gtk_label_new (_("Eye protection")));
  gtk_widget_show (page);

  /* --- Time settings --- */
  framebox = xfce_gtk_frame_box_new (_("Time settings"), &bin);
  gtk_container_set_border_width (GTK_CONTAINER (framebox), 6);
  gtk_box_pack_start (GTK_BOX (page), framebox, FALSE, TRUE, 0);
  gtk_widget_show (framebox);

  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
  gtk_container_add (GTK_CONTAINER (bin), grid);
  gtk_widget_show (grid);

  label = gtk_label_new (_("Minutes"));
  gtk_label_set_yalign (GTK_LABEL (label), 0.5);
  gtk_grid_attach (GTK_GRID (grid), label, 1, 0, 1, 1);
  gtk_widget_show (label);
  label = gtk_label_new (_("Seconds"));
  gtk_label_set_yalign (GTK_LABEL (label), 0.5);
  gtk_grid_attach (GTK_GRID (grid), label, 2, 0, 1, 1);
  gtk_widget_show (label);

  label = gtk_label_new (_("Time between breaks:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 1, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (1, 24 * 60, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->break_countdown_seconds / 60);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 1, 1, 1);
  gtk_widget_set_hexpand (spin, TRUE);
  gtk_widget_show (spin);
  g_object_set_data (G_OBJECT (plugin), "break-countdown-minutes-spin", spin);
  spin = gtk_spin_button_new_with_range (0, 59, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->break_countdown_seconds % 60);
  gtk_grid_attach (GTK_GRID (grid), spin, 2, 1, 1, 1);
  gtk_widget_set_hexpand (spin, TRUE);
  gtk_widget_show (spin);
  g_object_set_data (G_OBJECT (plugin), "break-countdown-seconds-spin", spin);

  label = gtk_label_new (_("Break length:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 2, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (0, 24 * 60, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->lock_countdown_seconds / 60);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_lock_countdown_minutes_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 2, 1, 1);
  gtk_widget_set_hexpand (spin, TRUE);
  gtk_widget_show (spin);
  spin = gtk_spin_button_new_with_range (0, 59, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->lock_countdown_seconds % 60);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_lock_countdown_seconds_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 2, 2, 1, 1);
  gtk_widget_set_hexpand (spin, TRUE);
  gtk_widget_show (spin);

  label = gtk_label_new (_("Postpone length:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 3, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (0, 24 * 60, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->postpone_countdown_seconds / 60);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_postpone_countdown_minutes_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 3, 1, 1);
  gtk_widget_set_hexpand (spin, TRUE);
  gtk_widget_show (spin);
  spin = gtk_spin_button_new_with_range (0, 59, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->postpone_countdown_seconds % 60);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_postpone_countdown_seconds_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 2, 3, 1, 1);
  gtk_widget_set_hexpand (spin, TRUE);
  gtk_widget_show (spin);

  /* --- Behaviour --- */
  framebox = xfce_gtk_frame_box_new (_("Behaviour"), &bin);
  gtk_container_set_border_width (GTK_CONTAINER (framebox), 6);
  gtk_box_pack_start (GTK_BOX (page), framebox, FALSE, TRUE, 0);
  gtk_widget_show (framebox);

  vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_container_add (GTK_CONTAINER (bin), vbox);
  gtk_widget_show (vbox);

  checkbutton = gtk_check_button_new_with_label (_("Allow postpone"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->allow_postpone);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_allow_postpone_toggled), time_out);
  gtk_container_add (GTK_CONTAINER (vbox), checkbutton);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (_("Allow cancel break"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->allow_cancel);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_allow_cancel_toggled), time_out);
  gtk_container_add (GTK_CONTAINER (vbox), checkbutton);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (_("Resume automatically"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->auto_resume);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_auto_resume_toggled), time_out);
  gtk_container_add (GTK_CONTAINER (vbox), checkbutton);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (_("Strict mode (no postpone or skip)"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->strict_mode);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_strict_mode_toggled), time_out);
  gtk_container_add (GTK_CONTAINER (vbox), checkbutton);
  gtk_widget_show (checkbutton);

  /* --- Smart breaks (eye-protection logic) --- */
  framebox = xfce_gtk_frame_box_new (_("Smart breaks"), &bin);
  gtk_container_set_border_width (GTK_CONTAINER (framebox), 6);
  gtk_box_pack_start (GTK_BOX (page), framebox, FALSE, TRUE, 0);
  gtk_widget_show (framebox);

  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
  gtk_container_add (GTK_CONTAINER (bin), grid);
  gtk_widget_show (grid);

  checkbutton = gtk_check_button_new_with_label (_("Pause timer when idle"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->idle_detection);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_idle_detection_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 0, 2, 1);
  gtk_widget_show (checkbutton);
  g_object_set_data (G_OBJECT (plugin), "idle-detection-check", checkbutton);

  label = gtk_label_new (_("Idle threshold (minutes):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 1, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (1, 24 * 60, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->idle_threshold_seconds / 60);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_idle_threshold_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 1, 1, 1);
  gtk_widget_set_hexpand (spin, TRUE);
  gtk_widget_show (spin);

  label = gtk_label_new (_("Notice before break (seconds, 0 = off):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 2, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (0, 600, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->prebreak_seconds);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_prebreak_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 2, 1, 1);
  gtk_widget_set_hexpand (spin, TRUE);
  gtk_widget_show (spin);

  label = gtk_label_new (_("Skip/postpone disabled period (seconds):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 3, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (0, 120, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->skip_disable_seconds);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_skip_disable_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 3, 1, 1);
  gtk_widget_show (spin);

  checkbutton = gtk_check_button_new_with_label (_("Show a random message during breaks"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->random_messages);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_random_messages_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 4, 2, 1);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (_("Persist the internal state"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->persist_state);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_persist_state_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 5, 2, 1);
  gtk_widget_show (checkbutton);

  label = gtk_label_new (_("Cancel window (seconds, 0 = whole break):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 6, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (0, 600, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->cancel_window_seconds);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_cancel_window_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 6, 1, 1);
  gtk_widget_show (spin);

  label = gtk_label_new (_("Postpone window (seconds, 0 = whole break):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 7, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (0, 600, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->postpone_window_seconds);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_postpone_window_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 7, 1, 1);
  gtk_widget_show (spin);

  /* When a break ends while the user is still away, keep the screen covered:
   * start the screensaver instead of unlocking, so the break is not wasted by
   * an unattended screen coming back to life. */
  resume_check = gtk_check_button_new_with_label (
      _("If still idle when the break ends, start the screensaver"));
  checkbutton = resume_check;
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->resume_screensaver);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_resume_screensaver_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 8, 2, 1);
  gtk_widget_show (checkbutton);
  g_object_set_data (G_OBJECT (plugin), "resume-screensaver-check", checkbutton);

  label = gtk_label_new (_("Count as idle after (seconds):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 9, 1, 1);
  gtk_widget_show (label);
  resume_label = label;
  spin = gtk_spin_button_new_with_range (1, 3600, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->resume_idle_seconds);
  g_signal_connect (spin, "value-changed",
                    G_CALLBACK (time_out_resume_idle_seconds_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 9, 1, 1);
  gtk_widget_set_hexpand (spin, TRUE);
  gtk_widget_show (spin);
  g_object_set_data (G_OBJECT (plugin), "resume-idle-seconds-spin", spin);
  /* The option only matters for an automatic resume, and the threshold only
   * matters when the option is enabled. */
  gtk_widget_set_sensitive (resume_check, time_out->auto_resume);
  gtk_widget_set_sensitive (resume_label, time_out->auto_resume &&
                                           time_out->resume_screensaver);
  gtk_widget_set_sensitive (spin, time_out->auto_resume &&
                                  time_out->resume_screensaver);

  /* --- Busy screen detection: pause the break countdown during fullscreen
   * video, meetings, screen sharing, presentations and screen lock. --- */
  framebox = xfce_gtk_frame_box_new (_("Busy screen detection"), &bin);
  gtk_container_set_border_width (GTK_CONTAINER (framebox), 6);
  gtk_box_pack_start (GTK_BOX (page), framebox, FALSE, TRUE, 0);
  gtk_widget_show (framebox);

  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
  gtk_container_add (GTK_CONTAINER (bin), grid);
  gtk_widget_show (grid);

  checkbutton = gtk_check_button_new_with_label (
      _("Pause the break countdown during busy screens"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->focus_detection);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_focus_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 0, 2, 1);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (_("Fullscreen windows"));
  g_object_set_data (G_OBJECT (checkbutton), "focus-option", GINT_TO_POINTER (0));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->focus_detect_fullscreen);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_focus_option_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 1, 2, 1);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (
      _("Meeting / media applications"));
  g_object_set_data (G_OBJECT (checkbutton), "focus-option", GINT_TO_POINTER (1));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->focus_detect_apps);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_focus_option_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 2, 2, 1);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (_("Screen saver / lock screen"));
  g_object_set_data (G_OBJECT (checkbutton), "focus-option", GINT_TO_POINTER (2));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->focus_detect_screen_lock);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_focus_option_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 3, 2, 1);
  gtk_widget_show (checkbutton);

  label = gtk_label_new (_("Application names (comma separated):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 4, 2, 1);
  gtk_widget_show (label);

  entry = gtk_entry_new ();
  gtk_entry_set_text (GTK_ENTRY (entry),
                      time_out->focus_app_list != NULL ? time_out->focus_app_list : "");
  gtk_widget_set_tooltip_text (
      entry, _("Matched against the window class, case-insensitively."));
  g_signal_connect (entry, "changed",
                    G_CALLBACK (time_out_focus_app_list_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), entry, 0, 5, 2, 1);
  gtk_widget_set_hexpand (entry, TRUE);
  gtk_widget_show (entry);

  /* ============================================================
   * Tab 3: Timed reminders (alarm engine UI)
   * ============================================================ */
  /* The tab gets a save callback so a Start/Stop or an added reminder is
   * written out immediately instead of waiting for the dialog to close. */
  page = chronoguard_alarm_ui_build_tab (time_out->alarm_engine,
                                         GTK_WINDOW (dialog),
                                         (ChronoGuardSaveFunc) time_out_save_settings_cb,
                                         time_out);
  gtk_notebook_append_page (GTK_NOTEBOOK (notebook), time_out_wrap_tab (page), gtk_label_new (_("Timed reminders")));
  gtk_widget_show (page);

  /* ============================================================
   * Tab 4: Miscellaneous (break action, image, fade-in)
   * ============================================================ */
  page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_container_set_border_width (GTK_CONTAINER (page), 6);
  gtk_notebook_append_page (GTK_NOTEBOOK (notebook), time_out_wrap_tab (page), gtk_label_new (_("Miscellaneous")));
  gtk_widget_show (page);

  framebox = xfce_gtk_frame_box_new (_("Break action"), &bin);
  gtk_container_set_border_width (GTK_CONTAINER (framebox), 6);
  gtk_box_pack_start (GTK_BOX (page), framebox, FALSE, TRUE, 0);
  gtk_widget_show (framebox);

  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
  gtk_container_add (GTK_CONTAINER (bin), grid);
  gtk_widget_show (grid);

  label = gtk_label_new (_("During break:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 0, 1, 1);
  gtk_widget_show (label);
  combo = gtk_combo_box_text_new ();
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo), _("Lock screen window"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo), _("Start screensaver"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo), _("Show an image"));
  gtk_combo_box_set_active (GTK_COMBO_BOX (combo), time_out->break_action);
  g_signal_connect (combo, "changed", G_CALLBACK (time_out_break_action_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), combo, 1, 0, 1, 1);
  gtk_widget_set_hexpand (combo, TRUE);
  gtk_widget_show (combo);

  label = gtk_label_new (_("Image file:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 1, 1, 1);
  gtk_widget_show (label);
  filebutton = gtk_file_chooser_button_new (_("Select break image"), GTK_FILE_CHOOSER_ACTION_OPEN);
  if (time_out->break_image_path != NULL)
    gtk_file_chooser_set_filename (GTK_FILE_CHOOSER (filebutton), time_out->break_image_path);
  g_signal_connect (filebutton, "file-set", G_CALLBACK (time_out_image_file_set), time_out);
  gtk_grid_attach (GTK_GRID (grid), filebutton, 1, 1, 1, 1);
  gtk_widget_set_hexpand (filebutton, TRUE);
  gtk_widget_show (filebutton);
  g_object_set_data (G_OBJECT (plugin), "break-image-filebutton", filebutton);
  gtk_widget_set_sensitive (filebutton, time_out->break_action == BREAK_ACTION_IMAGE);

  checkbutton = gtk_check_button_new_with_label (_("Fade in when breaks start"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->fade_in);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_fade_in_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 2, 2, 1);
  gtk_widget_show (checkbutton);

  label = gtk_label_new (_("Fade in duration (milliseconds):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 3, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (100, 10000, 100);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->fade_in_duration_ms);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_fade_duration_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 3, 1, 1);
  gtk_widget_show (spin);

  /* Show the entire dialog */
  gtk_widget_show (dialog);
}



static void
time_out_end_configure (GtkDialog     *dialog,
                        gint           response_id,
                        TimeOutPlugin *time_out)
{
  GtkWidget *spin;
  gint       value;
  gboolean   restart = FALSE;

  /* Remove the dialog data from the plugin */
  g_object_set_data (G_OBJECT (time_out->plugin), "dialog", NULL);

  /* Get spin button value for the break countdown settings */
  spin = g_object_get_data (G_OBJECT (time_out->plugin), "break-countdown-minutes-spin");
  value = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (spin)) * 60;
  g_object_set_data (G_OBJECT (time_out->plugin), "break-countdown-minutes-spin", NULL);

  spin = g_object_get_data (G_OBJECT (time_out->plugin), "break-countdown-seconds-spin");
  value += gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (spin));
  g_object_set_data (G_OBJECT (time_out->plugin), "break-countdown-seconds-spin", NULL);

  /* Check if the break countdown seconds have changed */
  restart = value != time_out->break_countdown_seconds;

  /* Apply new break countdown seconds */
  time_out->break_countdown_seconds = value;

  /* prevent 0 seconds values */
  if (!time_out->lock_countdown_seconds)
    time_out->lock_countdown_seconds = 1;

  if (!time_out->postpone_countdown_seconds)
    time_out->postpone_countdown_seconds = 1;

  /* Save plugin configuration */
  time_out_save_settings (time_out);

  /* Restart or resume break countdown */
  if (time_out->enabled)
    {
      if (G_UNLIKELY (restart))
        {
          time_out_stop_break_countdown (time_out);
          time_out_start_break_countdown (time_out, time_out->break_countdown_seconds);
        }
      else
        time_out_countdown_resume (time_out->break_countdown);
    }

  /* Destroy the properties dialog */
  time_out->settings_dialog = NULL;
  gtk_widget_destroy (GTK_WIDGET (dialog));
}



static void
time_out_lock_countdown_minutes_changed (GtkSpinButton *spin_button,
                                         TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin_button));
  g_return_if_fail (time_out != NULL);

  /* Set plugin attribute */
  time_out->lock_countdown_seconds = gtk_spin_button_get_value_as_int (spin_button) * 60 + time_out->lock_countdown_seconds % 60;

  time_out_save_settings (time_out);
}

static void
time_out_lock_countdown_seconds_changed (GtkSpinButton *spin_button,
                                         TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin_button));
  g_return_if_fail (time_out != NULL);

  /* Set plugin attribute */
  time_out->lock_countdown_seconds = time_out->lock_countdown_seconds / 60 * 60 + gtk_spin_button_get_value_as_int (spin_button);

  time_out_save_settings (time_out);
}


static void
time_out_postpone_countdown_minutes_changed (GtkSpinButton *spin_button,
                                             TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin_button));
  g_return_if_fail (time_out != NULL);

  /* Set plugin attribute */
  time_out->postpone_countdown_seconds = gtk_spin_button_get_value_as_int (spin_button) * 60 + time_out->postpone_countdown_seconds % 60;

  time_out_save_settings (time_out);
}

static void
time_out_postpone_countdown_seconds_changed (GtkSpinButton *spin_button,
                                             TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin_button));
  g_return_if_fail (time_out != NULL);

  /* Set plugin attribute */
  time_out->postpone_countdown_seconds = time_out->postpone_countdown_seconds / 60 * 60 +gtk_spin_button_get_value_as_int (spin_button);

  time_out_save_settings (time_out);
}



static void 
time_out_allow_postpone_toggled (GtkToggleButton *toggle_button,
                                 TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  /* Set postpone attribute */
  time_out->allow_postpone = gtk_toggle_button_get_active (toggle_button);

  time_out_save_settings (time_out);
}



static void
time_out_auto_resume_toggled (GtkToggleButton *toggle_button,
                              TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  /* Set resume attribute */
  time_out->auto_resume = gtk_toggle_button_get_active (toggle_button);

  /* The "start the screensaver when still idle" option only has an effect when
   * the break ends by itself, so keep it unusable otherwise. */
  {
    GtkWidget *check = g_object_get_data (G_OBJECT (time_out->plugin),
                                          "resume-screensaver-check");
    GtkWidget *spin = g_object_get_data (G_OBJECT (time_out->plugin),
                                         "resume-idle-seconds-spin");

    if (check != NULL)
      gtk_widget_set_sensitive (check, time_out->auto_resume);
    if (spin != NULL)
      gtk_widget_set_sensitive (spin, time_out->auto_resume &&
                                      time_out->resume_screensaver);
  }

  time_out_save_settings (time_out);
}


static void
time_out_idle_detection_toggled (GtkToggleButton *toggle_button,
                                 TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  time_out->idle_detection = gtk_toggle_button_get_active (toggle_button);

  /* Dropping the idle source must not resume a pause owned by busy-screen
   * detection: clear only our bit and let the arbiter decide. */
  if (!time_out->idle_detection)
    {
      time_out->pause_reasons &= ~PAUSE_REASON_IDLE;
      time_out_reconcile_pause (time_out);
    }

  time_out_save_settings (time_out);
}


static void
time_out_strict_mode_toggled (GtkToggleButton *toggle_button,
                              TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  time_out->strict_mode = gtk_toggle_button_get_active (toggle_button);

  time_out_save_settings (time_out);
}

/* Busy-screen detection switches. Each clears only the FOCUS bit so an idle
 * pause survives; a full disable re-evaluates immediately via reconcile(). */
static void
time_out_focus_toggled (GtkToggleButton *toggle_button,
                        TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  time_out->focus_detection = gtk_toggle_button_get_active (toggle_button);
  if (!time_out->focus_detection)
    {
      time_out->pause_reasons &= ~PAUSE_REASON_FOCUS;
      time_out_reconcile_pause (time_out);
    }
  time_out_save_settings (time_out);
}

static void
time_out_focus_option_toggled (GtkToggleButton *toggle_button,
                               TimeOutPlugin   *time_out)
{
  /* Which sub-source this checkbox controls is stored on the widget. */
  gint which;

  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  which = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (toggle_button),
                                              "focus-option"));
  switch (which)
    {
    case 0:
      time_out->focus_detect_fullscreen = gtk_toggle_button_get_active (toggle_button);
      break;
    case 1:
      time_out->focus_detect_apps = gtk_toggle_button_get_active (toggle_button);
      break;
    case 2:
      time_out->focus_detect_screen_lock = gtk_toggle_button_get_active (toggle_button);
      break;
    default:
      return;
    }

  /* Detection itself runs on the one-second tick; only persist the choice. */
  time_out_save_settings (time_out);
}

static void
time_out_focus_app_list_changed (GtkEntry     *entry,
                                 TimeOutPlugin *time_out)
{
  g_free (time_out->focus_app_list);
  time_out->focus_app_list = g_strdup (gtk_entry_get_text (entry));
  time_out_save_settings (time_out);
}


static void
time_out_idle_threshold_changed (GtkSpinButton *spin_button,
                                 TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin_button));
  g_return_if_fail (time_out != NULL);

  time_out->idle_threshold_seconds = gtk_spin_button_get_value_as_int (spin_button) * 60;

  time_out_save_settings (time_out);
}


static void
time_out_prebreak_changed (GtkSpinButton *spin_button,
                           TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin_button));
  g_return_if_fail (time_out != NULL);

  time_out->prebreak_seconds = gtk_spin_button_get_value_as_int (spin_button);

  time_out_save_settings (time_out);
}


static void
time_out_break_action_changed (GtkComboBox *combo,
                               TimeOutPlugin *time_out)
{
  GtkWidget *filebutton;

  g_return_if_fail (GTK_IS_COMBO_BOX (combo));
  g_return_if_fail (time_out != NULL);

  time_out->break_action = gtk_combo_box_get_active (combo);

  filebutton = g_object_get_data (G_OBJECT (time_out->plugin), "break-image-filebutton");
  if (filebutton != NULL)
    gtk_widget_set_sensitive (filebutton, time_out->break_action == BREAK_ACTION_IMAGE);

  time_out_save_settings (time_out);
}


static void
time_out_image_file_set (GtkFileChooserButton *button,
                         TimeOutPlugin        *time_out)
{
  gchar *filename;

  g_return_if_fail (GTK_IS_FILE_CHOOSER_BUTTON (button));
  g_return_if_fail (time_out != NULL);

  filename = gtk_file_chooser_get_filename (GTK_FILE_CHOOSER (button));
  g_free (time_out->break_image_path);
  time_out->break_image_path = filename;
}


static void
time_out_skip_disable_changed (GtkSpinButton *spin_button,
                               TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin_button));
  g_return_if_fail (time_out != NULL);

  time_out->skip_disable_seconds = gtk_spin_button_get_value_as_int (spin_button);

  time_out_save_settings (time_out);
}


static void
time_out_fade_in_toggled (GtkToggleButton *toggle_button,
                          TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  time_out->fade_in = gtk_toggle_button_get_active (toggle_button);

  time_out_save_settings (time_out);
}


static void
time_out_fade_duration_changed (GtkSpinButton *spin_button,
                                TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin_button));
  g_return_if_fail (time_out != NULL);

  time_out->fade_in_duration_ms = gtk_spin_button_get_value_as_int (spin_button);

  time_out_save_settings (time_out);
}


static void
time_out_random_messages_toggled (GtkToggleButton *toggle_button,
                                  TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  time_out->random_messages = gtk_toggle_button_get_active (toggle_button);

  time_out_save_settings (time_out);
}


static void
time_out_persist_state_toggled (GtkToggleButton *toggle_button,
                                TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  time_out->persist_state = gtk_toggle_button_get_active (toggle_button);

  time_out_save_settings (time_out);
}


static void
time_out_allow_cancel_toggled (GtkToggleButton *toggle_button,
                               TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  time_out->allow_cancel = gtk_toggle_button_get_active (toggle_button);

  time_out_save_settings (time_out);
}


static void
time_out_cancel_window_changed (GtkSpinButton *spin_button,
                                TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin_button));
  g_return_if_fail (time_out != NULL);

  time_out->cancel_window_seconds = gtk_spin_button_get_value_as_int (spin_button);

  time_out_save_settings (time_out);
}


static void
time_out_postpone_window_changed (GtkSpinButton *spin_button,
                                  TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin_button));
  g_return_if_fail (time_out != NULL);

  time_out->postpone_window_seconds = gtk_spin_button_get_value_as_int (spin_button);

  time_out_save_settings (time_out);
}



/* Keep the screen covered after a break when the user never came back.
 * The idle threshold spin is only meaningful when the option is enabled. */
static void
time_out_resume_screensaver_toggled (GtkToggleButton *button,
                                     TimeOutPlugin   *time_out)
{
  GtkWidget *spin;

  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (button));
  g_return_if_fail (time_out != NULL);

  time_out->resume_screensaver = gtk_toggle_button_get_active (button);

  spin = g_object_get_data (G_OBJECT (time_out->plugin), "resume-idle-seconds-spin");
  if (spin != NULL)
    gtk_widget_set_sensitive (spin, time_out->resume_screensaver &&
                                    time_out->auto_resume);

  time_out_save_settings (time_out);
}



static void
time_out_resume_idle_seconds_changed (GtkSpinButton *spin,
                                      TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin));
  g_return_if_fail (time_out != NULL);

  time_out->resume_idle_seconds = gtk_spin_button_get_value_as_int (spin);

  time_out_save_settings (time_out);
}



/* Rebuild the open preferences dialog in the newly selected language. The
 * dialog is closed through its normal response handler so all settings are
 * saved first; the idle callback then reopens it on the same tab. */
static gboolean
time_out_rebuild_configure_for_language (gpointer user_data)
{
  TimeOutPlugin *time_out = user_data;
  GtkWidget     *dialog;
  GtkWidget     *notebook;
  gint           page = 0;

  g_return_val_if_fail (time_out != NULL, FALSE);

  dialog = time_out->settings_dialog;
  if (dialog != NULL)
    {
      notebook = g_object_get_data (G_OBJECT (dialog), "settings-notebook");
      if (notebook != NULL)
        page = gtk_notebook_get_current_page (GTK_NOTEBOOK (notebook));
      gtk_dialog_response (GTK_DIALOG (dialog), GTK_RESPONSE_OK);
    }

  time_out_configure (time_out->plugin, time_out);

  dialog = time_out->settings_dialog;
  if (dialog != NULL && page > 0)
    {
      notebook = g_object_get_data (G_OBJECT (dialog), "settings-notebook");
      if (notebook != NULL)
        gtk_notebook_set_current_page (GTK_NOTEBOOK (notebook), page);
    }

  return FALSE;
}

/* The interface language controls the panel, menus and dialogs. The break
 * window has its own selector because that full-screen overlay may target a
 * different reader, so it is deliberately left untouched here. */
static void
time_out_ui_language_changed (GtkComboBox   *combo,
                              TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_COMBO_BOX (combo));
  g_return_if_fail (time_out != NULL);

  time_out->ui_language = gtk_combo_box_get_active (combo);
  if (time_out->ui_language < 0)
    time_out->ui_language = 0;

  chronoguard_apply_ui_language (time_out->ui_language);

  /* Relabel the right-click menu immediately. */
  if (time_out->menu_add_reminder != NULL)
    gtk_menu_item_set_label (GTK_MENU_ITEM (time_out->menu_add_reminder),
                             _("Add reminder..."));
  if (time_out->menu_take_break != NULL)
    gtk_menu_item_set_label (GTK_MENU_ITEM (time_out->menu_take_break),
                             _("Take a break"));
  if (time_out->menu_reset_timer != NULL)
    gtk_menu_item_set_label (GTK_MENU_ITEM (time_out->menu_reset_timer),
                             _("Reset timer"));
  if (time_out->menu_enabled != NULL)
    gtk_menu_item_set_label (GTK_MENU_ITEM (time_out->menu_enabled),
                             _("Enabled"));

  if (!time_out_countdown_get_running (time_out->break_countdown) &&
      time_out->time_label != NULL)
    gtk_label_set_text (GTK_LABEL (time_out->time_label), _("Inactive"));

  /* Persist before the dialog is rebuilt below: the rebuild closes the dialog
   * through its response handler, but saving here as well means the language
   * survives even if the rebuild never runs (crash, panel removed, logout). */
  time_out_save_settings (time_out);

  /* Defer rebuilding so the combo's "changed" handler can return first. */
  g_idle_add (time_out_rebuild_configure_for_language, time_out);
}

/* Show/hide the next-reminder countdown in the panel. */
static void
time_out_display_reminder_toggled (GtkToggleButton *button,
                                   TimeOutPlugin   *time_out)
{
  gboolean active;

  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (button));
  g_return_if_fail (time_out != NULL);

  active = gtk_toggle_button_get_active (button);
  time_out->display_reminder = active;

  /* The group's visibility combines the per-group switch with the global
   * icon/time switches in the Display tab. */
  if (time_out->reminder_icon != NULL)
    gtk_widget_set_visible (time_out->reminder_icon, active && time_out->display_icon);
  if (time_out->reminder_label != NULL)
    {
      gtk_widget_set_visible (time_out->reminder_label, active && time_out->display_time);
      if (active && time_out->display_time)
        time_out_refresh_reminder_display (time_out);
      else
        gtk_label_set_text (GTK_LABEL (time_out->reminder_label), "");
    }

  time_out_save_settings (time_out);
}

/* Panel break group: countdown (checked) or the break's clock time. */
static void
time_out_break_countdown_mode_toggled (GtkToggleButton *button,
                                       TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (button));
  g_return_if_fail (time_out != NULL);

  time_out->break_countdown_mode = gtk_toggle_button_get_active (button);

  /* Refresh immediately with the current remaining time (no side effects). */
  if (time_out_countdown_get_running (time_out->break_countdown))
    time_out_update_panel_time_label (
        time_out,
        time_out_countdown_get_remaining (time_out->break_countdown));

  time_out_save_settings (time_out);
}

/* Panel reminder group: countdown (checked) or the reminder's clock time. */
static void
time_out_reminder_countdown_mode_toggled (GtkToggleButton *button,
                                          TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (button));
  g_return_if_fail (time_out != NULL);

  time_out->reminder_countdown_mode = gtk_toggle_button_get_active (button);
  time_out_refresh_reminder_display (time_out);
  time_out_save_settings (time_out);
}

/* Break window language: independent from the interface language because the
 * break window is a full-screen overlay that may target different readers. */
static void
time_out_break_window_language_changed (GtkComboBox   *combo,
                                        TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_COMBO_BOX (combo));
  g_return_if_fail (time_out != NULL);

  time_out->break_window_language = gtk_combo_box_get_active (combo);
  if (time_out->break_window_language < 0)
    time_out->break_window_language = TIME_OUT_LANG_AUTO;

  /* Apply immediately so the next break (and any visible one) uses it. */
  time_out_lock_screen_set_language (time_out->lock_screen,
                                     (TimeOutLang) time_out->break_window_language);
  time_out_save_settings (time_out);
}



/* Show or hide both panel groups' time text. The switch owns the whole panel
 * now, so the "icon and time cannot both be hidden" note refers to exactly
 * these two switches. The reminder group still obeys display_reminder: when
 * that is off the group is gone entirely, so its label stays hidden. */
static void
time_out_display_time_toggled (GtkToggleButton *toggle_button,
                               TimeOutPlugin   *time_out)
{
  gboolean active;

  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  active = gtk_toggle_button_get_active (toggle_button);

  if (!active && !time_out->display_icon)
    {
      /* Keep at least one of icon/time visible. */
      gtk_toggle_button_set_active (toggle_button, TRUE);
      return;
    }

  time_out->display_time = active;

  if (time_out->time_label != NULL)
    gtk_widget_set_visible (time_out->time_label, active);
  if (time_out->reminder_label != NULL)
    gtk_widget_set_visible (time_out->reminder_label,
                            active && time_out->display_reminder);

  if (active)
    time_out_refresh_reminder_display (time_out);

  time_out_save_settings (time_out);
}



static void
time_out_display_icon_toggled (GtkToggleButton *toggle_button,
                               TimeOutPlugin   *time_out)
{
  gboolean active;

  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  active = gtk_toggle_button_get_active (toggle_button);

  if (!active && !time_out->display_time)
    {
      /* Mirror of the time switch: never leave the panel blank. */
      gtk_toggle_button_set_active (toggle_button, TRUE);
      return;
    }

  time_out->display_icon = active;

  if (time_out->panel_icon != NULL)
    gtk_widget_set_visible (time_out->panel_icon, active);
  if (time_out->reminder_icon != NULL)
    gtk_widget_set_visible (time_out->reminder_icon,
                            active && time_out->display_reminder);

  time_out_save_settings (time_out);
}



static void
time_out_load_settings (TimeOutPlugin *time_out)
{
  XfceRc  *rc;
  gchar   *filename;

  /* Default settings */
  gint     break_countdown_seconds = DEFAULT_BREAK_COUNTDOWN_SECONDS;
  gint     lock_countdown_seconds = DEFAULT_LOCK_COUNTDOWN_SECONDS;
  gint     postpone_countdown_seconds = DEFAULT_POSTPONE_COUNTDOWN_SECONDS;
  gboolean enabled = DEFAULT_ENABLED;
  gboolean display_time = DEFAULT_DISPLAY_TIME;
  gboolean display_icon = DEFAULT_DISPLAY_ICON;
  gboolean allow_postpone = DEFAULT_ALLOW_POSTPONE;
  gboolean auto_resume = DEFAULT_AUTO_RESUME;

  /* Enhanced settings */
  gboolean idle_detection = DEFAULT_IDLE_DETECTION;
  gboolean focus_detection = DEFAULT_FOCUS_DETECTION;
  gboolean focus_detect_fullscreen = DEFAULT_FOCUS_DETECT_FULLSCREEN;
  gboolean focus_detect_apps = DEFAULT_FOCUS_DETECT_APPS;
  gboolean focus_detect_lock = DEFAULT_FOCUS_DETECT_LOCK;
  gchar   *focus_app_list = NULL;
  gboolean strict_mode = DEFAULT_STRICT_MODE;
  gint     idle_threshold_seconds = DEFAULT_IDLE_THRESHOLD_SECONDS;
  gint     prebreak_seconds = DEFAULT_PREBREAK_SECONDS;
  gint     break_action = DEFAULT_BREAK_ACTION;
  gchar   *break_image_path = NULL;
  gint     skip_disable_seconds = DEFAULT_SKIP_DISABLE_SECONDS;
  gboolean fade_in = DEFAULT_FADE_IN;
  gint     fade_in_duration_ms = DEFAULT_FADE_IN_DURATION_MS;
  gboolean random_messages = DEFAULT_RANDOM_MESSAGES;
  gboolean persist_state = DEFAULT_PERSIST_STATE;
  gboolean allow_cancel = DEFAULT_ALLOW_CANCEL;
  gint     cancel_window_seconds = DEFAULT_CANCEL_WINDOW_SECONDS;
  gint     postpone_window_seconds = DEFAULT_POSTPONE_WINDOW_SECONDS;

  /* Global UI language + reminder display */
  gint      ui_language = DEFAULT_UI_LANGUAGE;
  gint      break_window_language = DEFAULT_BREAK_WINDOW_LANGUAGE;
  gboolean  display_reminder = DEFAULT_DISPLAY_REMINDER;
  gboolean  break_countdown_mode = DEFAULT_BREAK_COUNTDOWN_MODE;
  gboolean  reminder_countdown_mode = DEFAULT_REMINDER_COUNTDOWN_MODE;
  gboolean  resume_screensaver = DEFAULT_RESUME_SCREENSAVER;
  gint      resume_idle_seconds = DEFAULT_RESUME_IDLE_SECONDS;

  g_return_if_fail (time_out != NULL);

  /* Search for the config file */
  filename = xfce_panel_plugin_save_location (time_out->plugin, FALSE);

  /* Only try to read the file if it exists */
  if (G_LIKELY (filename != NULL))
    {
      /* Open file handle */
      rc = xfce_rc_simple_open (filename, TRUE);

      /* Check if the file could be opened */
      if (G_LIKELY (rc != NULL))
        {
          /* Read from the top level, not from whatever group the handle
           * happened to open on. Without this the plain settings were searched
           * for inside the last group in the file and every one of them came
           * back as the default. */
          xfce_rc_set_group (rc, NULL);

          /* Read settings */
          break_countdown_seconds = xfce_rc_read_int_entry (rc, "chronoguard-break-countdown-seconds", break_countdown_seconds);
          lock_countdown_seconds = xfce_rc_read_int_entry (rc, "chronoguard-lock-countdown-seconds", lock_countdown_seconds);
          postpone_countdown_seconds = xfce_rc_read_int_entry (rc, "chronoguard-postpone-countdown-seconds", postpone_countdown_seconds);
          enabled = xfce_rc_read_bool_entry (rc, "chronoguard-enabled", enabled);
          /* display-time used to mean "show the remaining time"; it now owns
           * the whole panel time text (h:mm:ss, seconds always shown). The two
           * old keys are obsolete: seconds and hours are no longer optional. */
          display_time = xfce_rc_read_bool_entry (rc, "chronoguard-display-time", display_time);
          display_icon = xfce_rc_read_bool_entry (rc, "chronoguard-display-icon", display_icon);
          allow_postpone = xfce_rc_read_bool_entry (rc, "chronoguard-allow-postpone", allow_postpone);
          auto_resume = xfce_rc_read_bool_entry (rc, "chronoguard-auto-resume", auto_resume);

          /* Enhanced settings */
          idle_detection = xfce_rc_read_bool_entry (rc, "chronoguard-idle-detection", idle_detection);
          focus_detection = xfce_rc_read_bool_entry (rc, "chronoguard-focus-detection", focus_detection);
          focus_detect_fullscreen = xfce_rc_read_bool_entry (rc, "chronoguard-focus-detect-fullscreen", focus_detect_fullscreen);
          focus_detect_apps = xfce_rc_read_bool_entry (rc, "chronoguard-focus-detect-apps", focus_detect_apps);
          focus_detect_lock = xfce_rc_read_bool_entry (rc, "chronoguard-focus-detect-lock", focus_detect_lock);
          focus_app_list = g_strdup (xfce_rc_read_entry (rc, "chronoguard-focus-app-list", ""));
          strict_mode = xfce_rc_read_bool_entry (rc, "chronoguard-strict-mode", strict_mode);
          idle_threshold_seconds = xfce_rc_read_int_entry (rc, "chronoguard-idle-threshold-seconds", idle_threshold_seconds);
          prebreak_seconds = xfce_rc_read_int_entry (rc, "chronoguard-prebreak-seconds", prebreak_seconds);
          break_action = xfce_rc_read_int_entry (rc, "chronoguard-break-action", break_action);
          break_image_path = g_strdup (xfce_rc_read_entry (rc, "break-image-path", ""));
          skip_disable_seconds = xfce_rc_read_int_entry (rc, "chronoguard-skip-disable-seconds", skip_disable_seconds);
          fade_in = xfce_rc_read_bool_entry (rc, "chronoguard-fade-in", fade_in);
          fade_in_duration_ms = xfce_rc_read_int_entry (rc, "chronoguard-fade-in-duration-ms", fade_in_duration_ms);
          random_messages = xfce_rc_read_bool_entry (rc, "chronoguard-random-messages", random_messages);
          persist_state = xfce_rc_read_bool_entry (rc, "chronoguard-persist-state", persist_state);
          allow_cancel = xfce_rc_read_bool_entry (rc, "chronoguard-allow-cancel", allow_cancel);
          cancel_window_seconds = xfce_rc_read_int_entry (rc, "chronoguard-cancel-window-seconds", cancel_window_seconds);
          postpone_window_seconds = xfce_rc_read_int_entry (rc, "chronoguard-postpone-window-seconds", postpone_window_seconds);
          ui_language = xfce_rc_read_int_entry (rc, "chronoguard-ui-language", ui_language);
          break_window_language = xfce_rc_read_int_entry (rc, "chronoguard-break-window-language", break_window_language);
          display_reminder = xfce_rc_read_bool_entry (rc, "chronoguard-display-reminder", display_reminder);
          break_countdown_mode = xfce_rc_read_bool_entry (rc, "chronoguard-break-countdown-mode", break_countdown_mode);
          reminder_countdown_mode = xfce_rc_read_bool_entry (rc, "chronoguard-reminder-countdown-mode", reminder_countdown_mode);
          resume_screensaver = xfce_rc_read_bool_entry (rc, "chronoguard-resume-screensaver", resume_screensaver);
          resume_idle_seconds = xfce_rc_read_int_entry (rc, "chronoguard-resume-idle-seconds", resume_idle_seconds);

          /* Load timed reminders from their own rc groups */
          chronoguard_alarm_engine_load (time_out->alarm_engine, rc);

          /* Close file handle */
          xfce_rc_close (rc);
        }

      /* Free filename */
      g_free (filename);
    }

  /* Apply settings */
  time_out->break_countdown_seconds = break_countdown_seconds;
  time_out->lock_countdown_seconds = lock_countdown_seconds;
  time_out->postpone_countdown_seconds = postpone_countdown_seconds;
  time_out->enabled = enabled;
  time_out->display_time = display_time;
  time_out->display_icon = display_icon;
  time_out->allow_postpone = allow_postpone;
  time_out->auto_resume = auto_resume;

  /* Enhanced settings */
  time_out->idle_detection = idle_detection;
  time_out->focus_detection = focus_detection;
  time_out->focus_detect_fullscreen = focus_detect_fullscreen;
  time_out->focus_detect_apps = focus_detect_apps;
  time_out->focus_detect_screen_lock = focus_detect_lock;
  g_free (time_out->focus_app_list);
  /* Keep the editable list in sync with the built-in defaults: a new default
   * app should take effect for existing users who never touched the list. */
  if (focus_app_list != NULL && *focus_app_list == '\0')
    {
      g_free (focus_app_list);
      focus_app_list = g_strdup (chronoguard_focus_default_list ());
    }
  time_out->focus_app_list = focus_app_list;
  time_out->strict_mode = strict_mode;
  time_out->idle_threshold_seconds = idle_threshold_seconds;
  time_out->prebreak_seconds = prebreak_seconds;
  time_out->break_action = break_action;
  g_free (time_out->break_image_path);
  time_out->break_image_path = (break_image_path != NULL && *break_image_path != '\0')
                                 ? break_image_path
                                 : NULL;
  time_out->skip_disable_seconds = skip_disable_seconds;
  time_out->fade_in = fade_in;
  time_out->fade_in_duration_ms = fade_in_duration_ms;
  time_out->random_messages = random_messages;
  time_out->persist_state = persist_state;
  time_out->allow_cancel = allow_cancel;
  time_out->cancel_window_seconds = cancel_window_seconds;
  time_out->postpone_window_seconds = postpone_window_seconds;
  time_out->ui_language = ui_language;
  time_out->display_reminder = display_reminder;
  time_out->break_countdown_mode = break_countdown_mode;
  time_out->reminder_countdown_mode = reminder_countdown_mode;
  time_out->resume_screensaver = resume_screensaver;
  time_out->resume_idle_seconds = resume_idle_seconds;

  /* The break window keeps its own language, separate from the UI language. */
  if (break_window_language < TIME_OUT_LANG_AUTO ||
      break_window_language > TIME_OUT_LANG_ZH)
    break_window_language = TIME_OUT_LANG_AUTO;
  time_out->break_window_language = break_window_language;
  time_out_lock_screen_set_language (time_out->lock_screen,
                                     (TimeOutLang) break_window_language);

  /* Apply the global UI language and panel reminder visibility */
  chronoguard_apply_ui_language (time_out->ui_language);
  if (time_out->reminder_icon != NULL)
    {
      gtk_widget_set_visible (time_out->reminder_icon, time_out->display_reminder);
      gtk_widget_set_visible (time_out->reminder_label, time_out->display_reminder);
    }
}



static void
time_out_save_settings_cb (gpointer user_data)
{
  time_out_save_settings ((TimeOutPlugin *) user_data);
}

/* Handler for the panel's "save" signal. The runtime countdown position is
 * written as well, so a break in progress resumes instead of restarting. */
static void
time_out_save_cb (XfcePanelPlugin *plugin, TimeOutPlugin *time_out)
{
  (void) plugin;

  time_out_save_settings (time_out);
  time_out_persist_runtime_state (time_out);
}

static void
time_out_save_settings (TimeOutPlugin *time_out)
{
  XfceRc *rc;
  gchar  *filename;

  g_return_if_fail (time_out != NULL);

  /* Search for config file */
  filename = xfce_panel_plugin_save_location (time_out->plugin, TRUE);

  /* Only try to write to the file if it exists */
  if (G_LIKELY (filename != NULL))
    {
      /* Open file handle */
      rc = xfce_rc_simple_open (filename, FALSE);

      /* Check if the file could be opened */
      if (G_LIKELY (rc != NULL))
        {
          /* XfceRc keeps a "current group" pointer that lands on the LAST group
           * in the file when the handle is opened. Writing a top-level key
           * without clearing it therefore appends that key to whatever group
           * happens to be last -- the reminders are saved into groups, so the
           * last one was "[chronoguard-alarm-1]" and every plain setting ended
           * up inside it. The file then held the real values in the wrong
           * place and the defaults at the top, so settings "did not save". */
          xfce_rc_set_group (rc, NULL);

          /* Write settings */
          xfce_rc_write_int_entry (rc, "chronoguard-break-countdown-seconds", time_out->break_countdown_seconds);
          xfce_rc_write_int_entry (rc, "chronoguard-lock-countdown-seconds", time_out->lock_countdown_seconds);
          xfce_rc_write_int_entry (rc, "chronoguard-postpone-countdown-seconds", time_out->postpone_countdown_seconds);
          xfce_rc_write_bool_entry (rc, "chronoguard-enabled", time_out->enabled);
          xfce_rc_write_bool_entry (rc, "chronoguard-display-time", time_out->display_time);
          /* Retire the two switches that used to live here. Leaving stale keys
           * in the rc file is harmless to this build but confusing to anyone
           * who opens it, so remove them on the first save after upgrading. */
          xfce_rc_delete_entry (rc, "chronoguard-display-seconds", FALSE);
          xfce_rc_delete_entry (rc, "chronoguard-display-hours", FALSE);
          xfce_rc_write_bool_entry (rc, "chronoguard-display-icon", time_out->display_icon);
          xfce_rc_write_bool_entry (rc, "chronoguard-allow-postpone", time_out->allow_postpone);
          xfce_rc_write_bool_entry (rc, "chronoguard-auto-resume", time_out->auto_resume);

          /* Enhanced settings */
          xfce_rc_write_bool_entry (rc, "chronoguard-idle-detection", time_out->idle_detection);
          xfce_rc_write_bool_entry (rc, "chronoguard-focus-detection", time_out->focus_detection);
          xfce_rc_write_bool_entry (rc, "chronoguard-focus-detect-fullscreen", time_out->focus_detect_fullscreen);
          xfce_rc_write_bool_entry (rc, "chronoguard-focus-detect-apps", time_out->focus_detect_apps);
          xfce_rc_write_bool_entry (rc, "chronoguard-focus-detect-lock", time_out->focus_detect_screen_lock);
          xfce_rc_write_entry (rc, "chronoguard-focus-app-list",
                               time_out->focus_app_list != NULL ? time_out->focus_app_list : "");
          xfce_rc_write_bool_entry (rc, "chronoguard-strict-mode", time_out->strict_mode);
          xfce_rc_write_int_entry (rc, "chronoguard-idle-threshold-seconds", time_out->idle_threshold_seconds);
          xfce_rc_write_int_entry (rc, "chronoguard-prebreak-seconds", time_out->prebreak_seconds);
          xfce_rc_write_int_entry (rc, "chronoguard-break-action", time_out->break_action);
          xfce_rc_write_entry (rc, "break-image-path",
                               time_out->break_image_path != NULL ? time_out->break_image_path : "");
          xfce_rc_write_int_entry (rc, "chronoguard-skip-disable-seconds", time_out->skip_disable_seconds);
          xfce_rc_write_bool_entry (rc, "chronoguard-fade-in", time_out->fade_in);
          xfce_rc_write_int_entry (rc, "chronoguard-fade-in-duration-ms", time_out->fade_in_duration_ms);
          xfce_rc_write_bool_entry (rc, "chronoguard-random-messages", time_out->random_messages);
          xfce_rc_write_bool_entry (rc, "chronoguard-persist-state", time_out->persist_state);
          xfce_rc_write_bool_entry (rc, "chronoguard-allow-cancel", time_out->allow_cancel);
          xfce_rc_write_int_entry (rc, "chronoguard-cancel-window-seconds", time_out->cancel_window_seconds);
          xfce_rc_write_int_entry (rc, "chronoguard-postpone-window-seconds", time_out->postpone_window_seconds);
          /* Keep the legacy key in sync for older configurations. */
          xfce_rc_write_int_entry (rc, "chronoguard-ui-language", time_out->ui_language);
          xfce_rc_write_int_entry (rc, "chronoguard-break-window-language", time_out->break_window_language);
          xfce_rc_write_bool_entry (rc, "chronoguard-display-reminder", time_out->display_reminder);
          xfce_rc_write_bool_entry (rc, "chronoguard-break-countdown-mode", time_out->break_countdown_mode);
          xfce_rc_write_bool_entry (rc, "chronoguard-reminder-countdown-mode", time_out->reminder_countdown_mode);
          xfce_rc_write_bool_entry (rc, "chronoguard-resume-screensaver", time_out->resume_screensaver);
          xfce_rc_write_int_entry (rc, "chronoguard-resume-idle-seconds", time_out->resume_idle_seconds);

          /* Save timed reminders into their own rc groups */
          chronoguard_alarm_engine_save (time_out->alarm_engine, rc);

          /* Close file handle */
          xfce_rc_close (rc);
        }

      /* Free filename */
      g_free (filename);
    }
}



/* Single place that turns pause_reasons into an actual pause/resume of the
 * break countdown. Keeping this in one function is what makes the idle and
 * focus sources independent: neither can resume a pause it does not own. */
static void
time_out_reconcile_pause (TimeOutPlugin *time_out)
{
  TimeOutCountdown *countdown;
  gboolean          should_pause;

  g_return_if_fail (time_out != NULL);
  countdown = time_out->break_countdown;
  if (countdown == NULL)
    return;

  should_pause = time_out->pause_reasons != 0;

  if (should_pause)
    {
      if (!time_out->countdown_paused_by_us &&
          time_out_countdown_get_running (countdown))
        {
          time_out_countdown_pause (countdown);
          time_out->countdown_paused_by_us = TRUE;
        }

      if (time_out->pause_reasons & PAUSE_REASON_FOCUS)
        time_out_set_break_tooltip (time_out, _("Paused (busy screen)"));
      else
        time_out_set_break_tooltip (time_out, _("Paused (idle)"));
    }
  else if (time_out->countdown_paused_by_us)
    {
      /* Only resume a pause that we ourselves applied. */
      if (time_out_countdown_get_paused (countdown))
        time_out_countdown_resume (countdown);
      time_out->countdown_paused_by_us = FALSE;
      time_out_set_break_tooltip (time_out, NULL);
    }
}

/* One-second tick for everything that can hold the break countdown. It only
 * sets/clears bits and then hands off to reconcile(); the previous version
 * mixed idle handling into this callback and used one boolean, so a focus
 * pause would have been undone the moment the user moved the mouse. */
static gboolean
time_out_check_idle (gpointer user_data)
{
  TimeOutPlugin *time_out = user_data;
  gint           idle_seconds;
  guint          old_reasons;

  g_return_val_if_fail (time_out != NULL, TRUE);

  if (!time_out->enabled)
    return TRUE;

  old_reasons = time_out->pause_reasons;

  /* Idle source */
  if (time_out->idle_detection)
    {
      idle_seconds = time_out_idle_get_seconds ();
      if (idle_seconds >= time_out->idle_threshold_seconds)
        time_out->pause_reasons |= PAUSE_REASON_IDLE;
      else
        time_out->pause_reasons &= ~PAUSE_REASON_IDLE;
    }
  else
    time_out->pause_reasons &= ~PAUSE_REASON_IDLE;

  /* Busy-screen source: fullscreen window, meeting/media app, or lock screen */
  if (time_out->focus_detection &&
      chronoguard_focus_is_busy (time_out->focus_app_list,
                                 time_out->focus_detect_fullscreen,
                                 time_out->focus_detect_apps,
                                 time_out->focus_detect_screen_lock))
    time_out->pause_reasons |= PAUSE_REASON_FOCUS;
  else
    time_out->pause_reasons &= ~PAUSE_REASON_FOCUS;

  if (time_out->pause_reasons != old_reasons)
    {
      DBG ("pause reasons changed 0x%x -> 0x%x", old_reasons,
           time_out->pause_reasons);
      time_out_reconcile_pause (time_out);
    }

  return TRUE;
}

/* Injected into the alarm engine: report whether the screen is currently
 * busy so a fired reminder can use a transient notification instead of a
 * centre-screen dialog. Detection follows the same switches as the countdown
 * pause, but does not require the master focus_detection switch -- a user may
 * want quiet notifications even while letting the countdown run. */
static gboolean
time_out_is_screen_busy (gpointer user_data)
{
  TimeOutPlugin *time_out = user_data;

  g_return_val_if_fail (time_out != NULL, FALSE);

  if (!time_out->focus_detection)
    return FALSE;

  return chronoguard_focus_is_busy (time_out->focus_app_list,
                                    time_out->focus_detect_fullscreen,
                                    time_out->focus_detect_apps,
                                    time_out->focus_detect_screen_lock);
}


/* Fade the break window in by stepping its opacity. Uses a ~30ms tick so the
 * animation stays smooth regardless of the configured total duration. */
static gboolean
time_out_fade_in_step (gpointer user_data)
{
  TimeOutPlugin *time_out = user_data;
  gdouble        opacity;
  const gint     step_ms = 30;

  g_return_val_if_fail (time_out != NULL, FALSE);

  time_out->fade_in_elapsed_ms += step_ms;
  opacity = (gdouble) time_out->fade_in_elapsed_ms /
            (gdouble) MAX (time_out->fade_in_duration_ms, step_ms);

  if (opacity >= 1.0)
    {
      time_out_lock_screen_set_opacity (time_out->lock_screen, 1.0);
      time_out->fade_in_timeout_id = 0;
      time_out->fade_in_elapsed_ms = 0;
      return FALSE; /* run once */
    }

  time_out_lock_screen_set_opacity (time_out->lock_screen, opacity);
  return TRUE;
}


/* Re-enable the skip/postpone buttons after the disabled period expires. */
static gboolean
time_out_reenable_skip (gpointer user_data)
{
  TimeOutPlugin *time_out = user_data;

  g_return_val_if_fail (time_out != NULL, FALSE);

  /* Only restore clickability; do NOT touch show/hide here. Visibility of
   * postpone/cancel is owned by the escape-window timer, and re-showing them
   * here would resurrect buttons that the window already hid. */
  time_out_lock_screen_set_buttons_enabled (time_out->lock_screen, TRUE);
  time_out->skip_disable_timeout_id = 0;
  return FALSE; /* run once */
}


/* Hide the cancel button once the initial cancel window elapses. */
static gboolean
time_out_hide_cancel_button (gpointer user_data)
{
  TimeOutPlugin *time_out = user_data;

  g_return_val_if_fail (time_out != NULL, FALSE);

  time_out_lock_screen_set_allow_cancel (time_out->lock_screen, FALSE);
  time_out->cancel_window_timeout_id = 0;
  return FALSE; /* run once */
}


/* Hide the postpone button once the initial postpone window elapses. */
static gboolean
time_out_hide_postpone_button (gpointer user_data)
{
  TimeOutPlugin *time_out = user_data;

  g_return_val_if_fail (time_out != NULL, FALSE);

  time_out_lock_screen_set_allow_postpone (time_out->lock_screen, FALSE);
  time_out->postpone_window_timeout_id = 0;
  return FALSE; /* run once */
}


/* Persist the current break countdown so it can be restored next launch. */
static void
time_out_persist_runtime_state (TimeOutPlugin *time_out)
{
  XfceRc  *rc;
  gchar   *filename;
  gint     remaining;
  gboolean running;

  g_return_if_fail (time_out != NULL);

  if (!time_out->persist_state)
    return;

  filename = xfce_panel_plugin_save_location (time_out->plugin, TRUE);
  if (G_UNLIKELY (filename == NULL))
    return;

  rc = xfce_rc_simple_open (filename, FALSE);
  if (G_LIKELY (rc != NULL))
    {
      /* Same as time_out_save_settings(): clear the inherited group first, or
       * the runtime state lands inside the last reminder group. */
      xfce_rc_set_group (rc, NULL);

      remaining = time_out_countdown_get_remaining (time_out->break_countdown);
      running = time_out_countdown_get_running (time_out->break_countdown) ||
                time_out_countdown_get_paused (time_out->break_countdown);

      xfce_rc_write_int_entry (rc, "chronoguard-state-remaining-seconds", remaining);
      xfce_rc_write_bool_entry (rc, "chronoguard-state-running", running);
      xfce_rc_close (rc);
    }

  g_free (filename);
}


static void
time_out_dismiss_prebreak (TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);

  if (time_out->prebreak_timeout_id != 0)
    {
      g_source_remove (time_out->prebreak_timeout_id);
      time_out->prebreak_timeout_id = 0;
    }

  if (time_out->prebreak_window != NULL)
    {
      gtk_widget_destroy (time_out->prebreak_window);
      /* The weak pointer normally clears this already; stay defensive. */
      time_out->prebreak_window = NULL;
    }
}


static void
time_out_prebreak_postpone_clicked (GtkButton     *button,
                                    TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);

  /* Dismiss the notice and restart the break timer after the configured
   * postpone period (same value used by the in-break "postpone" button). */
  time_out_dismiss_prebreak (time_out);
  /* Fresh round: forget any held pause. The countdown is stopped and
   * restarted below, so no reconcile() call is needed here. */
  time_out->pause_reasons = 0;
  time_out->countdown_paused_by_us = FALSE;
  time_out->prebreak_notified = FALSE;
  time_out_countdown_stop (time_out->break_countdown);
  time_out_start_break_countdown (time_out, time_out->postpone_countdown_seconds);
}


static void
time_out_prebreak_skip_clicked (GtkButton     *button,
                                TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);

  /* Skip this break entirely and begin a fresh full work interval. */
  time_out_dismiss_prebreak (time_out);
  /* Fresh round: forget any held pause. The countdown is stopped and
   * restarted below, so no reconcile() call is needed here. */
  time_out->pause_reasons = 0;
  time_out->countdown_paused_by_us = FALSE;
  time_out->prebreak_notified = FALSE;
  time_out_countdown_stop (time_out->break_countdown);
  time_out_start_break_countdown (time_out, time_out->break_countdown_seconds);
}


static void
time_out_prebreak_start_clicked (GtkButton     *button,
                                 TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);

  /* Start the break right away. */
  time_out_dismiss_prebreak (time_out);
  time_out->pause_reasons = 0;
  time_out->countdown_paused_by_us = FALSE;
  time_out_countdown_stop (time_out->break_countdown);
  time_out_start_lock_countdown (time_out);
}


static void
time_out_show_prebreak_notice (TimeOutPlugin *time_out)
{
  GtkWidget *window;
  GtkWidget *vbox;
  GtkWidget *label;
  GtkWidget *button_box;
  GtkWidget *button;
  GString   *postpone_str;
  gchar     *markup;
  gchar     *button_label;

  g_return_if_fail (time_out != NULL);

  /* Don't stack multiple notices */
  if (time_out->prebreak_window != NULL)
    return;

  /* A real toplevel is required so the buttons can receive input. It stays
   * above other windows but is not modal, so work is never grabbed. */
  window = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  gtk_window_set_decorated (GTK_WINDOW (window), FALSE);
  gtk_window_set_skip_taskbar_hint (GTK_WINDOW (window), TRUE);
  gtk_window_set_keep_above (GTK_WINDOW (window), TRUE);
  gtk_container_set_border_width (GTK_CONTAINER (window), 18);

  vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 12);
  gtk_container_add (GTK_CONTAINER (window), vbox);

  markup = g_strdup_printf ("<b>%s</b>\n\n<span size=\"large\">%s</span>",
                            _("ChronoGuard"),
                            _("A break is about to start. Please save your work."));
  label = gtk_label_new (NULL);
  gtk_label_set_markup (GTK_LABEL (label), markup);
  gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
  gtk_label_set_justify (GTK_LABEL (label), GTK_JUSTIFY_CENTER);
  gtk_widget_set_halign (label, GTK_ALIGN_CENTER);
  gtk_box_pack_start (GTK_BOX (vbox), label, FALSE, FALSE, 0);
  g_free (markup);

  button_box = gtk_button_box_new (GTK_ORIENTATION_HORIZONTAL);
  gtk_button_box_set_layout (GTK_BUTTON_BOX (button_box), GTK_BUTTONBOX_SPREAD);
  gtk_box_pack_start (GTK_BOX (vbox), button_box, FALSE, FALSE, 0);

  /* "Cancel this break" is forbidden in strict mode */
  if (!time_out->strict_mode)
    {
      button = gtk_button_new_with_label (_("Cancel this break"));
      g_signal_connect (button, "clicked",
                        G_CALLBACK (time_out_prebreak_skip_clicked), time_out);
      gtk_container_add (GTK_CONTAINER (button_box), button);
    }

  /* "Postpone" respects both strict mode and the allow-postpone setting */
  if (!time_out->strict_mode && time_out->allow_postpone)
    {
      postpone_str = time_out_countdown_seconds_to_string (
          time_out->postpone_countdown_seconds, FALSE, FALSE, TRUE);
      button_label = g_strdup_printf (_("Postpone (%s)"), postpone_str->str);
      button = gtk_button_new_with_label (button_label);
      g_signal_connect (button, "clicked",
                        G_CALLBACK (time_out_prebreak_postpone_clicked), time_out);
      gtk_container_add (GTK_CONTAINER (button_box), button);
      g_free (button_label);
      g_string_free (postpone_str, TRUE);
    }

  /* "Start now": always available, even in strict mode */
  button = gtk_button_new_with_label (_("Start break now"));
  g_signal_connect (button, "clicked",
                    G_CALLBACK (time_out_prebreak_start_clicked), time_out);
  gtk_container_add (GTK_CONTAINER (button_box), button);

  g_object_add_weak_pointer (G_OBJECT (window), (gpointer *) &time_out->prebreak_window);
  time_out->prebreak_window = window;

  xfce_gtk_window_center_on_active_screen (GTK_WINDOW (window));
  gtk_widget_show_all (window);

  /* No auto-hide: the notice stays until the user picks an action or the
   * break countdown reaches zero (dismissed in time_out_start_lock_countdown). */
}


static void 
time_out_start_break_countdown (TimeOutPlugin *time_out,
                                gint           seconds)
{
  g_return_if_fail (time_out != NULL);
  DBG("starting break countdown");

  if (G_UNLIKELY (!time_out->enabled))
    return;

  /* Each new round gets a fresh pre-break notice, unless a pause source is
   * still holding the countdown (then this is a resume, not a new round). */
  if (time_out->pause_reasons == 0)
    time_out->prebreak_notified = FALSE;

  /* Resume the countdown if it is paused, otherwise start it. If a busy-screen
   * or idle reason is active, leave it paused and remember we own the pause so
   * the arbiter can resume it once the scene is over. */
  if (G_UNLIKELY (time_out_countdown_get_paused (time_out->break_countdown)))
    {
      if (time_out->pause_reasons == 0)
        {
          time_out->countdown_paused_by_us = FALSE;
          time_out_countdown_resume (time_out->break_countdown);
        }
    }
  else
    {
      time_out_countdown_start (time_out->break_countdown, seconds);
      if (time_out->pause_reasons != 0)
        {
          time_out_countdown_pause (time_out->break_countdown);
          time_out->countdown_paused_by_us = TRUE;
        }
    }
}



static void
time_out_start_lock_countdown (TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);
  DBG("starting lock countdown");

  /* A break is starting: dismiss any pending pre-break notice */
  time_out_dismiss_prebreak (time_out);

  /* Resume countdown if it was paused, otherwise start it */
  if (G_UNLIKELY (time_out_countdown_get_paused (time_out->lock_countdown)))
    time_out_countdown_resume (time_out->lock_countdown);
  else
    time_out_countdown_start (time_out->lock_countdown, time_out->lock_countdown_seconds);

  /* Always start from clickable buttons; the disabled period below may turn
   * them off again. This clears any insensitive state left by a prior break. */
  time_out_lock_screen_set_buttons_enabled (time_out->lock_screen, TRUE);

  /* Lock button is hidden in strict mode. Postpone and Cancel are handled
   * below as timed "escape hatches". */
  time_out_lock_screen_set_allow_lock (time_out->lock_screen,
                                       time_out->strict_mode ? FALSE : TRUE);

  /* Cancel and Postpone buttons are "escape hatches" shown at the start of a
   * break. Each has its own window: after it elapses that button is hidden
   * (0 = keep for the whole break). Strict mode disables both. */
  if (time_out->cancel_window_timeout_id != 0)
    {
      g_source_remove (time_out->cancel_window_timeout_id);
      time_out->cancel_window_timeout_id = 0;
    }
  if (time_out->postpone_window_timeout_id != 0)
    {
      g_source_remove (time_out->postpone_window_timeout_id);
      time_out->postpone_window_timeout_id = 0;
    }
  {
    gboolean show_cancel = time_out->allow_cancel && !time_out->strict_mode;
    gboolean show_postpone = time_out->allow_postpone && !time_out->strict_mode;

    time_out_lock_screen_set_allow_cancel (time_out->lock_screen, show_cancel);
    time_out_lock_screen_set_allow_postpone (time_out->lock_screen, show_postpone);

    if (show_cancel && time_out->cancel_window_seconds > 0)
      time_out->cancel_window_timeout_id = g_timeout_add_seconds (
          time_out->cancel_window_seconds, time_out_hide_cancel_button, time_out);

    if (show_postpone && time_out->postpone_window_seconds > 0)
      time_out->postpone_window_timeout_id = g_timeout_add_seconds (
          time_out->postpone_window_seconds, time_out_hide_postpone_button, time_out);
  }

  /* Hide the resume button initially */
  time_out_lock_screen_show_resume (time_out->lock_screen, FALSE);

  /* Show a randomly chosen break message (or clear any previous one) */
  if (time_out->random_messages)
    {
      gint index = (gint) g_random_int_range (0, BREAK_MESSAGE_COUNT);
      time_out_lock_screen_set_message_index (time_out->lock_screen, index);
    }
  else
    {
      time_out_lock_screen_set_message_index (time_out->lock_screen, -1);
    }

  /* Disable skip/postpone briefly so the break cannot be dismissed by a
   * stray click right after it appears (Safe Eyes style). */
  if (time_out->skip_disable_seconds > 0 && !time_out->strict_mode)
    {
      time_out_lock_screen_set_buttons_enabled (time_out->lock_screen, FALSE);
      if (time_out->skip_disable_timeout_id != 0)
        g_source_remove (time_out->skip_disable_timeout_id);
      time_out->skip_disable_timeout_id = g_timeout_add_seconds (
          time_out->skip_disable_seconds, time_out_reenable_skip, time_out);
    }

  /* Prepare fade-in: start fully transparent, animate back to opaque */
  if (time_out->fade_in)
    {
      time_out->fade_in_elapsed_ms = 0;
      time_out_lock_screen_set_opacity (time_out->lock_screen, 0.0);
    }
  else
    {
      time_out_lock_screen_set_opacity (time_out->lock_screen, 1.0);
    }

  /* Choose what to show/start during the break */
  if (time_out->break_action == BREAK_ACTION_SCREENSAVER)
    {
      /* Ask the desktop's screensaver to activate; the plugin window is
       * still on top so the countdown remains visible where supported. */
      time_out_start_screensaver ();
    }
  else if (time_out->break_action == BREAK_ACTION_IMAGE &&
           time_out->break_image_path != NULL)
    {
      time_out_lock_screen_set_background_image (time_out->lock_screen,
                                                 time_out->break_image_path);
    }

  /* Display the lock screen. If the keyboard is already grabbed (screen saver
   * or lock screen active), show() returns FALSE: skip this break quietly and
   * start a fresh work cycle instead of leaving a stuck modal/overlay behind. */
  if (!time_out_lock_screen_show (time_out->lock_screen,
                                  time_out->lock_countdown_seconds))
    {
      DBG ("screen is locked; skipping break");
      time_out_stop_lock_countdown (time_out);
      time_out_start_break_countdown (time_out, time_out->break_countdown_seconds);
      return;
    }

  /* Kick off the fade-in animation after the window is visible */
  if (time_out->fade_in)
    {
      if (time_out->fade_in_timeout_id != 0)
        g_source_remove (time_out->fade_in_timeout_id);
      time_out->fade_in_timeout_id = g_timeout_add (
          30, time_out_fade_in_step, time_out);
    }
}



static void 
time_out_stop_break_countdown (TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);
  DBG("stopping break countdown");

  /* Stop the countdown */
  time_out_countdown_stop (time_out->break_countdown);
}



static void 
time_out_stop_lock_countdown (TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);
  DBG("stopping lock countdown");

  /* Stop any break-start timers */
  if (time_out->skip_disable_timeout_id != 0)
    {
      g_source_remove (time_out->skip_disable_timeout_id);
      time_out->skip_disable_timeout_id = 0;
    }
  if (time_out->fade_in_timeout_id != 0)
    {
      g_source_remove (time_out->fade_in_timeout_id);
      time_out->fade_in_timeout_id = 0;
    }
  if (time_out->cancel_window_timeout_id != 0)
    {
      g_source_remove (time_out->cancel_window_timeout_id);
      time_out->cancel_window_timeout_id = 0;
    }
  if (time_out->postpone_window_timeout_id != 0)
    {
      g_source_remove (time_out->postpone_window_timeout_id);
      time_out->postpone_window_timeout_id = 0;
    }
  time_out->fade_in_elapsed_ms = 0;

  /* Stop the countdown */
  time_out_countdown_stop (time_out->lock_countdown);

  /* Unlock the screen */
  time_out_lock_screen_hide (time_out->lock_screen);
}



static void
time_out_postpone (TimeOutLockScreen *lock_screen,
                   TimeOutPlugin     *time_out)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));
  g_return_if_fail (time_out != NULL);

  /* Stop lock countdown */
  time_out_stop_lock_countdown (time_out);

  /* Start break countdown with postpone time */
  time_out_start_break_countdown (time_out, time_out->postpone_countdown_seconds);
}

static void
time_out_lock (TimeOutLockScreen *lock_screen,
               TimeOutPlugin     *time_out)
{
  GError      *error = NULL;
  gboolean     succeed = FALSE;
  gint         exit_status;

  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));
  g_return_if_fail (time_out != NULL);

  /* ungrab seat so lock screen can start */
  time_out_lock_screen_ungrab (time_out->lock_screen);

  /* Lock screen and check for errors */
  succeed = g_spawn_command_line_sync ("xflock4", NULL, NULL, &exit_status , &error);

  if (!succeed)
    xfce_dialog_show_error (NULL, error, _("Failed to lock screen"));

  /* regrab seat */
  time_out_lock_screen_grab (time_out->lock_screen);
}



static void
time_out_resume   (TimeOutLockScreen *lock_screen,
                   TimeOutPlugin     *time_out)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));
  g_return_if_fail (time_out != NULL);

  /* Stop lock countdown */
  time_out_stop_lock_countdown (time_out);

  /* Start break countdown */
  time_out_start_break_countdown (time_out, time_out->break_countdown_seconds);
}


static void
time_out_cancel (TimeOutLockScreen *lock_screen,
                 TimeOutPlugin     *time_out)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));
  g_return_if_fail (time_out != NULL);

  /* Cancel the current break and start a fresh full work interval */
  time_out_stop_lock_countdown (time_out);
  time_out_start_break_countdown (time_out, time_out->break_countdown_seconds);
}


static void 
time_out_break_countdown_update (TimeOutCountdown *countdown,
                                 gint              seconds_remaining,
                                 TimeOutPlugin    *time_out)
{
  GString *long_time_string;

  g_return_if_fail (TIME_OUT_IS_COUNTDOWN (countdown));
  g_return_if_fail (time_out != NULL);

  /* Pre-break notice: show once when the remaining time hits the threshold */
  if (time_out->prebreak_seconds > 0 &&
      !time_out->prebreak_notified &&
      time_out_countdown_get_running (countdown) &&
      time_out->enabled &&
      seconds_remaining > 0 &&
      seconds_remaining <= time_out->prebreak_seconds)
    {
      time_out->prebreak_notified = TRUE;
      time_out_show_prebreak_notice (time_out);
    }

  /* Get the tooltip string (independent of the panel's display mode). The
   * group is named explicitly: with two timers side by side, a bare
   * "Time left: ..." does not say which one is being described. */
  {
    GString *remaining_text =
        time_out_countdown_seconds_to_string (seconds_remaining, TRUE, TRUE, FALSE);
    long_time_string = g_string_new (NULL);
    g_string_printf (long_time_string, _("Next break: %s"), remaining_text->str);
    g_string_free (remaining_text, TRUE);
  }

  /* Set label text: either the remaining time or the clock time of the break */
  time_out_update_panel_time_label (time_out, seconds_remaining);

  /* Update tooltips */
  if (time_out_countdown_get_running (countdown) && time_out->enabled)
    time_out_set_break_tooltip (time_out, long_time_string->str);

  /* Free time strings */
  g_string_free (long_time_string, TRUE);
}



static void 
time_out_break_countdown_finish (TimeOutCountdown *countdown,
                                 TimeOutPlugin    *time_out)
{
  g_return_if_fail (TIME_OUT_IS_COUNTDOWN (countdown));
  g_return_if_fail (time_out != NULL);

  /* Lock the screen and start the lock countdown */
  time_out_start_lock_countdown (time_out);
}


static void 
time_out_lock_countdown_update (TimeOutCountdown *countdown,
                                gint              seconds_remaining,
                                TimeOutPlugin    *time_out)
{
  GString *long_time_string;
  g_return_if_fail (TIME_OUT_IS_COUNTDOWN (countdown));
  g_return_if_fail (time_out != NULL);


  /* During the break itself the group counts the break down, not the next
   * work interval, so it gets its own wording instead of "Next break". */
  long_time_string = time_out_countdown_seconds_to_string (seconds_remaining, TRUE, TRUE, FALSE);
  if (time_out_countdown_get_running (countdown))
    {
      gchar *hint = g_strdup_printf (_("Break: %s left"), long_time_string->str);
      time_out_set_break_tooltip (time_out, hint);
      g_free (hint);
    }

  /* Update lock screen */
  /* The break window always shows h:mm:ss now -- seconds and hours are not
   * optional since the panel's "Display time" switch took over. */
  time_out_lock_screen_set_display_seconds (time_out->lock_screen, TRUE);
  time_out_lock_screen_set_display_hours (time_out->lock_screen, TRUE);
  time_out_lock_screen_set_remaining (time_out->lock_screen, seconds_remaining);
}



/* Ask the desktop's screensaver to take over the screen. Used both by the
 * "Start screensaver" break action and by the still-idle auto-resume path. */
static void
time_out_start_screensaver (void)
{
  GError *error = NULL;

  if (!g_spawn_command_line_async ("xset s activate", &error))
    {
      g_warning ("Failed to start screensaver: %s",
                 error != NULL ? error->message : "unknown error");
      g_clear_error (&error);
    }
}



/* End of a break. With "Resume automatically" the break window closes by
 * itself; if the user is still away at that moment (no mouse/keyboard for at
 * least resume_idle_seconds), locking the desktop back open would be wasteful,
 * so the screensaver is started instead and the work cycle restarts behind it. */
static void 
time_out_lock_countdown_finish (TimeOutCountdown *countdown,
                                TimeOutPlugin    *time_out)
{
  g_return_if_fail (TIME_OUT_IS_COUNTDOWN (countdown));
  g_return_if_fail (time_out != NULL);

  if (time_out->auto_resume)
  {
    gboolean still_away = FALSE;

    /* The decision has to be made before the window is torn down, as that
     * release of the keyboard grab counts as activity on some setups. */
    if (time_out->resume_screensaver)
      {
        gint idle_seconds = time_out_idle_get_seconds ();

        still_away = idle_seconds >= time_out->resume_idle_seconds;
        DBG ("break over, idle %d s (threshold %d s) -> %s",
             idle_seconds, time_out->resume_idle_seconds,
             still_away ? "keep screen covered" : "resume work");
      }

    /* Stop lock countdown (also hides the break window) */
    time_out_stop_lock_countdown (time_out);

    if (still_away)
      {
        time_out_start_screensaver ();
        DBG ("still idle after the break; screensaver started");
      }

    /* Start break countdown */
    time_out_start_break_countdown (time_out, time_out->break_countdown_seconds);
  }
  else
  {
    time_out_lock_screen_set_remaining (time_out->lock_screen, 0);
    time_out_lock_screen_set_allow_postpone (time_out->lock_screen, FALSE);
    time_out_lock_screen_show_resume (time_out->lock_screen, TRUE);
    time_out_lock_screen_set_allow_lock (time_out->lock_screen, FALSE);
  }
}
