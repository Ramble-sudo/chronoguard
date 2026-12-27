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
#include <locale.h>
#include <signal.h>
#include <libxfce4util/libxfce4util.h>
#include <libxfce4ui/libxfce4ui.h>
/* The panel header is only available in the .so build. The standalone build
 * uses the host abstraction instead, so neither libxfce4panel nor its types
 * leak into the shared business code. */
#ifndef CHRONOGUARD_STANDALONE
#include <libxfce4panel/libxfce4panel.h>
#endif

#include "chronoguard.h"
#include "chronoguard-host.h"
#include "chronoguard-countdown.h"
#include "chronoguard-lock-screen.h"
#include "chronoguard-idle.h"
#include "chronoguard-focus.h"
#include "chronoguard-audio.h"
#include "chronoguard-images.h"
#include "chronoguard-messages.h"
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
#define DEFAULT_STRICT_MODE                FALSE /* no postpone / no cancel */
#define DEFAULT_BREAK_ACTION                0    /* 0 = lock window, 1 = screensaver, 2 = image, 3 = video */
/* Running a shell command when a break starts is opt-in: an empty command
 * must never spawn anything, so the switch starts off. */
#define DEFAULT_BREAK_COMMAND_ENABLED     FALSE
#define DEFAULT_SKIP_DISABLE_SECONDS        2    /* disable postpone/cancel for the first 2s of a break */
#define DEFAULT_FADE_IN                    TRUE  /* fade the break window in */
#define DEFAULT_FADE_IN_DURATION_MS        1500  /* fade-in duration in milliseconds */
#define DEFAULT_RANDOM_MESSAGES            TRUE  /* show a random break message */
#define DEFAULT_USE_DEFAULT_MESSAGES       TRUE  /* built-in messages take part in the random draw */
#define DEFAULT_HIDE_BREAK_COUNTDOWN       FALSE /* hide the countdown text in the break window */
#define DEFAULT_HIDE_BREAK_WINDOW         FALSE /* hide the whole message/countdown/button panel during breaks */
/* NULL keeps the built-in bold 12pt message style; 0/0 centres the break
 * window. The position is stored as a percentage of the screen, measured from
 * the screen centre, so 0 means "no shift" and the unit does not depend on the
 * monitor resolution. */
#define DEFAULT_MESSAGE_FONT               NULL
#define DEFAULT_BREAK_WINDOW_X             0
#define DEFAULT_BREAK_WINDOW_Y             0
/* Position is a percentage of half a screen: -100 puts the window centre on the
 * left edge, +100 on the right edge, and +-50 are the centres of the halves.
 * The spin buttons refuse anything outside that, and the value read from the rc
 * file is clamped as well, so a hand edit cannot strand the window off-screen. */
#define BREAK_WINDOW_POS_MIN             (-100)
#define BREAK_WINDOW_POS_MAX               100
/* Nominal break-window size, used only to convert a position stored by 2.2.0
 * (an absolute top-left corner) into the centre offset used from 2.2.1 on. The
 * exact size is not needed: the conversion just has to land close enough that
 * a corner the user picked still reads as that corner. Still used by the
 * 2.2.0-to-percentage path, which goes corner -> offset -> percent in one go. */
#define CORNER_PROBE_W                     360
#define CORNER_PROBE_H                     220
#define DEFAULT_IMAGE_ROTATE_SECONDS       5     /* seconds between image switches, 0 = off */
#define DEFAULT_IMAGE_FADE_MS            500     /* cross-fade between rotating images, 0 = off */
#define IMAGE_FADE_MS_MAX              10000     /* upper bound for the fade-duration spin */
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

/* Break action values. These describe what fills the screen during a break and
 * are stored in the rc file as an integer, so the numeric values must stay
 * stable: new choices are appended, never inserted. Running a command is
 * orthogonal to what is shown, so it has its own switch and can run alongside
 * any of these actions; BREAK_ACTION_NONE ("show nothing, just run the
 * command") is only meaningful together with that switch. */
#define BREAK_ACTION_WINDOW       0
#define BREAK_ACTION_SCREENSAVER  1
#define BREAK_ACTION_IMAGE        2
#define BREAK_ACTION_VIDEO        3
#define BREAK_ACTION_NONE         4   /* nothing on screen: command only */

/* Reasons the break countdown can be held. Independent bits so that, e.g.,
 * leaving fullscreen while still idle cannot resume the countdown. */
#define PAUSE_REASON_IDLE          (1u << 0)
#define PAUSE_REASON_FOCUS         (1u << 1)

/* Defaults for busy-screen detection. On by default, with all three sources
 * enabled; the app list can be edited in the Miscellaneous tab. */
#define DEFAULT_FOCUS_DETECTION         TRUE
#define DEFAULT_FOCUS_DETECT_FULLSCREEN TRUE
#define DEFAULT_FOCUS_DETECT_APPS       TRUE
#define DEFAULT_FOCUS_DETECT_LOCK       TRUE
#define DEFAULT_FOCUS_DETECT_AUDIO      TRUE

/* Messages shown at random during a break are defined in
 * chronoguard-lock-screen.c (bilingual); here we only need the count. */

/* Debug tracing.
 *
 * libxfce4util's xfce-debug.h already defines DBG, and because this project is
 * built without -DDEBUG it expands to a literal no-op:
 *     #define CG_DEBUG (...) G_STMT_START { (void) 0; } G_STMT_END
 * Every CG_DEBUG () in this file was therefore compiled away in every real build,
 * which is why a "my setting is ignored" report had no log to look at. The
 * name is taken, and so is g_debug (with G_LOG_USE_STRUCTURED it is a statement
 * macro that is also a no-op without G_ENABLE_DEBUG), so this uses its own
 * macro calling g_log() directly. g_log() checks G_MESSAGES_DEBUG at run time:
 *     G_MESSAGES_DEBUG=chronoguard xfce4-panel -q; xfce4-panel */
#define CG_DEBUG(fmt, ...) \
  g_log (G_LOG_DOMAIN, G_LOG_LEVEL_DEBUG, "%s: " fmt, __func__, ##__VA_ARGS__)



/* Plugin structure */
struct _TimeOutPlugin
{
  ChronoGuardHost    host;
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
  guint              focus_detect_audio : 1;   /* pause while audio is playing */
  gchar             *focus_app_list;          /* editable WM_CLASS token list */
  guint              strict_mode : 1;         /* disallow postpone and lock buttons */
  gint               idle_threshold_seconds;  /* inactivity time that pauses the timer */
  gint               prebreak_seconds;        /* 0 disables the pre-break notice */
  gint               break_action;            /* BREAK_ACTION_* */
  gchar             *break_image_path;        /* image shown during breaks */
  gchar             *break_image_dir;         /* directory scanned for break images */
  gchar             *break_image_list;        /* newline-separated extra image paths */
  gint               image_rotate_seconds;    /* seconds between image switches, 0 = off */
  gint               image_fade_ms;           /* cross-fade duration between images, 0 = off */
  guint              image_rotate_source;     /* GSource id while a break rotates images */
  GPtrArray         *image_rotation;          /* gchar* paths, built at break start */
  guint              image_rotation_index;    /* index of the image currently shown */
  gchar             *break_video_path;        /* video played during breaks */
  GPid               video_player_pid;        /* external player for break video */
  guint              break_command_enabled : 1; /* run a command at break start */
  gchar             *break_command;           /* command line to run */
  gint               skip_disable_seconds;    /* postpone/cancel disabled period at break start */
  guint              fade_in : 1;             /* fade the break window in */
  gint               fade_in_duration_ms;     /* fade-in duration in milliseconds */
  guint              random_messages : 1;     /* show a random message during breaks */
  guint              use_default_messages : 1; /* built-in messages take part in the draw */
  GArray            *message_groups;           /* ChronoGuardMessageGroup, user-defined */
  gchar             *message_font;             /* Pango font description for break messages */
  gint               break_window_x;           /* break-window position, percent of half
                                                * a screen from the screen centre;
                                                * -50 = middle of the left half */
  gint               break_window_y;           /* same, but +Y = up, +50 = middle of the
                                                * top half */
  guint              hide_break_countdown : 1; /* hide the countdown text in the break window */
  guint              hide_break_window : 1;    /* hide the break panel; keep the selected action */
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
  guint              skip_disable_timeout_id; /* source id to re-enable postpone/cancel */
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
  GtkSettings       *icon_settings;          /* watched for dark/light theme switches */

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
static void           time_out_construct                          (ChronoGuardHost    plugin);
static TimeOutPlugin *time_out_new                                (ChronoGuardHost    plugin);
static void           time_out_free                               (ChronoGuardHost    plugin,
                                                                   TimeOutPlugin     *time_out);
static gboolean       time_out_size_changed                       (ChronoGuardHost    plugin,
                                                                   gint               size,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_mode_changed                       (ChronoGuardHost    plugin,
                                                                   gint mode,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_about                              (ChronoGuardHost    plugin);
static GtkWidget*     time_out_wrap_tab                            (GtkWidget         *page);
static void           time_out_configure                          (ChronoGuardHost    plugin,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_build_message_frame                (GtkWidget         *page,
                                                                   ChronoGuardHost    plugin,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_hide_break_countdown_toggled        (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_hide_break_window_toggled           (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_group_changed              (GtkTreeSelection  *selection,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_sync_group_widgets         (TimeOutPlugin     *time_out);
static void           time_out_message_add_group                  (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_edit_group                 (GtkButton         *widget,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_remove_group               (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_group_renamed              (GtkEntry          *entry,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_group_toggled              (GtkCellRendererToggle *renderer,
                                                                   gchar             *path,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_editor_response            (GtkDialog         *dialog,
                                                                   gint               response_id,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_editor_destroy             (GtkWidget         *widget,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_add_text                   (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_remove_text                (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_import                     (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_message_font_set                   (GtkFontButton     *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_window_position_changed            (GtkSpinButton     *spin_button,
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
static void           time_out_save_cb                            (ChronoGuardHost    plugin,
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
static void           time_out_image_dir_set                     (GtkFileChooserButton *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_image_list_changed                 (GtkTextBuffer     *buffer,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_image_list_add_files               (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_preview_break                      (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_refresh_preview                    (TimeOutPlugin     *time_out);
static void           time_out_preview_ended                      (TimeOutLockScreen *lock_screen,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_image_rotate_changed               (GtkSpinButton     *spin,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_image_fade_changed                 (GtkSpinButton     *spin,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_skip_disable_changed               (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_fade_in_toggled                    (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_break_command_toggled              (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_break_command_changed              (GtkEditable       *editable,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_break_command_update_sensitivity   (TimeOutPlugin     *time_out);
static void           time_out_run_break_command                  (TimeOutPlugin     *time_out);
static void           time_out_fade_duration_changed              (GtkSpinButton     *spin_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_random_messages_toggled            (GtkToggleButton   *toggle_button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_use_default_messages_toggled        (GtkToggleButton   *toggle_button,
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
static void           time_out_focus_app_add_clicked              (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_focus_app_edit_clicked             (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_focus_app_delete_clicked           (GtkButton         *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_video_file_set                     (GtkFileChooserButton *button,
                                                                   TimeOutPlugin     *time_out);
static void           time_out_start_video                        (TimeOutPlugin     *time_out);
static void           time_out_start_image_rotation               (TimeOutPlugin     *time_out);
static void           time_out_stop_image_rotation                (TimeOutPlugin     *time_out);
static void           time_out_stop_video                         (TimeOutPlugin     *time_out);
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



/* Register the plugin. The standalone build supplies its own main() and calls
 * chronoguard_core_construct() instead. */
#ifndef CHRONOGUARD_STANDALONE
XFCE_PANEL_PLUGIN_REGISTER (time_out_construct);
#endif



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
chronoguard_apply_saved_ui_language (ChronoGuardHost plugin)
{
  XfceRc *rc;
  gchar  *filename;
  gint    lang = DEFAULT_UI_LANGUAGE;

  filename = chronoguard_host_config_path (plugin, FALSE);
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

  /* In the standalone build the panel label has no visible parent; mirror the
   * text onto the tray indicator so the countdown is still readable. The Xfce
   * host provides a no-op implementation. */
  {
    const gchar *shown = gtk_label_get_text (GTK_LABEL (time_out->time_label));
    chronoguard_tray_set_label (shown);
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

/* ---- Theme-aware break icon ------------------------------------------
 *
 * The default coffee-cup icon (chronoguard-break.svg) is black so it reads
 * well on a light panel/tray. On a dark desktop theme the same black glyph
 * would vanish, so a second icon is shipped: chronoguard-break-symbolic.svg.
 * GTK recolours "-symbolic" icons to the current foreground colour (white on
 * dark themes); should the environment not recolour them, the file's own
 * fill is white anyway, which is still right for the dark theme where it is
 * selected. Whether the theme is dark is probed from the theme's background
 * colour rather than its name, so custom themes and
 * gtk-application-prefer-dark-theme are handled too. */
static gboolean
chronoguard_theme_is_dark (void)
{
  GtkWidget *probe;
  GdkRGBA    bg = { 0.0, 0.0, 0.0, 1.0 };
  gboolean   dark = FALSE;

  /* A bare label has no parent window, but the style context still resolves
   * the theme's named colours once attached to the default screen's theme. */
  probe = g_object_ref_sink (gtk_label_new (NULL));
  if (gtk_style_context_lookup_color (gtk_widget_get_style_context (probe),
                                      "theme_bg_color", &bg))
    {
      gdouble luminance = 0.2126 * bg.red + 0.7152 * bg.green + 0.0722 * bg.blue;
      dark = luminance < 0.5;
    }
  g_object_unref (probe);

  return dark;
}

/* Name of the icon to use for the current theme: the black glyph on light
 * themes, the GTK-symbolic (recoloured white) variant on dark ones. */
static const gchar *
chronoguard_icon_name_for_theme (const gchar *light_name,
                                 const gchar *symbolic_name)
{
  return chronoguard_theme_is_dark () ? symbolic_name : light_name;
}

/* Name of the break icon to use for the current theme. Shared with the
 * standalone tray front-end (chronoguard-main.c). */
const gchar *
chronoguard_break_icon_name (void)
{
  return chronoguard_icon_name_for_theme ("chronoguard-break",
                                          "chronoguard-break-symbolic");
}

/* Name of the panel's "next reminder" icon for the current theme. */
const gchar *
chronoguard_reminder_icon_name (void)
{
  return chronoguard_icon_name_for_theme ("chronoguard-reminder",
                                          "chronoguard-reminder-symbolic");
}

static void
time_out_update_icons (TimeOutPlugin *time_out)
{
  gint icon_size = chronoguard_host_icon_size (time_out->host);

  if (time_out->panel_icon != NULL)
    {
      gtk_image_set_from_icon_name (GTK_IMAGE (time_out->panel_icon),
                                    chronoguard_break_icon_name (),
                                    GTK_ICON_SIZE_DIALOG);
      gtk_image_set_pixel_size (GTK_IMAGE (time_out->panel_icon), icon_size);
    }
  if (time_out->reminder_icon != NULL)
    {
      gtk_image_set_from_icon_name (GTK_IMAGE (time_out->reminder_icon),
                                    chronoguard_reminder_icon_name (),
                                    GTK_ICON_SIZE_DIALOG);
      gtk_image_set_pixel_size (GTK_IMAGE (time_out->reminder_icon), icon_size);
    }
}

static void
time_out_theme_changed (GObject    *settings,
                        GParamSpec *pspec,
                        gpointer    user_data)
{
  (void) settings;
  (void) pspec;
  time_out_update_icons ((TimeOutPlugin *) user_data);
}

static TimeOutPlugin*
time_out_new (ChronoGuardHost plugin)
{
  TimeOutPlugin *time_out;
  GtkOrientation orientation;

  /* Allocate memory for the plugin structure */
  time_out = g_slice_new0 (TimeOutPlugin);

  /* Store pointer to the plugin */
  time_out->host = plugin;

  /* Enhanced settings defaults (overridden by load_settings) */
  time_out->idle_detection = DEFAULT_IDLE_DETECTION;
  time_out->idle_threshold_seconds = DEFAULT_IDLE_THRESHOLD_SECONDS;
  time_out->focus_detection = TRUE;
  time_out->focus_detect_fullscreen = TRUE;
  time_out->focus_detect_apps = TRUE;
  time_out->focus_detect_screen_lock = TRUE;
  time_out->focus_detect_audio = TRUE;
  time_out->focus_app_list = NULL;
  time_out->prebreak_seconds = DEFAULT_PREBREAK_SECONDS;
  time_out->strict_mode = DEFAULT_STRICT_MODE;
  time_out->break_action = DEFAULT_BREAK_ACTION;
  time_out->hide_break_window = DEFAULT_HIDE_BREAK_WINDOW;
  time_out->break_image_path = NULL;
  time_out->break_image_dir = NULL;
  time_out->break_image_list = NULL;
  time_out->image_rotate_seconds = DEFAULT_IMAGE_ROTATE_SECONDS;
  time_out->image_fade_ms = DEFAULT_IMAGE_FADE_MS;
  time_out->image_rotate_source = 0;
  time_out->image_rotation = NULL;
  time_out->image_rotation_index = 0;
  time_out->message_groups = NULL;
  time_out->message_font = NULL;
  time_out->break_window_x = DEFAULT_BREAK_WINDOW_X;
  time_out->break_window_y = DEFAULT_BREAK_WINDOW_Y;
  time_out->break_video_path = NULL;
  time_out->video_player_pid = 0;
  time_out->break_command_enabled = DEFAULT_BREAK_COMMAND_ENABLED;
  time_out->break_command = NULL;
  time_out->skip_disable_seconds = DEFAULT_SKIP_DISABLE_SECONDS;
  time_out->fade_in = DEFAULT_FADE_IN;
  time_out->fade_in_duration_ms = DEFAULT_FADE_IN_DURATION_MS;
  time_out->random_messages = DEFAULT_RANDOM_MESSAGES;
  time_out->use_default_messages = DEFAULT_USE_DEFAULT_MESSAGES;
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
  time_out->icon_settings = NULL;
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

  /* A preview may start an image rotation or a video player; both belong to
   * the plugin, so the window has to tell it when the preview ends. */
  g_signal_connect (G_OBJECT (time_out->lock_screen), "preview-ended",
                    G_CALLBACK (time_out_preview_ended), time_out);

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
  if (chronoguard_host_get_mode (plugin) == CHRONOGUARD_HOST_HORIZONTAL)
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

  /* Create break-time icon: a coffee cup conveys "time for a break". The
   * white symbolic variant is used automatically on dark themes. */
  time_out->panel_icon = gtk_image_new_from_icon_name (chronoguard_break_icon_name (),
                                                       GTK_ICON_SIZE_DIALOG);
  gtk_image_set_pixel_size (GTK_IMAGE (time_out->panel_icon), chronoguard_host_icon_size (time_out->host));
  gtk_box_pack_start (GTK_BOX (time_out->hvbox), time_out->panel_icon, TRUE, TRUE, 0);
  gtk_widget_show (time_out->panel_icon);

  /* Swap between the black and the white symbolic icons when the user
   * changes theme or toggles "prefer dark" while the plugin is running. */
  time_out->icon_settings = gtk_settings_get_default ();
  if (time_out->icon_settings != NULL)
    {
      g_signal_connect (time_out->icon_settings, "notify::gtk-theme-name",
                        G_CALLBACK (time_out_theme_changed), time_out);
      g_signal_connect (time_out->icon_settings, "notify::gtk-application-prefer-dark-theme",
                        G_CALLBACK (time_out_theme_changed), time_out);
    }

  /* Create label for displaying the remaining time until the next break */
  time_out->time_label = gtk_label_new (_("Inactive"));
  gtk_label_set_xalign (GTK_LABEL (time_out->time_label), 0.5);
  gtk_label_set_yalign (GTK_LABEL (time_out->time_label), 0.5);
  gtk_box_pack_start (GTK_BOX (time_out->hvbox), time_out->time_label, TRUE, TRUE, 0);
  gtk_widget_show (time_out->time_label);

  /* Create the next-reminder icon + countdown label. Use a distinct alarm
   * clock icon so the reminder group is visually separable from the coffee
   * cup next to it; like the break icon it is monochrome black on light
   * themes and a white symbolic variant on dark themes. */
  time_out->reminder_icon = gtk_image_new_from_icon_name (chronoguard_reminder_icon_name (),
                                                          GTK_ICON_SIZE_DIALOG);
  gtk_image_set_pixel_size (GTK_IMAGE (time_out->reminder_icon),
                            chronoguard_host_icon_size (time_out->host));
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
time_out_free (ChronoGuardHost plugin,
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
  chronoguard_audio_shutdown ();

  /* Stop a break video that may still be playing before we tear down */
  time_out_stop_video (time_out);

  /* Free enhanced settings */
  g_free (time_out->break_image_path);
  g_free (time_out->break_image_dir);
  g_free (time_out->break_image_list);
  g_free (time_out->break_video_path);
  g_free (time_out->break_command);
  g_free (time_out->focus_app_list);
  g_free (time_out->message_font);

  /* Stop any rotation still running and release its file list. */
  time_out_stop_image_rotation (time_out);

  /* Release the message groups. The array owns its elements, so a clear
   * func releases their contents and g_array_free releases the block; calling
   * group_free() on an element would free a pointer that is not a heap
   * allocation of its own. */
  if (time_out->message_groups != NULL)
    {
      g_array_free (time_out->message_groups, TRUE);
      time_out->message_groups = NULL;
    }

  /* Stop listening for theme changes before the widgets go away. */
  if (time_out->icon_settings != NULL)
    g_signal_handlers_disconnect_by_data (time_out->icon_settings, time_out);

  /* Destroy the plugin widgets */
  gtk_widget_destroy (time_out->hvbox);

  /* Free the plugin structure */
  g_slice_free (TimeOutPlugin, time_out);
}



/* Bind the translation domain, tolerating a user-level install.
 *
 * PACKAGE_LOCALE_DIR is baked in at build time (${prefix}/share/locale), but
 * the panel plugin is commonly installed into ~/.local instead, where the
 * catalogue lives in ~/.local/share/locale. When the compiled-in directory
 * holds no catalogue gettext silently falls back to the msgid, which shows up
 * as a half-translated UI: the panel's own items stay translated (they come
 * from the panel's domain in /usr/share/locale) while every string of this
 * plugin is English. Probe the candidates and bind to the first one that
 * actually contains a catalogue for this domain. */
static void
chronoguard_setup_textdomain (void)
{
  const gchar *candidates[4];
  gint         i;

  candidates[0] = PACKAGE_LOCALE_DIR;
  candidates[1] = g_get_user_data_dir () != NULL
                  ? g_build_filename (g_get_user_data_dir (), "locale", NULL)
                  : NULL;
  candidates[2] = "/usr/share/locale";
  candidates[3] = NULL;

  for (i = 0; candidates[i] != NULL; i++)
    {
      gchar *probe;

      /* Look for any locale subdirectory holding our catalogue, so a missing
       * zh_CN install does not hide a working de/ or fr/ catalogue. */
      probe = g_build_filename (candidates[i], "zh_CN", "LC_MESSAGES",
                               GETTEXT_PACKAGE ".mo", NULL);
      if (g_file_test (probe, G_FILE_TEST_EXISTS))
        {
          xfce_textdomain (GETTEXT_PACKAGE, candidates[i], "UTF-8");
          g_free (probe);
          return;
        }
      g_free (probe);

      if (g_file_test (candidates[i], G_FILE_TEST_IS_DIR))
        {
          GDir       *dir;
          const gchar *name;
          gboolean    found = FALSE;

          dir = g_dir_open (candidates[i], 0, NULL);
          if (dir != NULL)
            {
              while (!found && (name = g_dir_read_name (dir)) != NULL)
                {
                  gchar *mo = g_build_filename (candidates[i], name,
                                                "LC_MESSAGES",
                                                GETTEXT_PACKAGE ".mo", NULL);
                  found = g_file_test (mo, G_FILE_TEST_EXISTS);
                  g_free (mo);
                }
              g_dir_close (dir);
            }

          if (found)
            {
              xfce_textdomain (GETTEXT_PACKAGE, candidates[i], "UTF-8");
              return;
            }
        }
    }

  /* Nothing found: keep the compiled-in value so the behaviour matches the
   * previous code (msgids are shown untranslated). */
  xfce_textdomain (GETTEXT_PACKAGE, PACKAGE_LOCALE_DIR, "UTF-8");
}


static void
time_out_construct (ChronoGuardHost plugin)
{
  TimeOutPlugin *time_out;
  GtkWidget     *menu_item;

  /* Setup translation domain */
  chronoguard_setup_textdomain ();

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
  chronoguard_host_attach (plugin, time_out->ebox);

  /* Create menu item for adding a timed reminder */
  menu_item = time_out->menu_add_reminder =
      gtk_menu_item_new_with_label (_("Add reminder..."));
  chronoguard_host_menu_insert (plugin, menu_item);
  gtk_widget_show (GTK_WIDGET (menu_item));
  g_signal_connect (G_OBJECT (menu_item), "activate", G_CALLBACK (time_out_add_reminder), time_out);

  /* Create menu item for taking an instant break */
  menu_item = time_out->menu_take_break =
      gtk_menu_item_new_with_label (_("Take a break"));
  chronoguard_host_menu_insert (plugin, menu_item);
  gtk_widget_show (GTK_WIDGET (menu_item));

  /* Connect to the menu item to react on break requests */
  g_signal_connect (G_OBJECT (menu_item), "activate", G_CALLBACK (time_out_take_break), time_out);

  /* Create menu item for resetting the timer */
  menu_item = time_out->menu_reset_timer =
      gtk_menu_item_new_with_label (_("Reset timer"));
  chronoguard_host_menu_insert (plugin, menu_item);
  gtk_widget_show (GTK_WIDGET (menu_item));

  /* Connect to the menu item to react on reset requests */
  g_signal_connect (G_OBJECT (menu_item), "activate", G_CALLBACK (time_out_reset_timer), time_out);

  /* Create menu item for enabling/disabling the countdown */
  menu_item = time_out->menu_enabled =
      gtk_check_menu_item_new_with_label (_("Enabled"));
  chronoguard_host_menu_insert (plugin, menu_item);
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
  chronoguard_host_menu_show_configure (plugin);

  /* Display the about menu item */
  chronoguard_host_menu_show_about (plugin);



  /* Start break countdown if the plugin is active. If state persistence is
   * enabled and a saved running countdown exists, restore its position. */
  if (G_LIKELY (time_out->enabled))
    {
      gint    restored = 0;
      gboolean was_running = FALSE;

      if (time_out->persist_state)
        {
          XfceRc *rc;
          gchar  *filename = chronoguard_host_config_path (plugin, FALSE);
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

  /* Remember the live plugin on the host. The standalone front-end needs it
   * to route menu actions (settings, about) and to flush state on exit. */
  chronoguard_host_set_data (plugin, "chronoguard-time-out", time_out);
}



/* ---- Public entry points for the standalone front-end ---------------- */

/* Build the shared plugin against any host and start all its timers. The Xfce
 * panel build reaches the same code through time_out_construct(). */
gpointer
chronoguard_core_construct (ChronoGuardHost host)
{
  /* time_out_construct() already binds the text domain, applies the saved UI
   * language and starts the timers - do not repeat any of that here. */
  time_out_construct (host);
  return chronoguard_host_get_data (host, "chronoguard-time-out");
}

/* Standalone tray actions. These reuse the exact same handlers the panel's
 * right-click menu uses, so behaviour is identical in both builds. */
void
chronoguard_core_action_take_break (gpointer plugin)
{
  TimeOutPlugin *time_out = plugin;
  GtkWidget *dummy = gtk_menu_item_new ();
  time_out_take_break (GTK_MENU_ITEM (dummy), time_out);
  gtk_widget_destroy (dummy);
}

void
chronoguard_core_action_reset_timer (gpointer plugin)
{
  TimeOutPlugin *time_out = plugin;
  GtkWidget *dummy = gtk_menu_item_new ();
  time_out_reset_timer (GTK_MENU_ITEM (dummy), time_out);
  gtk_widget_destroy (dummy);
}

void
chronoguard_core_action_add_reminder (gpointer plugin)
{
  time_out_add_reminder (NULL, plugin);
}

void
chronoguard_core_action_set_enabled (gpointer plugin, gboolean enabled)
{
  TimeOutPlugin *time_out = plugin;
  GtkWidget *dummy = gtk_check_menu_item_new ();
  gtk_check_menu_item_set_active (GTK_CHECK_MENU_ITEM (dummy), enabled);
  time_out_enabled_toggled (GTK_CHECK_MENU_ITEM (dummy), time_out);
  gtk_widget_destroy (dummy);
}

gboolean
chronoguard_core_is_enabled (gpointer plugin)
{
  return ((TimeOutPlugin *) plugin)->enabled;
}

/* About dialog, independent of the Xfce panel helpers. Plain GTK so the same
 * code serves both builds. */
void
chronoguard_show_about (void)
{
  static const gchar *authors[] =
  {
    "Jannis Pohlmann <jannis@xfce.org>",
    "Florian Rivoal <frivoal@xfce.org>",
    NULL
  };

  gtk_show_about_dialog (NULL,
                         "authors", authors,
                         "comments", _("A break reminder that locks the screen, shows photos or plays a video."),
                         "destroy-with-parent", TRUE,
                         "logo-icon-name", "chronoguard",
                         "program-name", PACKAGE_NAME,
                         "version", VERSION,
                         "translator-credits", _("translator-credits"),
                         "license", "GPL-2.0-or-later",
                         "website", "https://github.com/Ramble-sudo/chronoguard",
                         "copyright", "Copyright \302\251 2007-" COPYRIGHT_YEAR " The ChronoGuard authors",
                         NULL);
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
time_out_size_changed (ChronoGuardHost plugin,
                       gint             size,
                       TimeOutPlugin   *time_out)
{
  g_return_val_if_fail (plugin != NULL, FALSE);
  g_return_val_if_fail (time_out != NULL, FALSE);

  /* Update icon size.  Both icons (break and reminder) must follow the panel
   * size: at plugin creation the panel has not settled on its final icon size
   * yet, so the reminder icon would otherwise stay at its initial, smaller
   * size and look mismatched next to the break icon. */
  gtk_image_set_pixel_size (GTK_IMAGE (time_out->panel_icon),
			    chronoguard_host_icon_size (time_out->host));
  if (time_out->reminder_icon != NULL)
    gtk_image_set_pixel_size (GTK_IMAGE (time_out->reminder_icon),
			      chronoguard_host_icon_size (time_out->host));

  /* Update widget size */
  if (chronoguard_host_get_mode (plugin) == CHRONOGUARD_HOST_HORIZONTAL)
    chronoguard_host_set_size_request (plugin, -1, size);
  else
    chronoguard_host_set_size_request (plugin, size, -1);

  /* We handled the orientation */
  return TRUE;
}



static void
time_out_mode_changed (ChronoGuardHost      plugin,
                       gint                 mode,
                       TimeOutPlugin       *time_out)
{
  g_return_if_fail (plugin != NULL);
  g_return_if_fail (time_out != NULL);

  /* Apply orientation to hvbox */
  gtk_orientable_set_orientation (GTK_ORIENTABLE(time_out->hvbox),
                                  mode == CHRONOGUARD_HOST_HORIZONTAL ?
                                    GTK_ORIENTATION_HORIZONTAL :
                                    GTK_ORIENTATION_VERTICAL);
}

static void
time_out_about (ChronoGuardHost plugin)
{
  (void) plugin;
  chronoguard_show_about ();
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

/* Columns of the group editor's message list: a 1-based index followed by the
 * message text itself. Keeping the index first makes the list easy to scan and
 * refer to, while the text column holds the actual message used by remove. */
enum
{
  MESSAGE_COL_NUMBER,
  MESSAGE_COL_TEXT,
  MESSAGE_N_COLUMNS
};

static void
time_out_message_number_cell_data (GtkTreeViewColumn *column,
                                   GtkCellRenderer   *renderer,
                                   GtkTreeModel      *model,
                                   GtkTreeIter       *iter,
                                   gpointer           user_data)
{
  guint  number;
  gchar *text;

  gtk_tree_model_get (model, iter, MESSAGE_COL_NUMBER, &number, -1);
  text = g_strdup_printf ("%u", number);
  g_object_set (renderer, "text", text, NULL);
  g_free (text);
}

/* Rebuild the per-group text list and its total count. Kept separate because
 * several actions (selecting a group, adding a text, importing a file) all end
 * by needing the same list refreshed. */
static void
time_out_message_group_list_refresh (TimeOutPlugin *time_out)
{
  GtkWidget       *view;
  GtkListStore    *store;
  GtkWidget       *count_label;
  GtkTreeIter      iter;
  GtkTreeSelection *sel;
  ChronoGuardMessageGroup *group = NULL;
  gint             active;
  guint            i;

  view = g_object_get_data (G_OBJECT (time_out->host), "message-text-view");
  if (view == NULL)
    return;

  store = GTK_LIST_STORE (gtk_tree_view_get_model (GTK_TREE_VIEW (view)));
  gtk_list_store_clear (store);

  active = GPOINTER_TO_INT (
      g_object_get_data (G_OBJECT (time_out->host), "message-active-group"));
  if (time_out->message_groups != NULL && active >= 0 &&
      (guint) active < time_out->message_groups->len)
    group = &g_array_index (time_out->message_groups,
                            ChronoGuardMessageGroup, active);

  /* Show how many messages the current group has, even when no group is
   * selected (0). */
  count_label = g_object_get_data (G_OBJECT (time_out->host),
                                   "message-count-label");
  if (count_label != NULL)
    {
      gchar *count_text = g_strdup_printf (
          _("Total: %u"),
          (group != NULL && group->texts != NULL) ? group->texts->len : 0);

      gtk_label_set_text (GTK_LABEL (count_label), count_text);
      g_free (count_text);
    }

  if (group == NULL || group->texts == NULL)
    return;

  for (i = 0; i < group->texts->len; i++)
    {
      gtk_list_store_append (store, &iter);
      gtk_list_store_set (store, &iter,
                          MESSAGE_COL_NUMBER, (guint) (i + 1),
                          MESSAGE_COL_TEXT,
                          (const gchar *) g_ptr_array_index (group->texts, i),
                          -1);
    }

  sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (view));
  gtk_tree_selection_unselect_all (sel);
}

/* Refresh the multi-select group list. The first column is the "use this
 * group" checkbox: several groups can be ticked at once and each ticked group
 * takes part in the random draw. The second column is the editable name. */
static void
time_out_message_groups_refresh (TimeOutPlugin *time_out)
{
  GtkWidget        *view;
  GtkTreeSelection *sel;
  GtkListStore     *store;
  GtkTreeIter       iter;
  GtkTreePath      *path;
  gint              active;
  guint             i;

  view = g_object_get_data (G_OBJECT (time_out->host), "message-group-view");
  if (view == NULL)
    return;

  store = GTK_LIST_STORE (gtk_tree_view_get_model (GTK_TREE_VIEW (view)));
  sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (view));

  g_signal_handlers_block_by_func (sel,
                                   G_CALLBACK (time_out_message_group_changed),
                                   time_out);
  gtk_list_store_clear (store);

  for (i = 0; time_out->message_groups != NULL &&
              i < time_out->message_groups->len; i++)
    {
      ChronoGuardMessageGroup *g =
          &g_array_index (time_out->message_groups, ChronoGuardMessageGroup, i);

      gtk_list_store_append (store, &iter);
      gtk_list_store_set (store, &iter,
                          0, g->enabled,
                          1, g->name != NULL ? g->name : "",
                          -1);
    }

  active = GPOINTER_TO_INT (
      g_object_get_data (G_OBJECT (time_out->host), "message-active-group"));
  if (active < 0 || time_out->message_groups == NULL ||
      (guint) active >= time_out->message_groups->len)
    active = (time_out->message_groups != NULL &&
              time_out->message_groups->len > 0) ? 0 : -1;

  g_object_set_data (G_OBJECT (time_out->host), "message-active-group",
                     GINT_TO_POINTER (active));

  if (active >= 0)
    {
      path = gtk_tree_path_new_from_indices (active, -1);
      gtk_tree_selection_select_path (sel, path);
      gtk_tree_path_free (path);
    }

  g_signal_handlers_unblock_by_func (sel,
                                     G_CALLBACK (time_out_message_group_changed),
                                     time_out);

  time_out_message_sync_group_widgets (time_out);
  time_out_message_group_list_refresh (time_out);
}

/* Persist the groups and refresh the dialog. */
static void
time_out_message_groups_commit (TimeOutPlugin *time_out)
{
  gchar *filename = chronoguard_host_config_path (time_out->host, FALSE);

  if (filename != NULL)
    {
      chronoguard_messages_save (filename, time_out->message_groups);
      g_free (filename);
    }

  time_out_message_groups_refresh (time_out);
}

/* Point the editor's name entry at the selected group. Called whenever the
 * selection changes (and when the editor opens), so editing a group always
 * edits the group the user is looking at. The enabled flag lives in the
 * multi-select list, not in the editor. */
static void
time_out_message_sync_group_widgets (TimeOutPlugin *time_out)
{
  GtkWidget *entry;
  gint       active;

  active = GPOINTER_TO_INT (
      g_object_get_data (G_OBJECT (time_out->host), "message-active-group"));

  if (time_out->message_groups == NULL || active < 0 ||
      (guint) active >= time_out->message_groups->len)
    return;

  {
    ChronoGuardMessageGroup *group =
        &g_array_index (time_out->message_groups, ChronoGuardMessageGroup, active);

    entry = g_object_get_data (G_OBJECT (time_out->host),
                               "message-group-name-entry");
    if (entry != NULL)
      {
        /* Block the "changed" handler so filling the entry in does not write
         * the name straight back as if the user had typed it. */
        g_signal_handlers_block_by_func (entry,
                                         G_CALLBACK (time_out_message_group_renamed),
                                         time_out);
        gtk_entry_set_text (GTK_ENTRY (entry),
                            group->name != NULL ? group->name : "");
        g_signal_handlers_unblock_by_func (entry,
                                           G_CALLBACK (time_out_message_group_renamed),
                                           time_out);
      }

  }
}

/* The row selected in the multi-select list is the group being edited. */
static void
time_out_message_group_changed (GtkTreeSelection *selection,
                                TimeOutPlugin    *time_out)
{
  GtkTreeModel *model;
  GtkTreeIter   iter;
  gint          active = -1;

  if (gtk_tree_selection_get_selected (selection, &model, &iter))
    {
      GtkTreePath *path = gtk_tree_model_get_path (model, &iter);

      if (path != NULL)
        {
          active = gtk_tree_path_get_indices (path)[0];
          gtk_tree_path_free (path);
        }
    }

  g_object_set_data (G_OBJECT (time_out->host), "message-active-group",
                     GINT_TO_POINTER (active));
  time_out_message_sync_group_widgets (time_out);
  time_out_message_group_list_refresh (time_out);
}

static void
time_out_message_add_group (GtkButton     *button,
                            TimeOutPlugin *time_out)
{
  ChronoGuardMessageGroup *group;
  guint new_index;

  if (time_out->message_groups == NULL)
    {
      time_out->message_groups = g_array_new (FALSE, FALSE,
                                              sizeof (ChronoGuardMessageGroup));
      /* The array owns its elements, so tell it how to release their
       * contents. Without this the names and texts leak when the array is
       * freed. */
      g_array_set_clear_func (time_out->message_groups,
                              (GDestroyNotify) chronoguard_messages_group_clear);
    }

  group = chronoguard_messages_group_new (_("New group"));
  g_array_append_val (time_out->message_groups, *group);
  g_free (group);

  new_index = time_out->message_groups->len - 1;
  g_object_set_data (G_OBJECT (time_out->host), "message-active-group",
                     GINT_TO_POINTER ((gint) new_index));

  time_out_message_groups_commit (time_out);

  /* A new group is configured in its own window. Keeping the editor out of
   * the main tab is what makes the tab readable with many groups. */
  time_out_message_edit_group (NULL, time_out);
}

/* Forget the widget pointers owned by the editor dialog when it goes away.
 * Leaving them set would make later refreshes write into freed widgets. */
static void
time_out_message_editor_destroy (GtkWidget     *widget,
                                 TimeOutPlugin *time_out)
{
  g_object_set_data (G_OBJECT (time_out->host), "message-editor-dialog", NULL);
  g_object_set_data (G_OBJECT (time_out->host), "message-group-name-entry", NULL);
  g_object_set_data (G_OBJECT (time_out->host), "message-count-label", NULL);
  g_object_set_data (G_OBJECT (time_out->host), "message-text-view", NULL);
  g_object_set_data (G_OBJECT (time_out->host), "message-text-entry", NULL);
}

static void
time_out_message_editor_response (GtkDialog     *dialog,
                                  gint           response_id,
                                  TimeOutPlugin *time_out)
{
  gtk_widget_destroy (GTK_WIDGET (dialog));
}

/* Open the group editor in a separate window. Changes are applied as they are
 * made (the same immediate-save behaviour as the rest of the dialog), so the
 * Close button never has to decide which edits to keep. */
static void
time_out_message_edit_group (GtkButton     *widget,
                             TimeOutPlugin *time_out)
{
  GtkWidget        *dialog;
  GtkWidget        *content;
  GtkWidget        *grid;
  GtkWidget        *label;
  GtkWidget        *count_label;
  GtkWidget        *entry;
  GtkWidget        *view;
  GtkWidget        *scroll;
  GtkWidget        *text_view;
  GtkWidget        *button_box;
  GtkWidget        *button;
  GtkListStore     *store;
  GtkCellRenderer  *renderer;
  GtkTreeViewColumn *column;
  ChronoGuardMessageGroup *group;
  gint              active;

  active = GPOINTER_TO_INT (
      g_object_get_data (G_OBJECT (time_out->host), "message-active-group"));
  if (time_out->message_groups == NULL || active < 0 ||
      (guint) active >= time_out->message_groups->len)
    return;

  group = &g_array_index (time_out->message_groups,
                          ChronoGuardMessageGroup, active);

  /* One editor at a time; a second click just raises the existing window. */
  dialog = g_object_get_data (G_OBJECT (time_out->host),
                              "message-editor-dialog");
  if (dialog != NULL)
    {
      gtk_window_present (GTK_WINDOW (dialog));
      return;
    }

  dialog = gtk_dialog_new_with_buttons (_("Edit message group"),
      GTK_WINDOW (time_out->settings_dialog),
      GTK_DIALOG_DESTROY_WITH_PARENT,
      _("_Close"), GTK_RESPONSE_CLOSE,
      NULL);
  gtk_window_set_default_size (GTK_WINDOW (dialog), 600, 560);
  gtk_window_set_position (GTK_WINDOW (dialog), GTK_WIN_POS_CENTER_ON_PARENT);
  g_object_set_data (G_OBJECT (time_out->host), "message-editor-dialog",
                     dialog);
  g_signal_connect (dialog, "response",
                    G_CALLBACK (time_out_message_editor_response), time_out);
  g_signal_connect (dialog, "destroy",
                    G_CALLBACK (time_out_message_editor_destroy), time_out);

  content = gtk_dialog_get_content_area (GTK_DIALOG (dialog));
  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 8);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
  gtk_container_set_border_width (GTK_CONTAINER (grid), 12);
  gtk_container_add (GTK_CONTAINER (content), grid);

  /* Group name */
  label = gtk_label_new (_("Group name:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 0, 1, 1);

  entry = gtk_entry_new ();
  gtk_entry_set_text (GTK_ENTRY (entry), group->name != NULL ? group->name : "");
  g_signal_connect (entry, "changed",
                    G_CALLBACK (time_out_message_group_renamed), time_out);
  gtk_widget_set_hexpand (entry, TRUE);
  gtk_grid_attach (GTK_GRID (grid), entry, 1, 0, 1, 1);
  g_object_set_data (G_OBJECT (time_out->host), "message-group-name-entry",
                     entry);

  /* Messages already in the group, with a live total on the right */
  label = gtk_label_new (_("Messages:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_widget_set_valign (label, GTK_ALIGN_START);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 1, 1, 1);

  count_label = gtk_label_new ("");
  gtk_label_set_xalign (GTK_LABEL (count_label), 1);
  gtk_widget_set_valign (count_label, GTK_ALIGN_START);
  gtk_grid_attach (GTK_GRID (grid), count_label, 1, 1, 1, 1);
  g_object_set_data (G_OBJECT (time_out->host), "message-count-label",
                     count_label);

  store = gtk_list_store_new (MESSAGE_N_COLUMNS, G_TYPE_UINT, G_TYPE_STRING);
  view = gtk_tree_view_new_with_model (GTK_TREE_MODEL (store));
  g_object_unref (store);

  /* 1-based number column, right-aligned so 1..9 and 10..99 line up. */
  renderer = gtk_cell_renderer_text_new ();
  g_object_set (renderer, "xalign", 1.0, "xpad", 6, NULL);
  column = gtk_tree_view_column_new ();
  gtk_tree_view_column_pack_start (column, renderer, FALSE);
  gtk_tree_view_column_set_cell_data_func (column, renderer,
                                           time_out_message_number_cell_data,
                                           NULL, NULL);
  gtk_tree_view_column_set_sizing (column, GTK_TREE_VIEW_COLUMN_FIXED);
  gtk_tree_view_column_set_fixed_width (column, 46);
  gtk_tree_view_column_set_min_width (column, 46);
  gtk_tree_view_append_column (GTK_TREE_VIEW (view), column);

  renderer = gtk_cell_renderer_text_new ();
  g_object_set (renderer, "wrap-mode", PANGO_WRAP_WORD_CHAR,
                "wrap-width", 440, NULL);
  column = gtk_tree_view_column_new_with_attributes (_("Text"), renderer,
                                                     "text", MESSAGE_COL_TEXT,
                                                     NULL);
  gtk_tree_view_column_set_expand (column, TRUE);
  gtk_tree_view_append_column (GTK_TREE_VIEW (view), column);
  gtk_tree_view_set_headers_visible (GTK_TREE_VIEW (view), FALSE);

  scroll = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroll),
                                  GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (scroll),
                                       GTK_SHADOW_IN);
  gtk_scrolled_window_set_min_content_height (GTK_SCROLLED_WINDOW (scroll), 180);
  gtk_container_add (GTK_CONTAINER (scroll), view);
  gtk_widget_set_hexpand (scroll, TRUE);
  gtk_grid_attach (GTK_GRID (grid), scroll, 0, 2, 2, 1);
  g_object_set_data (G_OBJECT (time_out->host), "message-text-view", view);

  /* A multi-line text view, so one added entry can be a poem rather than a
   * single line. The whole buffer, newlines included, becomes one message. */
  text_view = gtk_text_view_new ();
  gtk_text_view_set_wrap_mode (GTK_TEXT_VIEW (text_view), GTK_WRAP_WORD_CHAR);
  scroll = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroll),
                                  GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (scroll),
                                       GTK_SHADOW_IN);
  gtk_scrolled_window_set_min_content_height (GTK_SCROLLED_WINDOW (scroll), 90);
  gtk_container_add (GTK_CONTAINER (scroll), text_view);
  gtk_widget_set_hexpand (scroll, TRUE);
  gtk_grid_attach (GTK_GRID (grid), scroll, 0, 3, 2, 1);
  g_object_set_data (G_OBJECT (time_out->host), "message-text-entry",
                     text_view);

  label = gtk_label_new (
      _("One entry is one message and may span several lines. When importing "
        "a file, put a line containing --- between messages to keep multi-line "
        "ones together; without it each line is a separate message."));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 4, 2, 1);

  button_box = gtk_button_box_new (GTK_ORIENTATION_HORIZONTAL);
  gtk_button_box_set_layout (GTK_BUTTON_BOX (button_box), GTK_BUTTONBOX_END);
  gtk_box_set_spacing (GTK_BOX (button_box), 6);

  button = gtk_button_new_with_label (_("Add"));
  g_signal_connect (button, "clicked",
                    G_CALLBACK (time_out_message_add_text), time_out);
  gtk_container_add (GTK_CONTAINER (button_box), button);

  button = gtk_button_new_with_label (_("Remove"));
  g_signal_connect (button, "clicked",
                    G_CALLBACK (time_out_message_remove_text), time_out);
  gtk_container_add (GTK_CONTAINER (button_box), button);

  button = gtk_button_new_with_label (_("Import from file..."));
  g_signal_connect (button, "clicked",
                    G_CALLBACK (time_out_message_import), time_out);
  gtk_container_add (GTK_CONTAINER (button_box), button);

  gtk_grid_attach (GTK_GRID (grid), button_box, 0, 5, 2, 1);

  gtk_widget_show_all (dialog);
  time_out_message_sync_group_widgets (time_out);
  time_out_message_group_list_refresh (time_out);
}

static void
time_out_message_remove_group (GtkButton     *button,
                               TimeOutPlugin *time_out)
{
  gint active;

  active = GPOINTER_TO_INT (
      g_object_get_data (G_OBJECT (time_out->host), "message-active-group"));

  if (time_out->message_groups == NULL || active < 0 ||
      (guint) active >= time_out->message_groups->len)
    return;

  {
    ChronoGuardMessageGroup *group =
        &g_array_index (time_out->message_groups, ChronoGuardMessageGroup, active);

    /* The element lives inside the array, so release its contents and let
     * remove_index drop the slot; group_free() would free an interior
     * pointer and abort. */
    chronoguard_messages_group_clear (group);
  }
  g_array_remove_index (time_out->message_groups, (guint) active);

  if ((guint) active >= time_out->message_groups->len)
    active = (gint) time_out->message_groups->len - 1;

  g_object_set_data (G_OBJECT (time_out->host), "message-active-group",
                     GINT_TO_POINTER (active));

  time_out_message_groups_commit (time_out);
}

static void
time_out_message_group_renamed (GtkEntry      *entry,
                                TimeOutPlugin *time_out)
{
  gint active;

  active = GPOINTER_TO_INT (
      g_object_get_data (G_OBJECT (time_out->host), "message-active-group"));

  if (time_out->message_groups == NULL || active < 0 ||
      (guint) active >= time_out->message_groups->len)
    return;

  {
    ChronoGuardMessageGroup *group =
        &g_array_index (time_out->message_groups, ChronoGuardMessageGroup, active);

    g_free (group->name);
    group->name = g_strdup (gtk_entry_get_text (entry));
  }

  time_out_message_groups_commit (time_out);
}

/* A checkbox in the group list was clicked. The renderer tells us the path,
 * so any row can be toggled without changing which group is being edited. */
static void
time_out_message_group_toggled (GtkCellRendererToggle *renderer,
                                gchar                 *path_string,
                                TimeOutPlugin         *time_out)
{
  GtkTreePath *path;
  gint         index;

  if (time_out->message_groups == NULL || path_string == NULL)
    return;

  path = gtk_tree_path_new_from_string (path_string);
  if (path == NULL)
    return;

  index = gtk_tree_path_get_indices (path)[0];
  gtk_tree_path_free (path);

  if (index < 0 || (guint) index >= time_out->message_groups->len)
    return;

  {
    ChronoGuardMessageGroup *group =
        &g_array_index (time_out->message_groups, ChronoGuardMessageGroup, index);

    group->enabled = !group->enabled;
  }

  time_out_message_groups_commit (time_out);
}

/* Add the whole text buffer as one message. Because the editor uses a
 * multi-line view, a poem pasted in stays a single entry instead of being
 * split into lines. Surrounding blank lines are trimmed; the internal ones
 * (between stanzas) are preserved. */
static void
time_out_message_add_text (GtkButton     *button,
                           TimeOutPlugin *time_out)
{
  GtkWidget     *text_view;
  GtkTextBuffer *buffer;
  GtkTextIter    start;
  GtkTextIter    end;
  gint           active;
  gchar         *text;

  text_view = g_object_get_data (G_OBJECT (time_out->host),
                                 "message-text-entry");
  if (text_view == NULL)
    return;

  active = GPOINTER_TO_INT (
      g_object_get_data (G_OBJECT (time_out->host), "message-active-group"));

  if (time_out->message_groups == NULL || active < 0 ||
      (guint) active >= time_out->message_groups->len)
    return;

  buffer = gtk_text_view_get_buffer (GTK_TEXT_VIEW (text_view));
  gtk_text_buffer_get_bounds (buffer, &start, &end);
  text = g_strstrip (gtk_text_buffer_get_text (buffer, &start, &end, FALSE));

  if (text == NULL || *text == '\0')
    {
      g_free (text);
      return;
    }

  {
    ChronoGuardMessageGroup *group =
        &g_array_index (time_out->message_groups, ChronoGuardMessageGroup, active);

    /* The buffer text is already a fresh allocation, so the array can own it. */
    g_ptr_array_add (group->texts, text);
  }

  gtk_text_buffer_set_text (buffer, "", -1);
  time_out_message_groups_commit (time_out);
}

/* Remove the selected message from the active group. */
static void
time_out_message_remove_text (GtkButton     *button,
                              TimeOutPlugin *time_out)
{
  GtkWidget        *view;
  GtkTreeSelection *sel;
  GtkTreeModel     *model;
  GtkTreeIter       iter;
  gchar            *text;
  gint              active;

  view = g_object_get_data (G_OBJECT (time_out->host), "message-text-view");
  if (view == NULL)
    return;

  sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (view));
  if (!gtk_tree_selection_get_selected (sel, &model, &iter))
    return;

  gtk_tree_model_get (model, &iter, MESSAGE_COL_TEXT, &text, -1);

  active = GPOINTER_TO_INT (
      g_object_get_data (G_OBJECT (time_out->host), "message-active-group"));

  if (text != NULL && time_out->message_groups != NULL && active >= 0 &&
      (guint) active < time_out->message_groups->len)
    {
      ChronoGuardMessageGroup *group =
          &g_array_index (time_out->message_groups, ChronoGuardMessageGroup, active);
      guint i;

      for (i = 0; i < group->texts->len; i++)
        {
          if (g_strcmp0 ((const gchar *) g_ptr_array_index (group->texts, i),
                         text) == 0)
            {
              g_ptr_array_remove_index (group->texts, i);
              break;
            }
        }
    }

  g_free (text);
  time_out_message_groups_commit (time_out);
}

static void
time_out_message_import (GtkButton     *button,
                         TimeOutPlugin *time_out)
{
  GtkWidget *chooser;
  GtkWidget *parent;
  gint       active;
  gint       added;

  active = GPOINTER_TO_INT (
      g_object_get_data (G_OBJECT (time_out->host), "message-active-group"));

  if (time_out->message_groups == NULL || active < 0 ||
      (guint) active >= time_out->message_groups->len)
    return;

  /* Import is launched from the group editor when it is open; keep the file
   * chooser in front of that window rather than the settings dialog behind. */
  parent = g_object_get_data (G_OBJECT (time_out->host),
                              "message-editor-dialog");
  if (parent == NULL)
    parent = time_out->settings_dialog;

  chooser = gtk_file_chooser_dialog_new (_("Import messages"),
                                         GTK_WINDOW (parent),
                                         GTK_FILE_CHOOSER_ACTION_OPEN,
                                         _("_Cancel"), GTK_RESPONSE_CANCEL,
                                         _("_Open"), GTK_RESPONSE_ACCEPT,
                                         NULL);
  gtk_file_chooser_set_local_only (GTK_FILE_CHOOSER (chooser), TRUE);

  if (gtk_dialog_run (GTK_DIALOG (chooser)) == GTK_RESPONSE_ACCEPT)
    {
      gchar *path = gtk_file_chooser_get_filename (GTK_FILE_CHOOSER (chooser));

      if (path != NULL)
        {
          ChronoGuardMessageGroup *group =
              &g_array_index (time_out->message_groups,
                              ChronoGuardMessageGroup, active);
          GError *error = NULL;

          added = chronoguard_messages_import_file (group, path, &error);
          if (added < 0)
            {
              GtkWidget *msg = gtk_message_dialog_new (
                  GTK_WINDOW (parent),
                  GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE,
                  _("Could not read the file: %s"),
                  error != NULL ? error->message : _("unknown error"));
              gtk_dialog_run (GTK_DIALOG (msg));
              gtk_widget_destroy (msg);
              g_clear_error (&error);
            }
          else
            {
              time_out_message_groups_commit (time_out);
            }

          g_free (path);
        }
    }

  gtk_widget_destroy (chooser);
}

/* Build the "Break message" frame on the Break content tab. Layout:
 *   - display switches (countdown visibility first, then random messages)
 *   - message font and break-window position
 *   - a multi-select list of message groups with New / Edit / Remove buttons
 * Per-group editing lives in its own window (time_out_message_edit_group),
 * which keeps this tab readable even with many groups. */
static void
time_out_build_message_frame (GtkWidget       *page,
                              ChronoGuardHost plugin,
                              TimeOutPlugin   *time_out)
{
  GtkWidget         *framebox;
  GtkWidget         *bin;
  GtkWidget         *grid;
  GtkWidget         *label;
  GtkWidget         *checkbutton;
  GtkWidget         *font_button;
  GtkWidget         *spin;
  GtkWidget         *button_box;
  GtkWidget         *button;
  GtkWidget         *view;
  GtkWidget         *scroll;
  GtkListStore      *store;
  GtkCellRenderer   *renderer;
  GtkTreeViewColumn *column;
  GtkTreeSelection  *selection;

  /* --- Display switches --- */
  framebox = xfce_gtk_frame_box_new (_("Break message"), &bin);
  gtk_container_set_border_width (GTK_CONTAINER (framebox), 6);
  gtk_box_pack_start (GTK_BOX (page), framebox, FALSE, TRUE, 0);
  gtk_widget_show (framebox);

  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
  gtk_container_add (GTK_CONTAINER (bin), grid);
  gtk_widget_show (grid);

  /* Hiding the countdown sits above the random-message switch now. */
  checkbutton = gtk_check_button_new_with_label (
      _("Hide the countdown on the break window"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->hide_break_countdown);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_hide_break_countdown_toggled), time_out);
  gtk_widget_set_tooltip_text (checkbutton,
      _("Hides the remaining-time text only. The window still closes by itself "
        "when the break is over, so the break cannot be missed."));
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 0, 2, 1);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (
      _("Show a random message during breaks"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->random_messages);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_random_messages_toggled), time_out);
  gtk_widget_set_tooltip_text (checkbutton,
      _("Show a message on the break window. Which messages appear is decided "
        "by the source switches below and the ticked groups."));
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 1, 2, 1);
  gtk_widget_show (checkbutton);

  /* Built-in messages are now an opt-in source. Untick this together with all
   * custom groups to show nothing; leave only this ticked for defaults only. */
  checkbutton = gtk_check_button_new_with_label (
      _("Use the built-in default messages"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->use_default_messages);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_use_default_messages_toggled), time_out);
  gtk_widget_set_tooltip_text (checkbutton,
      _("Include the 6 built-in messages in the random draw. Untick to use "
        "only your own groups; keep only this ticked to use only the defaults."));
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 2, 2, 1);
  gtk_widget_show (checkbutton);

  /* --- Message font (family, style and size in one Pango string) --- */
  label = gtk_label_new (_("Message font:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 3, 1, 1);
  gtk_widget_show (label);

  font_button = gtk_font_button_new ();
  {
    PangoFontDescription *desc =
        pango_font_description_from_string (
            time_out->message_font != NULL ? time_out->message_font
                                           : "Sans Bold 12");
    /* Set the font before connecting "font-set", so constructing the dialog
     * never writes a default back into the rc file. */
    gtk_font_chooser_set_font_desc (GTK_FONT_CHOOSER (font_button), desc);
    pango_font_description_free (desc);
  }
  gtk_font_button_set_title (GTK_FONT_BUTTON (font_button),
                             _("Choose message font"));
  g_signal_connect (font_button, "font-set",
                    G_CALLBACK (time_out_message_font_set), time_out);
  gtk_widget_set_hexpand (font_button, TRUE);
  gtk_grid_attach (GTK_GRID (grid), font_button, 1, 3, 1, 1);
  gtk_widget_show (font_button);

  /* --- Break window position --- */
  label = gtk_label_new (_("Break window position:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_widget_set_valign (label, GTK_ALIGN_START);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 4, 1, 1);
  gtk_widget_show (label);

  {
    GtkWidget *pos_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);

    label = gtk_label_new (_("X:"));
    gtk_container_add (GTK_CONTAINER (pos_box), label);
    gtk_widget_show (label);

    /* Percentages rather than pixels: a percentage reads the same on every
     * monitor, so "50" means the middle of the right half whether the screen
     * is 1920 or 3840 wide. Step 5 keeps the arrows usable (20 presses from
     * edge to edge) while the field accepts any whole number typed into it,
     * so an exact 33 is one keystroke away. */
    spin = gtk_spin_button_new_with_range (BREAK_WINDOW_POS_MIN,
                                           BREAK_WINDOW_POS_MAX, 5);
    gtk_spin_button_set_digits (GTK_SPIN_BUTTON (spin), 0);
    gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->break_window_x);
    g_object_set_data (G_OBJECT (spin), "position-axis", GINT_TO_POINTER (0));
    g_signal_connect (spin, "value-changed",
                      G_CALLBACK (time_out_window_position_changed), time_out);
    gtk_container_add (GTK_CONTAINER (pos_box), spin);
    gtk_widget_show (spin);

    label = gtk_label_new ("%");
    gtk_container_add (GTK_CONTAINER (pos_box), label);
    gtk_widget_show (label);

    label = gtk_label_new (_("Y:"));
    gtk_container_add (GTK_CONTAINER (pos_box), label);
    gtk_widget_show (label);

    spin = gtk_spin_button_new_with_range (BREAK_WINDOW_POS_MIN,
                                           BREAK_WINDOW_POS_MAX, 5);
    gtk_spin_button_set_digits (GTK_SPIN_BUTTON (spin), 0);
    gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->break_window_y);
    g_object_set_data (G_OBJECT (spin), "position-axis", GINT_TO_POINTER (1));
    g_signal_connect (spin, "value-changed",
                      G_CALLBACK (time_out_window_position_changed), time_out);
    gtk_container_add (GTK_CONTAINER (pos_box), spin);
    gtk_widget_show (spin);

    label = gtk_label_new ("%");
    gtk_container_add (GTK_CONTAINER (pos_box), label);
    gtk_widget_show (label);

    gtk_grid_attach (GTK_GRID (grid), pos_box, 1, 4, 1, 1);
    gtk_widget_show (pos_box);
  }

  label = gtk_label_new (
      _("Position as a percentage of the screen, measured from its centre to "
        "the centre of the window. X: -100 is the left edge, 0 the middle, "
        "+100 the right edge, so +50 is the middle of the right half. "
        "Y counts upwards: +100 is the top edge, +50 the middle of the top "
        "half, -50 the middle of the bottom half. The window never leaves "
        "the screen."));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
  gtk_grid_attach (GTK_GRID (grid), label, 1, 5, 1, 1);
  gtk_widget_show (label);

  /* --- Message quote groups (several can be ticked at once) --- */
  framebox = xfce_gtk_frame_box_new (_("Message quote groups"), &bin);
  gtk_container_set_border_width (GTK_CONTAINER (framebox), 6);
  gtk_box_pack_start (GTK_BOX (page), framebox, FALSE, TRUE, 0);
  gtk_widget_show (framebox);

  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
  gtk_container_add (GTK_CONTAINER (bin), grid);
  gtk_widget_show (grid);

  label = gtk_label_new (
      _("Tick the groups to use. Messages from all ticked groups are mixed with the "
        "built-in defaults (if enabled above) into the random draw."));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 0, 2, 1);
  gtk_widget_show (label);

  store = gtk_list_store_new (2, G_TYPE_BOOLEAN, G_TYPE_STRING);
  view = gtk_tree_view_new_with_model (GTK_TREE_MODEL (store));
  g_object_unref (store);
  gtk_tree_view_set_headers_visible (GTK_TREE_VIEW (view), FALSE);

  renderer = gtk_cell_renderer_toggle_new ();
  g_signal_connect (renderer, "toggled",
                    G_CALLBACK (time_out_message_group_toggled), time_out);
  column = gtk_tree_view_column_new_with_attributes ("", renderer,
                                                     "active", 0, NULL);
  gtk_tree_view_append_column (GTK_TREE_VIEW (view), column);

  renderer = gtk_cell_renderer_text_new ();
  column = gtk_tree_view_column_new_with_attributes ("", renderer,
                                                     "text", 1, NULL);
  gtk_tree_view_append_column (GTK_TREE_VIEW (view), column);

  selection = gtk_tree_view_get_selection (GTK_TREE_VIEW (view));
  g_signal_connect (selection, "changed",
                    G_CALLBACK (time_out_message_group_changed), time_out);

  scroll = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scroll),
                                  GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (scroll),
                                       GTK_SHADOW_IN);
  gtk_scrolled_window_set_min_content_height (GTK_SCROLLED_WINDOW (scroll), 130);
  gtk_container_add (GTK_CONTAINER (scroll), view);
  gtk_widget_set_hexpand (scroll, TRUE);
  gtk_grid_attach (GTK_GRID (grid), scroll, 0, 1, 2, 1);
  gtk_widget_show (view);
  gtk_widget_show (scroll);
  chronoguard_host_set_data (plugin, "message-group-view", view);

  button_box = gtk_button_box_new (GTK_ORIENTATION_HORIZONTAL);
  gtk_button_box_set_layout (GTK_BUTTON_BOX (button_box), GTK_BUTTONBOX_END);
  gtk_box_set_spacing (GTK_BOX (button_box), 6);

  button = gtk_button_new_with_label (_("New group"));
  g_signal_connect (button, "clicked",
                    G_CALLBACK (time_out_message_add_group), time_out);
  gtk_container_add (GTK_CONTAINER (button_box), button);
  gtk_widget_show (button);

  button = gtk_button_new_with_label (_("Edit group"));
  g_signal_connect (button, "clicked",
                    G_CALLBACK (time_out_message_edit_group), time_out);
  gtk_container_add (GTK_CONTAINER (button_box), button);
  gtk_widget_show (button);

  button = gtk_button_new_with_label (_("Remove group"));
  g_signal_connect (button, "clicked",
                    G_CALLBACK (time_out_message_remove_group), time_out);
  gtk_container_add (GTK_CONTAINER (button_box), button);
  gtk_widget_show (button);

  gtk_grid_attach (GTK_GRID (grid), button_box, 0, 2, 2, 1);
  gtk_widget_show (button_box);

  /* Fill the group list from the loaded configuration. */
  time_out_message_groups_refresh (time_out);
}

static void
time_out_configure (ChronoGuardHost plugin,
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
  GtkWidget *list;
  GtkWidget *button_box;
  GtkWidget *button;
  GtkWidget *resume_check;
  GtkWidget *resume_label;
  GtkWidget *image_view;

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

  chronoguard_host_set_data (plugin, "dialog", dialog);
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
  chronoguard_host_set_data (plugin, "break-countdown-minutes-spin", spin);
  spin = gtk_spin_button_new_with_range (0, 59, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->break_countdown_seconds % 60);
  gtk_grid_attach (GTK_GRID (grid), spin, 2, 1, 1, 1);
  gtk_widget_set_hexpand (spin, TRUE);
  gtk_widget_show (spin);
  chronoguard_host_set_data (plugin, "break-countdown-seconds-spin", spin);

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

  checkbutton = gtk_check_button_new_with_label (_("Strict mode (no postpone or cancel)"));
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
  chronoguard_host_set_data (plugin, "idle-detection-check", checkbutton);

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

  label = gtk_label_new (_("Postpone/cancel disabled period (seconds):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 3, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (0, 120, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->skip_disable_seconds);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_skip_disable_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 3, 1, 1);
  gtk_widget_show (spin);

  checkbutton = gtk_check_button_new_with_label (_("Persist the internal state"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->persist_state);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_persist_state_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 4, 2, 1);
  gtk_widget_show (checkbutton);

  label = gtk_label_new (_("Cancel window (seconds, 0 = whole break):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 5, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (0, 600, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->cancel_window_seconds);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_cancel_window_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 5, 1, 1);
  gtk_widget_show (spin);

  label = gtk_label_new (_("Postpone window (seconds, 0 = whole break):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 6, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (0, 600, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->postpone_window_seconds);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_postpone_window_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 6, 1, 1);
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
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 7, 2, 1);
  gtk_widget_show (checkbutton);
  chronoguard_host_set_data (plugin, "resume-screensaver-check", checkbutton);

  label = gtk_label_new (_("Count as idle after (seconds):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 8, 1, 1);
  gtk_widget_show (label);
  resume_label = label;
  spin = gtk_spin_button_new_with_range (1, 3600, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->resume_idle_seconds);
  g_signal_connect (spin, "value-changed",
                    G_CALLBACK (time_out_resume_idle_seconds_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 8, 1, 1);
  gtk_widget_set_hexpand (spin, TRUE);
  gtk_widget_show (spin);
  chronoguard_host_set_data (plugin, "resume-idle-seconds-spin", spin);
  /* The option only matters for an automatic resume, and the threshold only
   * matters when the option is enabled. */
  gtk_widget_set_sensitive (resume_check, time_out->auto_resume);
  gtk_widget_set_sensitive (resume_label, time_out->auto_resume &&
                                           time_out->resume_screensaver);
  gtk_widget_set_sensitive (spin, time_out->auto_resume &&
                                  time_out->resume_screensaver);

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
   * Tab 4: Break action (what a break shows or runs, plus fade-in)
   *
   * The message and busy-screen settings moved to their own tab; this one
   * is only about the action itself.
   * ============================================================ */
  page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_container_set_border_width (GTK_CONTAINER (page), 6);
  gtk_notebook_append_page (GTK_NOTEBOOK (notebook), time_out_wrap_tab (page), gtk_label_new (_("Break action")));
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
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo), _("Play a video"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (combo), _("Nothing (run the command only)"));
  gtk_combo_box_set_active (GTK_COMBO_BOX (combo),
                            CLAMP (time_out->break_action, BREAK_ACTION_WINDOW,
                                   BREAK_ACTION_NONE));
  g_signal_connect (combo, "changed", G_CALLBACK (time_out_break_action_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), combo, 1, 0, 1, 1);
  gtk_widget_set_hexpand (combo, TRUE);
  gtk_widget_show (combo);

  /* Preview the break window with the current settings. Placed next to the
   * action selector because "what will it look like" is a question about the
   * action as much as about the font and the position below. */
  {
    GtkWidget *preview_button = gtk_button_new_with_label (_("Preview"));

    gtk_widget_set_tooltip_text (preview_button,
        _("Show this break as it will really happen, with the current action, "
          "content, position, size and font. Pictures fill the screen and "
          "rotate; a video really plays. It closes itself after a few seconds, "
          "or on the next click. The session is not locked, even for the "
          "screensaver action, because that cannot be undone by a preview."));
    g_signal_connect (preview_button, "clicked",
                      G_CALLBACK (time_out_preview_break), time_out);
    gtk_grid_attach (GTK_GRID (grid), preview_button, 2, 0, 1, 1);
    gtk_widget_set_valign (preview_button, GTK_ALIGN_CENTER);
    gtk_widget_show (preview_button);
    chronoguard_host_set_data (plugin, "break-preview-button", preview_button);
  }

  label = gtk_label_new (_("Single image:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 1, 1, 1);
  gtk_widget_show (label);
  filebutton = gtk_file_chooser_button_new (_("Select break image"),
                                            GTK_FILE_CHOOSER_ACTION_OPEN);
  gtk_widget_set_tooltip_text (filebutton,
      _("This single image, the folder below and the extra image files are "
        "all merged into one list (duplicates removed, sorted by path). If "
        "more than one image is configured they rotate at the interval below."));
  if (time_out->break_image_path != NULL)
    gtk_file_chooser_set_filename (GTK_FILE_CHOOSER (filebutton), time_out->break_image_path);
  g_signal_connect (filebutton, "file-set", G_CALLBACK (time_out_image_file_set), time_out);
  gtk_grid_attach (GTK_GRID (grid), filebutton, 1, 1, 1, 1);
  gtk_widget_set_hexpand (filebutton, TRUE);
  gtk_widget_show (filebutton);
  chronoguard_host_set_data (plugin, "break-image-filebutton", filebutton);
  gtk_widget_set_sensitive (filebutton, time_out->break_action == BREAK_ACTION_IMAGE);

  /* --- Image folder ---
   * Scanning a folder is what makes "drop new pictures in and they show up"
   * work without editing anything. Kept separate from the single file above
   * so an existing configuration is not invalidated. */
  label = gtk_label_new (_("Image folder (all images in it are used):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 2, 1, 1);
  gtk_widget_show (label);
  filebutton = gtk_file_chooser_button_new (_("Select image folder"),
                                            GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER);
  gtk_widget_set_tooltip_text (filebutton,
      _("Every supported image directly inside this folder is used (the "
        "folder is not searched recursively, so subfolders are ignored). "
        "Merged with the single image above and the extra files below."));
  if (time_out->break_image_dir != NULL)
    gtk_file_chooser_set_filename (GTK_FILE_CHOOSER (filebutton), time_out->break_image_dir);
  g_signal_connect (filebutton, "file-set", G_CALLBACK (time_out_image_dir_set), time_out);
  gtk_grid_attach (GTK_GRID (grid), filebutton, 1, 2, 1, 1);
  gtk_widget_set_hexpand (filebutton, TRUE);
  gtk_widget_show (filebutton);
  chronoguard_host_set_data (plugin, "break-image-dir-filebutton", filebutton);
  gtk_widget_set_sensitive (filebutton, time_out->break_action == BREAK_ACTION_IMAGE);

  /* --- Additional image files ---
   * A small list next to the folder: a folder is convenient for a set that
   * changes, a list is needed for three specific pictures kept in different
   * places. Both are merged and de-duplicated when the break starts.
   *
   * The box gets an explicit border and a placeholder line. Without them the
   * empty text view was invisible on themes where a text view and the dialog
   * background are the same colour, which read as "there is nothing to
   * configure here". */
  label = gtk_label_new (_("Extra image files:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_widget_set_valign (label, GTK_ALIGN_START);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 3, 1, 1);
  gtk_widget_show (label);

  {
    GtkWidget *list_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *add_button;

    image_view = gtk_text_view_new ();
    gtk_text_view_set_wrap_mode (GTK_TEXT_VIEW (image_view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_accepts_tab (GTK_TEXT_VIEW (image_view), FALSE);
    /* A greyed-out hint is the only cue a GtkTextView offers for "type here";
     * an empty one is just a blank rectangle. GTK 3.24 has no placeholder API
     * for text views, so the hint is drawn by a helper that watches the
     * buffer and shows or hides a label on top of the view. */
    gtk_widget_set_tooltip_text (image_view,
        _("One image path per line. These are merged with the single image "
          "above and the folder above; duplicates are ignored."));
    if (time_out->break_image_list != NULL)
      {
        GtkTextBuffer *buf = gtk_text_view_get_buffer (GTK_TEXT_VIEW (image_view));
        gtk_text_buffer_set_text (buf, time_out->break_image_list, -1);
      }

    {
      GtkWidget *sw = gtk_scrolled_window_new (NULL, NULL);
      GtkWidget *overlay;
      GtkWidget *placeholder;

      gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (sw),
                                      GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
      gtk_scrolled_window_set_min_content_height (GTK_SCROLLED_WINDOW (sw), 60);
      /* GTK_SHADOW_IN draws the frame the eye reads as "an input box". The
       * default for a scrolled window is no shadow, which is why the control
       * looked like empty space before. */
      gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (sw),
                                           GTK_SHADOW_IN);
      gtk_container_add (GTK_CONTAINER (sw), image_view);
      gtk_widget_show (image_view);

      /* An empty text view is an empty rectangle; a dim hint over it says
       * "you can type here". GTK 3 has no placeholder API for text views, so
       * a label is laid over the scrolled window and hidden as soon as the
       * buffer has any text. */
      overlay = gtk_overlay_new ();
      gtk_container_add (GTK_CONTAINER (overlay), sw);
      placeholder = gtk_label_new (_("One image path per line, or use Add..."));
      gtk_label_set_xalign (GTK_LABEL (placeholder), 0);
      gtk_widget_set_halign (placeholder, GTK_ALIGN_START);
      gtk_widget_set_valign (placeholder, GTK_ALIGN_START);
      gtk_widget_set_margin_start (placeholder, 7);
      gtk_widget_set_margin_top (placeholder, 5);
      gtk_widget_set_no_show_all (placeholder, TRUE);
      gtk_widget_set_sensitive (placeholder, FALSE);
      gtk_overlay_add_overlay (GTK_OVERLAY (overlay), placeholder);
      chronoguard_host_set_data (plugin, "break-image-list-placeholder",
                         placeholder);

      {
        gboolean empty = (time_out->break_image_list == NULL ||
                          *time_out->break_image_list == '\0');
        if (empty)
          gtk_widget_show (placeholder);
      }

      gtk_widget_set_hexpand (overlay, TRUE);
      gtk_box_pack_start (GTK_BOX (list_box), overlay, TRUE, TRUE, 0);
      gtk_widget_show (overlay);
      gtk_widget_show (sw);
      chronoguard_host_set_data (plugin, "break-image-list-view", image_view);
      chronoguard_host_set_data (plugin, "break-image-list-scroll", sw);
      gtk_widget_set_sensitive (overlay, time_out->break_action == BREAK_ACTION_IMAGE);
      chronoguard_host_set_data (plugin, "break-image-list-frame", overlay);
    }

    /* The tooltip used to promise an "Add..." button that never existed.
     * Typing a full path is fine for one file, unpleasant for five, so the
     * button picks files and appends them to the box above. */
    add_button = gtk_button_new_with_label (_("Add..."));
    gtk_widget_set_valign (add_button, GTK_ALIGN_START);
    gtk_widget_set_tooltip_text (add_button,
        _("Pick image files and append their paths to the list on the left."));
    g_signal_connect (add_button, "clicked",
                      G_CALLBACK (time_out_image_list_add_files), time_out);
    gtk_box_pack_start (GTK_BOX (list_box), add_button, FALSE, FALSE, 0);
    gtk_widget_show (add_button);
    gtk_widget_set_sensitive (add_button,
                              time_out->break_action == BREAK_ACTION_IMAGE);
    chronoguard_host_set_data (plugin, "break-image-list-add", add_button);

    gtk_grid_attach (GTK_GRID (grid), list_box, 1, 3, 1, 1);
    gtk_widget_show (list_box);
  }
  g_signal_connect (gtk_text_view_get_buffer (GTK_TEXT_VIEW (image_view)),
                    "changed", G_CALLBACK (time_out_image_list_changed), time_out);

  label = gtk_label_new (_("Switch image every (seconds, 0 = never):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 4, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (0, 3600, 1);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->image_rotate_seconds);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_image_rotate_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 4, 1, 1);
  gtk_widget_show (spin);
  chronoguard_host_set_data (plugin, "break-image-rotate-spin", spin);
  gtk_widget_set_sensitive (spin, time_out->break_action == BREAK_ACTION_IMAGE);

  label = gtk_label_new (_("Image cross-fade (milliseconds, 0 = off):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_widget_set_tooltip_text (label,
      _("How long the transition between two images takes when they rotate. "
        "0 swaps the picture instantly."));
  gtk_grid_attach (GTK_GRID (grid), label, 0, 5, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (0, IMAGE_FADE_MS_MAX, 50);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->image_fade_ms);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_image_fade_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 5, 1, 1);
  gtk_widget_show (spin);
  chronoguard_host_set_data (plugin, "break-image-fade-spin", spin);
  gtk_widget_set_sensitive (spin, time_out->break_action == BREAK_ACTION_IMAGE);

  /* Video and command rows follow the image block (which now occupies rows
   * 1-5). The video widgets used to be packed into row 2, which the image
   * folder already owned, so GTK drew "Image folder" and "Video file" on top
   * of each other. */
  label = gtk_label_new (_("Video file:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 6, 1, 1);
  gtk_widget_show (label);
  filebutton = gtk_file_chooser_button_new (_("Select break video"), GTK_FILE_CHOOSER_ACTION_OPEN);
  if (time_out->break_video_path != NULL)
    gtk_file_chooser_set_filename (GTK_FILE_CHOOSER (filebutton), time_out->break_video_path);
  g_signal_connect (filebutton, "file-set", G_CALLBACK (time_out_video_file_set), time_out);
  gtk_grid_attach (GTK_GRID (grid), filebutton, 1, 6, 1, 1);
  gtk_widget_set_hexpand (filebutton, TRUE);
  gtk_widget_show (filebutton);
  chronoguard_host_set_data (plugin, "break-video-filebutton", filebutton);
  gtk_widget_set_sensitive (filebutton, time_out->break_action == BREAK_ACTION_VIDEO);

  label = gtk_label_new (_("If the video ends before the break, it will loop until the break is over."));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_widget_set_sensitive (label, FALSE);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 7, 2, 1);
  gtk_widget_show (label);
  chronoguard_host_set_data (plugin, "break-video-hint", label);

  /* --- Run a command when a break starts ---
   * Deliberately separate from the action combo: the command is something the
   * break *does*, not something it *shows*, so it always runs alongside the
   * selected action (e.g. play the eye-exercise video while a script dims the
   * desk lamp). To run the command without showing anything, select
   * "Nothing" in the combo above instead of adding a second switch. */
  checkbutton = gtk_check_button_new_with_label (_("Run a command when the break starts"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->break_command_enabled);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_break_command_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 8, 2, 1);
  gtk_widget_show (checkbutton);
  chronoguard_host_set_data (plugin, "break-command-check", checkbutton);

  label = gtk_label_new (_("Command:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 9, 1, 1);
  gtk_widget_show (label);
  chronoguard_host_set_data (plugin, "break-command-label", label);

  entry = gtk_entry_new ();
  gtk_entry_set_placeholder_text (GTK_ENTRY (entry),
                                  _("e.g. notify-send 'Break time'"));
  gtk_widget_set_tooltip_text (entry,
      _("Run through the shell at the start of every break, in addition to the "
        "selected action. The command is not waited on and its output is "
        "discarded."));
  if (time_out->break_command != NULL)
    gtk_entry_set_text (GTK_ENTRY (entry), time_out->break_command);
  g_signal_connect (entry, "changed",
                    G_CALLBACK (time_out_break_command_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), entry, 1, 9, 1, 1);
  gtk_widget_set_hexpand (entry, TRUE);
  gtk_widget_show (entry);
  chronoguard_host_set_data (plugin, "break-command-entry", entry);

  /* The command row is only meaningful once the switch is on. */
  time_out_break_command_update_sensitivity (time_out);

  /* Fade-in keeps its own rows below the command block (10 and 11) so that
   * the two groups never share a grid row. */
  checkbutton = gtk_check_button_new_with_label (_("Fade in when breaks start"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton), time_out->fade_in);
  g_signal_connect (checkbutton, "toggled", G_CALLBACK (time_out_fade_in_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 10, 2, 1);
  gtk_widget_show (checkbutton);

  label = gtk_label_new (_("Fade in duration (milliseconds):"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 11, 1, 1);
  gtk_widget_show (label);
  spin = gtk_spin_button_new_with_range (100, 10000, 100);
  gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin), time_out->fade_in_duration_ms);
  g_signal_connect (spin, "value-changed", G_CALLBACK (time_out_fade_duration_changed), time_out);
  gtk_grid_attach (GTK_GRID (grid), spin, 1, 11, 1, 1);
  gtk_widget_show (spin);

  /* --- Hide the break window ---
   * Orthogonal to the action, like the command switch: the action keeps
   * running (pictures fill the screen, the screensaver starts, or only the
   * lock-screen cover is shown) while the message/countdown/button panel is
   * left out. A new row is inserted directly under the action selector so the
   * option sits with the thing it modifies; everything attached above shifts
   * down by one row. */
  gtk_grid_insert_row (GTK_GRID (grid), 1);
  checkbutton = gtk_check_button_new_with_label (_("Hide the break window"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->hide_break_window);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_hide_break_window_toggled), time_out);
  gtk_widget_set_tooltip_text (checkbutton,
      _("Do not show the message, countdown and button panel during breaks. "
        "The selected action still runs: pictures fill the screen, the "
        "screensaver starts, or only the lock-screen cover is shown. With no "
        "buttons the break ends by itself when its time is up."));
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 1, 3, 1);
  gtk_widget_show (checkbutton);

  /* ============================================================
   * Tab 5: Break content (messages and busy-screen detection)
   *
   * Split off from Miscellaneous, which had grown to three unrelated
   * groups: what a break shows, what it says, and when it should stay
   * out of the way. "Break action" (including the pictures and command)
   * stays on the previous tab because those are things the break does;
   * everything about the words on the window and about not interrupting
   * the user lives here.
   * ============================================================ */
  page = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_container_set_border_width (GTK_CONTAINER (page), 6);
  gtk_notebook_append_page (GTK_NOTEBOOK (notebook), time_out_wrap_tab (page),
                            gtk_label_new (_("Break content")));
  gtk_widget_show (page);

  /* --- Break message (moved here from Eye protection, and extended with
   * user-defined groups). --- */
  time_out_build_message_frame (page, plugin, time_out);

  /* --- Busy screen detection (moved here from Eye protection). The
   * application names are kept in an editable list instead of a raw CSV
   * entry: Add/Edit/Delete buttons write the list back to the comma-separated
   * key so the persisted format stays unchanged. --- */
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
  gtk_widget_set_tooltip_text (checkbutton,
      _("A slide show, a lecture video or a screen share that owns the whole "
        "screen stops the countdown. Fullscreen document viewers (Evince, "
        "Okular, Xpdf and the like) are exempt: reading a PDF fullscreen is "
        "still reading, and interrupting it is worse than a late break."));
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 1, 2, 1);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (
      _("Meeting / media applications"));
  g_object_set_data (G_OBJECT (checkbutton), "focus-option", GINT_TO_POINTER (1));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->focus_detect_apps);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_focus_option_toggled), time_out);
  gtk_widget_set_tooltip_text (checkbutton,
      _("Pauses only while you are actually using one of the applications in "
        "the list below. Having a meeting app open in the foreground, or "
        "sitting in a lobby, does not count: the countdown keeps running "
        "unless you have clicked or typed within the last minute. A live "
        "meeting is usually caught by the fullscreen or audio checks anyway."));
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 2, 2, 1);
  gtk_widget_show (checkbutton);

  /* A covered screen is always a consequence of being away, so it is judged
   * by the idle threshold rather than as a "busy" state of its own: doing
   * otherwise paused the countdown at the system screensaver timeout
   * regardless of what the threshold was set to. The switch is kept so an
   * existing configuration still reads the same, but it no longer decides
   * anything on its own. */
  checkbutton = gtk_check_button_new_with_label (_("Screen saver / lock screen"));
  g_object_set_data (G_OBJECT (checkbutton), "focus-option", GINT_TO_POINTER (2));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->focus_detect_screen_lock);
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_focus_option_toggled), time_out);
  gtk_widget_set_tooltip_text (checkbutton,
      _("Handled by the idle threshold above: a screen saver or lock screen "
        "only ever appears after you stop using the computer, so the countdown "
        "pauses when your idle threshold is reached, not when the screen is "
        "covered. This switch is kept for compatibility and no longer adds a "
        "separate pause reason."));
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 3, 2, 1);
  gtk_widget_show (checkbutton);

  checkbutton = gtk_check_button_new_with_label (
      _("Audio or video is playing"));
  g_object_set_data (G_OBJECT (checkbutton), "focus-option", GINT_TO_POINTER (3));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (checkbutton),
                                time_out->focus_detect_audio);
  gtk_widget_set_tooltip_text (checkbutton,
      _("Detects running playback streams, so a browser playing a video or "
        "an online meeting pauses the countdown while a static page does not."));
  g_signal_connect (checkbutton, "toggled",
                    G_CALLBACK (time_out_focus_option_toggled), time_out);
  gtk_grid_attach (GTK_GRID (grid), checkbutton, 0, 4, 2, 1);
  gtk_widget_set_sensitive (checkbutton, chronoguard_audio_supported ());
  gtk_widget_show (checkbutton);

  label = gtk_label_new (_("Application names:"));
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 5, 2, 1);
  gtk_widget_show (label);

  /* Editable list of application names, backed by a one-column list store.
   * The store is flattened back to the comma-separated rc key on every edit. */
  chronoguard_host_set_data (plugin, "focus-app-list", NULL);
  {
    GtkListStore     *store;
    GtkCellRenderer  *renderer;
    GtkTreeViewColumn *column;
    gchar           **tokens;
    gint              i;

    store = gtk_list_store_new (1, G_TYPE_STRING);
    tokens = g_strsplit_set (time_out->focus_app_list != NULL ? time_out->focus_app_list : "",
                             ",; \t\n", -1);
    for (i = 0; tokens[i] != NULL; i++)
      {
        if (*tokens[i] == '\0')
          continue;
        gtk_list_store_insert_with_values (store, NULL, -1, 0, tokens[i], -1);
      }
    g_strfreev (tokens);

    list = gtk_tree_view_new_with_model (GTK_TREE_MODEL (store));
    g_object_unref (store);
    renderer = gtk_cell_renderer_text_new ();
    column = gtk_tree_view_column_new_with_attributes ("", renderer,
                                                       "text", 0, NULL);
    gtk_tree_view_append_column (GTK_TREE_VIEW (list), column);
    gtk_tree_view_set_headers_visible (GTK_TREE_VIEW (list), FALSE);
    gtk_widget_set_tooltip_text (list,
        _("Matched against the class name of the focused window, "
          "case-insensitively. Browsers only count while fullscreen."));

    entry = gtk_scrolled_window_new (NULL, NULL);
    gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (entry),
                                    GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (entry), GTK_SHADOW_IN);
    gtk_scrolled_window_set_min_content_height (GTK_SCROLLED_WINDOW (entry), 110);
    gtk_container_add (GTK_CONTAINER (entry), list);
    gtk_grid_attach (GTK_GRID (grid), entry, 0, 6, 2, 1);
    gtk_widget_show (list);
    gtk_widget_show (entry);
    chronoguard_host_set_data (plugin, "focus-app-list", list);
  }

  entry = gtk_entry_new ();
  gtk_entry_set_placeholder_text (GTK_ENTRY (entry), _("New application name"));
  gtk_grid_attach (GTK_GRID (grid), entry, 0, 7, 1, 1);
  gtk_widget_set_hexpand (entry, TRUE);
  gtk_widget_show (entry);
  chronoguard_host_set_data (plugin, "focus-app-entry", entry);

  button_box = gtk_button_box_new (GTK_ORIENTATION_HORIZONTAL);
  gtk_button_box_set_layout (GTK_BUTTON_BOX (button_box), GTK_BUTTONBOX_START);
  gtk_grid_attach (GTK_GRID (grid), button_box, 1, 7, 1, 1);
  gtk_widget_show (button_box);

  button = gtk_button_new_with_label (_("Add"));
  g_signal_connect (button, "clicked",
                    G_CALLBACK (time_out_focus_app_add_clicked), time_out);
  gtk_container_add (GTK_CONTAINER (button_box), button);
  gtk_widget_show (button);

  button = gtk_button_new_with_label (_("Edit"));
  g_signal_connect (button, "clicked",
                    G_CALLBACK (time_out_focus_app_edit_clicked), time_out);
  gtk_container_add (GTK_CONTAINER (button_box), button);
  gtk_widget_show (button);

  button = gtk_button_new_with_label (_("Delete"));
  g_signal_connect (button, "clicked",
                    G_CALLBACK (time_out_focus_app_delete_clicked), time_out);
  gtk_container_add (GTK_CONTAINER (button_box), button);
  gtk_widget_show (button);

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
  g_object_set_data (G_OBJECT (time_out->host), "dialog", NULL);

  /* Get spin button value for the break countdown settings */
  spin = g_object_get_data (G_OBJECT (time_out->host), "break-countdown-minutes-spin");
  value = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (spin)) * 60;
  g_object_set_data (G_OBJECT (time_out->host), "break-countdown-minutes-spin", NULL);

  spin = g_object_get_data (G_OBJECT (time_out->host), "break-countdown-seconds-spin");
  value += gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (spin));
  g_object_set_data (G_OBJECT (time_out->host), "break-countdown-seconds-spin", NULL);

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
    GtkWidget *check = g_object_get_data (G_OBJECT (time_out->host),
                                          "resume-screensaver-check");
    GtkWidget *spin = g_object_get_data (G_OBJECT (time_out->host),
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
    case 3:
      time_out->focus_detect_audio = gtk_toggle_button_get_active (toggle_button);
      break;
    default:
      return;
    }

  /* Detection itself runs on the one-second tick; only persist the choice. */
  time_out_save_settings (time_out);
}

/* Flatten the editable list view back into the comma-separated rc key and
 * persist it, so the on-disk format is unchanged for existing configs. */
static void
time_out_focus_app_sync (TimeOutPlugin *time_out)
{
  GtkWidget    *view;
  GtkTreeModel *model;
  GtkTreeIter   iter;
  GString      *joined;
  gchar        *name = NULL;
  gboolean      valid;

  g_return_if_fail (time_out != NULL);

  view = g_object_get_data (G_OBJECT (time_out->host), "focus-app-list");
  if (view == NULL)
    return;

  joined = g_string_new (NULL);
  model = gtk_tree_view_get_model (GTK_TREE_VIEW (view));
  valid = gtk_tree_model_get_iter_first (model, &iter);
  while (valid)
    {
      gtk_tree_model_get (model, &iter, 0, &name, -1);
      if (name != NULL && *name != '\0')
        {
          if (joined->len > 0)
            g_string_append_c (joined, ',');
          g_string_append (joined, name);
        }
      g_free (name);
      name = NULL;
      valid = gtk_tree_model_iter_next (model, &iter);
    }

  g_free (time_out->focus_app_list);
  time_out->focus_app_list = g_string_free (joined, FALSE);
  time_out_save_settings (time_out);
}

static void
time_out_focus_app_add_clicked (GtkButton     *button,
                                TimeOutPlugin *time_out)
{
  GtkWidget    *view;
  GtkWidget    *entry;
  GtkListStore *store;
  const gchar  *name;

  g_return_if_fail (time_out != NULL);

  view = g_object_get_data (G_OBJECT (time_out->host), "focus-app-list");
  entry = g_object_get_data (G_OBJECT (time_out->host), "focus-app-entry");
  if (view == NULL || entry == NULL)
    return;

  name = gtk_entry_get_text (GTK_ENTRY (entry));
  if (name == NULL || *name == '\0')
    return;

  store = GTK_LIST_STORE (gtk_tree_view_get_model (GTK_TREE_VIEW (view)));
  gtk_list_store_insert_with_values (store, NULL, -1, 0, name, -1);
  gtk_entry_set_text (GTK_ENTRY (entry), "");
  time_out_focus_app_sync (time_out);
}

static void
time_out_focus_app_edit_clicked (GtkButton     *button,
                                 TimeOutPlugin *time_out)
{
  GtkWidget        *view;
  GtkWidget        *entry;
  GtkTreeSelection *selection;
  GtkTreeModel     *model;
  GtkTreeIter       iter;
  const gchar      *new_name;

  g_return_if_fail (time_out != NULL);

  view = g_object_get_data (G_OBJECT (time_out->host), "focus-app-list");
  entry = g_object_get_data (G_OBJECT (time_out->host), "focus-app-entry");
  if (view == NULL || entry == NULL)
    return;

  selection = gtk_tree_view_get_selection (GTK_TREE_VIEW (view));
  if (!gtk_tree_selection_get_selected (selection, &model, &iter))
    return;

  new_name = gtk_entry_get_text (GTK_ENTRY (entry));
  if (new_name == NULL || *new_name == '\0')
    return;

  gtk_list_store_set (GTK_LIST_STORE (model), &iter, 0, new_name, -1);
  gtk_entry_set_text (GTK_ENTRY (entry), "");
  time_out_focus_app_sync (time_out);
}

static void
time_out_focus_app_delete_clicked (GtkButton     *button,
                                   TimeOutPlugin *time_out)
{
  GtkWidget        *view;
  GtkTreeSelection *selection;
  GtkTreeModel     *model;
  GtkTreeIter       iter;

  g_return_if_fail (time_out != NULL);

  view = g_object_get_data (G_OBJECT (time_out->host), "focus-app-list");
  if (view == NULL)
    return;

  selection = gtk_tree_view_get_selection (GTK_TREE_VIEW (view));
  if (gtk_tree_selection_get_selected (selection, &model, &iter))
    gtk_list_store_remove (GTK_LIST_STORE (model), &iter);

  time_out_focus_app_sync (time_out);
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
  GtkWidget *hint;
  GtkWidget *check;

  g_return_if_fail (GTK_IS_COMBO_BOX (combo));
  g_return_if_fail (time_out != NULL);

  time_out->break_action = gtk_combo_box_get_active (combo);

  filebutton = g_object_get_data (G_OBJECT (time_out->host), "break-image-filebutton");
  if (filebutton != NULL)
    gtk_widget_set_sensitive (filebutton, time_out->break_action == BREAK_ACTION_IMAGE);

  /* The other image widgets are part of the same feature and used to stay
   * enabled whatever the action was, which made it unclear whether they had
   * any effect. Follow the same rule as the single-image button. */
  {
    static const gchar *image_keys[] = {
      "break-image-dir-filebutton",
      "break-image-list-scroll",
      "break-image-list-add",
      "break-image-rotate-spin",
      "break-image-fade-spin",
      NULL
    };
    gint i;

    for (i = 0; image_keys[i] != NULL; i++)
      {
        GtkWidget *w = g_object_get_data (G_OBJECT (time_out->host),
                                          image_keys[i]);
        if (w != NULL)
          gtk_widget_set_sensitive (w,
                                    time_out->break_action == BREAK_ACTION_IMAGE);
      }
  }

  filebutton = g_object_get_data (G_OBJECT (time_out->host), "break-video-filebutton");
  if (filebutton != NULL)
    gtk_widget_set_sensitive (filebutton, time_out->break_action == BREAK_ACTION_VIDEO);

  hint = g_object_get_data (G_OBJECT (time_out->host), "break-video-hint");
  if (hint != NULL)
    gtk_widget_set_sensitive (hint, time_out->break_action == BREAK_ACTION_VIDEO);

  /* "Nothing" only makes sense with a command to run, so picking it turns the
   * command switch on instead of leaving the user with a silent no-op. */
  if (time_out->break_action == BREAK_ACTION_NONE)
    {
      check = g_object_get_data (G_OBJECT (time_out->host), "break-command-check");
      if (check != NULL && !gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (check)))
        gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (check), TRUE);
    }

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
  time_out_save_settings (time_out);
}


static void
time_out_image_dir_set (GtkFileChooserButton *button,
                        TimeOutPlugin        *time_out)
{
  gchar *dirname;

  g_return_if_fail (GTK_IS_FILE_CHOOSER_BUTTON (button));
  g_return_if_fail (time_out != NULL);

  dirname = gtk_file_chooser_get_filename (GTK_FILE_CHOOSER (button));
  g_free (time_out->break_image_dir);
  time_out->break_image_dir = dirname;
  time_out_save_settings (time_out);
}


/* Pick one or more images and append their paths to the extra-file list.
 *
 * Appending rather than replacing is the point: the box is a set that grows.
 * Paths already present are skipped so picking the same picture twice does
 * not create duplicate lines (the collector de-duplicates anyway, but a list
 * with repeated lines is confusing to read). */
static void
time_out_image_list_add_files (GtkButton     *button,
                               TimeOutPlugin *time_out)
{
  GtkWidget *dialog;
  GtkWidget *view;
  GtkTextBuffer *buffer;
  GSList    *files;
  GSList    *lp;
  GString   *added;

  g_return_if_fail (GTK_IS_BUTTON (button));
  g_return_if_fail (time_out != NULL);

  dialog = gtk_file_chooser_dialog_new (
      _("Add image files"),
      GTK_WINDOW (gtk_widget_get_toplevel (GTK_WIDGET (button))),
      GTK_FILE_CHOOSER_ACTION_OPEN,
      _("_Cancel"), GTK_RESPONSE_CANCEL,
      _("_Add"), GTK_RESPONSE_ACCEPT,
      NULL);
  gtk_file_chooser_set_select_multiple (GTK_FILE_CHOOSER (dialog), TRUE);

  {
    GtkFileFilter *filter = gtk_file_filter_new ();
    gtk_file_filter_set_name (filter, _("Image files"));
    gtk_file_filter_add_pixbuf_formats (filter);
    gtk_file_chooser_add_filter (GTK_FILE_CHOOSER (dialog), filter);
  }

  if (gtk_dialog_run (GTK_DIALOG (dialog)) != GTK_RESPONSE_ACCEPT)
    {
      gtk_widget_destroy (dialog);
      return;
    }

  files = gtk_file_chooser_get_filenames (GTK_FILE_CHOOSER (dialog));

  view = g_object_get_data (G_OBJECT (time_out->host),
                            "break-image-list-view");
  if (view == NULL)
    {
      g_slist_free_full (files, g_free);
      gtk_widget_destroy (dialog);
      return;
    }

  buffer = gtk_text_view_get_buffer (GTK_TEXT_VIEW (view));

  {
    GtkTextIter start, end;
    gchar *existing;

    gtk_text_buffer_get_bounds (buffer, &start, &end);
    existing = gtk_text_buffer_get_text (buffer, &start, &end, FALSE);
    added = g_string_new (existing);
    g_free (existing);
  }

  for (lp = files; lp != NULL; lp = lp->next)
    {
      const gchar *path = lp->data;

      if (!chronoguard_images_is_supported (path))
        continue;

      /* Skip a path that is already in the box, on its own line. */
      {
        gchar **lines = g_strsplit (added->str, "\n", -1);
        gboolean found = FALSE;
        gint i;

        for (i = 0; lines[i] != NULL && !found; i++)
          {
            if (g_strcmp0 (g_strstrip (lines[i]), path) == 0)
              found = TRUE;
          }
        g_strfreev (lines);

        if (found)
          continue;
      }

      if (added->len > 0 && added->str[added->len - 1] != '\n')
        g_string_append_c (added, '\n');
      g_string_append (added, path);
    }

  gtk_text_buffer_set_text (buffer, added->str, -1);
  g_string_free (added, TRUE);

  g_slist_free_full (files, g_free);
  gtk_widget_destroy (dialog);
}


/* The extra-file list is edited as text, so every keystroke writes it out.
 * That is cheap (one short string) and means a half-typed path is what gets
 * saved, which is what a text box implies. */
static void
time_out_image_list_changed (GtkTextBuffer *buffer,
                             TimeOutPlugin *time_out)
{
  GtkTextIter start;
  GtkTextIter end;
  gchar      *text;

  g_return_if_fail (GTK_IS_TEXT_BUFFER (buffer));
  g_return_if_fail (time_out != NULL);

  gtk_text_buffer_get_bounds (buffer, &start, &end);
  text = gtk_text_buffer_get_text (buffer, &start, &end, FALSE);

  g_free (time_out->break_image_list);
  time_out->break_image_list = text;
  time_out_save_settings (time_out);

  /* An empty text view is indistinguishable from blank space, so a dim hint
   * sits on top of it until there is something to read. */
  {
    GtkWidget *placeholder = g_object_get_data (G_OBJECT (time_out->host),
                                               "break-image-list-placeholder");

    if (placeholder != NULL)
      {
        if (text == NULL || *text == '\0')
          gtk_widget_show (placeholder);
        else
          gtk_widget_hide (placeholder);
      }
  }
}


static void
time_out_image_rotate_changed (GtkSpinButton *spin,
                               TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin));
  g_return_if_fail (time_out != NULL);

  time_out->image_rotate_seconds = gtk_spin_button_get_value_as_int (spin);
  time_out_save_settings (time_out);
}


static void
time_out_image_fade_changed (GtkSpinButton *spin,
                             TimeOutPlugin *time_out)
{
  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin));
  g_return_if_fail (time_out != NULL);

  time_out->image_fade_ms = CLAMP (gtk_spin_button_get_value_as_int (spin),
                                   0, IMAGE_FADE_MS_MAX);
  time_out_save_settings (time_out);
}


static void
time_out_video_file_set (GtkFileChooserButton *button,
                         TimeOutPlugin        *time_out)
{
  gchar *filename;

  g_return_if_fail (GTK_IS_FILE_CHOOSER_BUTTON (button));
  g_return_if_fail (time_out != NULL);

  filename = gtk_file_chooser_get_filename (GTK_FILE_CHOOSER (button));
  g_free (time_out->break_video_path);
  time_out->break_video_path = filename;
  time_out_save_settings (time_out);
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


/* Keep the command row in sync with the switch: an empty, insensitive entry
 * is a clear "nothing will run" signal. */
static void
time_out_break_command_update_sensitivity (TimeOutPlugin *time_out)
{
  GtkWidget *widget;

  widget = g_object_get_data (G_OBJECT (time_out->host), "break-command-entry");
  if (widget != NULL)
    gtk_widget_set_sensitive (widget, time_out->break_command_enabled);

  widget = g_object_get_data (G_OBJECT (time_out->host), "break-command-label");
  if (widget != NULL)
    gtk_widget_set_sensitive (widget, time_out->break_command_enabled);
}


static void
time_out_break_command_toggled (GtkToggleButton *toggle_button,
                                TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  time_out->break_command_enabled = gtk_toggle_button_get_active (toggle_button);

  time_out_break_command_update_sensitivity (time_out);
  time_out_save_settings (time_out);
}


static void
time_out_break_command_changed (GtkEditable   *editable,
                                TimeOutPlugin *time_out)
{
  const gchar *text;

  g_return_if_fail (GTK_IS_EDITABLE (editable));
  g_return_if_fail (time_out != NULL);

  text = gtk_entry_get_text (GTK_ENTRY (editable));

  /* Typing is a stream of changes; only touch the stored string when it
   * actually differs, and never store an empty string as a command. */
  if (g_strcmp0 (time_out->break_command, text) == 0)
    return;

  g_free (time_out->break_command);
  time_out->break_command = (text != NULL && *text != '\0') ? g_strdup (text) : NULL;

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
time_out_use_default_messages_toggled (GtkToggleButton *toggle_button,
                                       TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  time_out->use_default_messages = gtk_toggle_button_get_active (toggle_button);

  time_out_save_settings (time_out);
}


static void
time_out_hide_break_countdown_toggled (GtkToggleButton *toggle_button,
                                       TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  time_out->hide_break_countdown = gtk_toggle_button_get_active (toggle_button);

  time_out_save_settings (time_out);
}


static void
time_out_hide_break_window_toggled (GtkToggleButton *toggle_button,
                                    TimeOutPlugin   *time_out)
{
  g_return_if_fail (GTK_IS_TOGGLE_BUTTON (toggle_button));
  g_return_if_fail (time_out != NULL);

  time_out->hide_break_window = gtk_toggle_button_get_active (toggle_button);

  if (time_out_lock_screen_preview_active (time_out->lock_screen))
    time_out_refresh_preview (time_out);

  time_out_save_settings (time_out);
}


/* A Pango font string such as "Sans Bold 16" sets family, weight and size in
 * one go. GtkFontButton starts at the current setting, so an untouched button
 * never overwrites a font the user hand-edited into the rc file. */
static void
time_out_message_font_set (GtkFontButton *button,
                           TimeOutPlugin *time_out)
{
  PangoFontDescription *desc;
  gchar                *font;

  g_return_if_fail (GTK_IS_FONT_BUTTON (button));
  g_return_if_fail (time_out != NULL);

  desc = gtk_font_chooser_get_font_desc (GTK_FONT_CHOOSER (button));
  font = desc != NULL ? pango_font_description_to_string (desc) : NULL;
  if (desc != NULL)
    pango_font_description_free (desc);

  g_free (time_out->message_font);
  time_out->message_font = (font != NULL && *font != '\0') ? font : NULL;
  if (time_out->message_font == NULL)
    g_free (font);
  time_out_lock_screen_set_message_font (time_out->lock_screen,
                                         time_out->message_font);
  time_out_save_settings (time_out);

  /* A font change re-sizes the message label, and the window is sized from
   * its content. Re-run the preview so the new size is visible at once
   * instead of only on the next preview. */
  time_out_refresh_preview (time_out);
}


/* One callback for both spin buttons. They carry a "position-axis" data key
 * so the same handler knows which field to write. */
static void
time_out_window_position_changed (GtkSpinButton *spin_button,
                                  TimeOutPlugin *time_out)
{
  gint axis;

  g_return_if_fail (GTK_IS_SPIN_BUTTON (spin_button));
  g_return_if_fail (time_out != NULL);

  axis = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (spin_button),
                                             "position-axis"));
  if (axis == 0)
    time_out->break_window_x = gtk_spin_button_get_value_as_int (spin_button);
  else
    time_out->break_window_y = gtk_spin_button_get_value_as_int (spin_button);

  time_out_lock_screen_set_window_position (time_out->lock_screen,
                                            time_out->break_window_x,
                                            time_out->break_window_y);
  time_out_save_settings (time_out);

  /* The window already moved itself (set_window_position handles the live
   * case); nothing to re-preview beyond that, since moving does not change
   * the size. Kept for symmetry with the font handler in case the window had
   * to be re-measured. */
  if (time_out_lock_screen_preview_active (time_out->lock_screen))
    time_out_refresh_preview (time_out);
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

  spin = g_object_get_data (G_OBJECT (time_out->host), "resume-idle-seconds-spin");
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

  time_out_configure (time_out->host, time_out);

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



/* Convert a pixel offset from the screen centre (how 2.2.0 and 2.2.1 stored
 * the position) into the percentage used since 2.2.2, so an upgraded
 * configuration keeps the window roughly where it was.
 *
 * One percent is half a screen divided by 100 - that is, screen / 200 pixels -
 * so the inverse is a plain division. Rounded to the nearest percent and
 * clamped, because a pixel value can describe a position the percentage scale
 * cannot reach (a large offset near a small screen).
 *
 * The window size does not appear: the percentage describes where the window's
 * centre goes, and the window's own size only matters for the final clamp.
 *
 * `sign` is passed as -1 for Y so the caller does not have to remember that the
 * axis was flipped: the old offset grew downwards, the new one grows upwards. */
static gint
time_out_pixels_to_percent (gint  offset,
                            gint  screen,
                            gint  sign)
{
  gint value, magnitude, percent;

  if (screen <= 0)
    return 0;

  /* Fold the axis direction in first, then round the magnitude, so the result
   * is symmetric around zero rather than biased towards the positive side. */
  value = offset * sign;
  magnitude = ABS (value);

  percent = (magnitude * 200 + screen / 2) / screen;
  if (value < 0)
    percent = -percent;

  return CLAMP (percent, BREAK_WINDOW_POS_MIN, BREAK_WINDOW_POS_MAX);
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
  gboolean focus_detect_audio = DEFAULT_FOCUS_DETECT_AUDIO;
  gchar   *focus_app_list = NULL;
  gboolean strict_mode = DEFAULT_STRICT_MODE;
  gint     idle_threshold_seconds = DEFAULT_IDLE_THRESHOLD_SECONDS;
  gint     prebreak_seconds = DEFAULT_PREBREAK_SECONDS;
  gint     break_action = DEFAULT_BREAK_ACTION;
  gchar   *break_image_path = NULL;
  gchar   *break_image_dir = NULL;
  gchar   *break_image_list = NULL;
  gint     image_rotate_seconds = DEFAULT_IMAGE_ROTATE_SECONDS;
  gint     image_fade_ms = DEFAULT_IMAGE_FADE_MS;
  gboolean hide_break_countdown = DEFAULT_HIDE_BREAK_COUNTDOWN;
  gboolean hide_break_window = DEFAULT_HIDE_BREAK_WINDOW;
  gchar   *message_font = NULL;
  gint     break_window_x = DEFAULT_BREAK_WINDOW_X;
  gint     break_window_y = DEFAULT_BREAK_WINDOW_Y;
  gchar   *break_video_path = NULL;
  gboolean break_command_enabled = DEFAULT_BREAK_COMMAND_ENABLED;
  gchar   *break_command = NULL;
  gint     skip_disable_seconds = DEFAULT_SKIP_DISABLE_SECONDS;
  gboolean fade_in = DEFAULT_FADE_IN;
  gint     fade_in_duration_ms = DEFAULT_FADE_IN_DURATION_MS;
  gboolean random_messages = DEFAULT_RANDOM_MESSAGES;
  gboolean use_default_messages = DEFAULT_USE_DEFAULT_MESSAGES;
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
  filename = chronoguard_host_config_path (time_out->host, FALSE);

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
          focus_detect_audio = xfce_rc_read_bool_entry (rc, "chronoguard-focus-detect-audio", focus_detect_audio);
          focus_app_list = g_strdup (xfce_rc_read_entry (rc, "chronoguard-focus-app-list", ""));
          strict_mode = xfce_rc_read_bool_entry (rc, "chronoguard-strict-mode", strict_mode);
          idle_threshold_seconds = xfce_rc_read_int_entry (rc, "chronoguard-idle-threshold-seconds", idle_threshold_seconds);
          prebreak_seconds = xfce_rc_read_int_entry (rc, "chronoguard-prebreak-seconds", prebreak_seconds);
          break_action = xfce_rc_read_int_entry (rc, "chronoguard-break-action", break_action);
          break_image_path = g_strdup (xfce_rc_read_entry (rc, "break-image-path", ""));
          break_image_dir = g_strdup (xfce_rc_read_entry (rc, "break-image-dir", ""));
          break_image_list = g_strdup (xfce_rc_read_entry (rc, "break-image-list", ""));
          image_rotate_seconds = xfce_rc_read_int_entry (rc, "chronoguard-image-rotate-seconds", image_rotate_seconds);
          image_fade_ms = CLAMP (xfce_rc_read_int_entry (rc, "chronoguard-image-fade-ms", image_fade_ms),
                                 0, IMAGE_FADE_MS_MAX);
          hide_break_countdown = xfce_rc_read_bool_entry (rc, "chronoguard-hide-break-countdown", hide_break_countdown);
          hide_break_window = xfce_rc_read_bool_entry (rc, "chronoguard-hide-break-window", hide_break_window);
          message_font = g_strdup (xfce_rc_read_entry (rc, "chronoguard-message-font", ""));
          /* The position has changed meaning twice, so there are three
           * generations of stored value to read:
           *
           *   2.2.0 and older  chronoguard-break-window-x/y
           *                    an absolute top-left corner, -1 = centre
           *   2.2.1            chronoguard-break-offset-x/y
           *                    a pixel offset from the screen centre to the
           *                    centre of the window
           *   2.2.2            chronoguard-break-position-x/y
           *                    a percentage of half a screen, +Y = up
           *
           * Each generation got its own key rather than reusing the previous
           * one, because the units differ: 300 means "300 pixels right" to one
           * version and "300 percent right" - i.e. clamped to the edge - to the
           * next. Reusing a key would silently move everyone's window to a
           * corner on upgrade. Old values are converted once, written back
           * under the newest key, and never read again. */
          if (xfce_rc_has_entry (rc, "chronoguard-break-position-x"))
            {
              break_window_x = CLAMP (xfce_rc_read_int_entry (
                                          rc, "chronoguard-break-position-x", 0),
                                      BREAK_WINDOW_POS_MIN, BREAK_WINDOW_POS_MAX);
              break_window_y = CLAMP (xfce_rc_read_int_entry (
                                          rc, "chronoguard-break-position-y", 0),
                                      BREAK_WINDOW_POS_MIN, BREAK_WINDOW_POS_MAX);
            }
          else
            {
              GdkDisplay  *legacy_display = gdk_display_get_default ();
              GdkMonitor  *legacy_monitor = (legacy_display != NULL)
                                              ? gdk_display_get_primary_monitor (legacy_display)
                                              : NULL;
              GdkRectangle g = { 0, 0, 0, 0 };
              gint         offset_x = 0;
              gint         offset_y = 0;

              if (legacy_monitor != NULL)
                gdk_monitor_get_geometry (legacy_monitor, &g);

              if (xfce_rc_has_entry (rc, "chronoguard-break-offset-x"))
                {
                  offset_x = xfce_rc_read_int_entry (
                      rc, "chronoguard-break-offset-x", 0);
                  offset_y = xfce_rc_read_int_entry (
                      rc, "chronoguard-break-offset-y", 0);
                }
              else
                {
                  gint old_x = xfce_rc_read_int_entry (
                      rc, "chronoguard-break-window-x", -1);
                  gint old_y = xfce_rc_read_int_entry (
                      rc, "chronoguard-break-window-y", -1);

                  /* -1 is the old "centre" sentinel. 0,0 is treated as centre
                   * too rather than as a corner: "top-left corner of the
                   * screen" was never a useful setting, so the odds that
                   * someone meant it are far lower than the odds that this is a
                   * default someone poked at. */
                  if (old_x > 0 && old_y > 0)
                    {
                      /* The old corner placed the window's *top-left* there, so
                       * the window's centre sat at (x + w/2, y + h/2). */
                      offset_x = old_x + CORNER_PROBE_W / 2
                                 - (g.x + g.width / 2);
                      offset_y = old_y + CORNER_PROBE_H / 2
                                 - (g.y + g.height / 2);
                    }
                }

              if (g.width > 0 && g.height > 0)
                {
                  /* X keeps its direction; Y is flipped, because the stored
                   * pixel offsets grew downwards and the percentage grows up. */
                  break_window_x = time_out_pixels_to_percent (
                      offset_x, g.width, +1);
                  break_window_y = time_out_pixels_to_percent (
                      offset_y, g.height, -1);
                }
              else
                {
                  /* No display information to convert against: centring is
                   * the safest reading, and it is what 0,0 now means. */
                  break_window_x = 0;
                  break_window_y = 0;
                }
            }

          break_video_path = g_strdup (xfce_rc_read_entry (rc, "break-video-path", ""));
          break_command_enabled = xfce_rc_read_bool_entry (rc, "chronoguard-break-command-enabled", break_command_enabled);
          break_command = g_strdup (xfce_rc_read_entry (rc, "break-command", ""));
          skip_disable_seconds = xfce_rc_read_int_entry (rc, "chronoguard-skip-disable-seconds", skip_disable_seconds);
          fade_in = xfce_rc_read_bool_entry (rc, "chronoguard-fade-in", fade_in);
          fade_in_duration_ms = xfce_rc_read_int_entry (rc, "chronoguard-fade-in-duration-ms", fade_in_duration_ms);
          random_messages = xfce_rc_read_bool_entry (rc, "chronoguard-random-messages", random_messages);
          use_default_messages = xfce_rc_read_bool_entry (rc, "chronoguard-use-default-messages", use_default_messages);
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

          /* Message groups live in their own rc groups and are read through
           * their own module; pass the same path the panel gave us. */
          if (time_out->message_groups != NULL)
            chronoguard_messages_free (time_out->message_groups);
          time_out->message_groups = chronoguard_messages_load (filename);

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
  time_out->focus_detect_audio = focus_detect_audio;
  g_free (time_out->focus_app_list);
  /* Keep the editable list in sync with the built-in defaults: a new default
   * app should take effect for existing users who never touched the list.
   *
   * Browsers were dropped from the default because a browser window is far
   * more often a document than an interruption. Saved configurations still
   * carry the old list verbatim, so recognise exactly that and replace it.
   * A list the user edited in any way is left alone. */
  if (focus_app_list != NULL && *focus_app_list == '\0')
    {
      g_free (focus_app_list);
      focus_app_list = g_strdup (chronoguard_focus_default_list ());
    }
  else if (g_strcmp0 (focus_app_list,
                      chronoguard_focus_legacy_default_list ()) == 0)
    {
      g_free (focus_app_list);
      focus_app_list = g_strdup (chronoguard_focus_default_list ());
      CG_DEBUG ("replaced the pre-2.1.2 default app list (dropped browsers)");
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
  g_free (time_out->break_image_dir);
  time_out->break_image_dir = (break_image_dir != NULL && *break_image_dir != '\0')
                                ? break_image_dir
                                : NULL;
  g_free (time_out->break_image_list);
  time_out->break_image_list = (break_image_list != NULL && *break_image_list != '\0')
                                 ? break_image_list
                                 : NULL;
  time_out->image_rotate_seconds = image_rotate_seconds;
  time_out->image_fade_ms = image_fade_ms;
  g_free (time_out->break_video_path);
  time_out->break_video_path = (break_video_path != NULL && *break_video_path != '\0')
                                 ? break_video_path
                                 : NULL;
  time_out->break_command_enabled = break_command_enabled;
  g_free (time_out->break_command);
  time_out->break_command = (break_command != NULL && *break_command != '\0')
                              ? break_command
                              : NULL;
  time_out->skip_disable_seconds = skip_disable_seconds;
  time_out->fade_in = fade_in;
  time_out->fade_in_duration_ms = fade_in_duration_ms;
  time_out->random_messages = random_messages;
  time_out->use_default_messages = use_default_messages;
  time_out->hide_break_countdown = hide_break_countdown;
  time_out->hide_break_window = hide_break_window;
  g_free (time_out->message_font);
  if (message_font != NULL && *message_font != '\0')
    time_out->message_font = message_font;
  else
    {
      g_free (message_font);
      time_out->message_font = NULL;
    }
  time_out->break_window_x = break_window_x;
  time_out->break_window_y = break_window_y;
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

  /* One line that makes "my settings are ignored" diagnosable from outside.
   * Every value here is what the running plugin will actually use, so a
   * mismatch with the file points straight at the loading path. */
  CG_DEBUG ("settings loaded: break=%ds lock=%ds postpone=%ds idle=%s/%ds "
       "focus=%s fullscreen=%d apps=%d lock=%d audio=%d action=%d "
       "prebreak=%ds fade=%d/%dms cmd=%d/\"%s\"",
       time_out->break_countdown_seconds, time_out->lock_countdown_seconds,
       time_out->postpone_countdown_seconds,
       time_out->idle_detection ? "on" : "off",
       time_out->idle_threshold_seconds,
       time_out->focus_detection ? "on" : "off",
       time_out->focus_detect_fullscreen, time_out->focus_detect_apps,
       time_out->focus_detect_screen_lock, time_out->focus_detect_audio,
       time_out->break_action, time_out->prebreak_seconds,
       time_out->fade_in, time_out->fade_in_duration_ms,
       time_out->break_command_enabled,
       time_out->break_command != NULL ? time_out->break_command : "");

  /* The break window keeps its own language, separate from the UI language. */
  if (break_window_language < TIME_OUT_LANG_AUTO ||
      break_window_language > TIME_OUT_LANG_ZH)
    break_window_language = TIME_OUT_LANG_AUTO;
  time_out->break_window_language = break_window_language;
  time_out_lock_screen_set_language (time_out->lock_screen,
                                     (TimeOutLang) break_window_language);

  /* Message font and break-window position are applied here as well as from
   * their callbacks, so a value written by hand into the rc file is honoured
   * on the next start. */
  time_out_lock_screen_set_message_font (time_out->lock_screen,
                                         time_out->message_font);
  time_out_lock_screen_set_window_position (time_out->lock_screen,
                                            time_out->break_window_x,
                                            time_out->break_window_y);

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
time_out_save_cb (ChronoGuardHost plugin, TimeOutPlugin *time_out)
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
  filename = chronoguard_host_config_path (time_out->host, TRUE);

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
          xfce_rc_write_bool_entry (rc, "chronoguard-focus-detect-audio", time_out->focus_detect_audio);
          xfce_rc_write_entry (rc, "chronoguard-focus-app-list",
                               time_out->focus_app_list != NULL ? time_out->focus_app_list : "");
          xfce_rc_write_bool_entry (rc, "chronoguard-strict-mode", time_out->strict_mode);
          xfce_rc_write_int_entry (rc, "chronoguard-idle-threshold-seconds", time_out->idle_threshold_seconds);
          xfce_rc_write_int_entry (rc, "chronoguard-prebreak-seconds", time_out->prebreak_seconds);
          xfce_rc_write_int_entry (rc, "chronoguard-break-action", time_out->break_action);
          xfce_rc_write_entry (rc, "break-image-path",
                               time_out->break_image_path != NULL ? time_out->break_image_path : "");
          xfce_rc_write_entry (rc, "break-image-dir",
                               time_out->break_image_dir != NULL ? time_out->break_image_dir : "");
          xfce_rc_write_entry (rc, "break-image-list",
                               time_out->break_image_list != NULL ? time_out->break_image_list : "");
          xfce_rc_write_int_entry (rc, "chronoguard-image-rotate-seconds", time_out->image_rotate_seconds);
          xfce_rc_write_int_entry (rc, "chronoguard-image-fade-ms", time_out->image_fade_ms);
          xfce_rc_write_entry (rc, "break-video-path",
                               time_out->break_video_path != NULL ? time_out->break_video_path : "");
          xfce_rc_write_bool_entry (rc, "chronoguard-break-command-enabled", time_out->break_command_enabled);
          xfce_rc_write_entry (rc, "break-command",
                               time_out->break_command != NULL ? time_out->break_command : "");
          xfce_rc_write_int_entry (rc, "chronoguard-skip-disable-seconds", time_out->skip_disable_seconds);
          xfce_rc_write_bool_entry (rc, "chronoguard-fade-in", time_out->fade_in);
          xfce_rc_write_int_entry (rc, "chronoguard-fade-in-duration-ms", time_out->fade_in_duration_ms);
          xfce_rc_write_bool_entry (rc, "chronoguard-random-messages", time_out->random_messages);
          xfce_rc_write_bool_entry (rc, "chronoguard-use-default-messages", time_out->use_default_messages);
          xfce_rc_write_bool_entry (rc, "chronoguard-hide-break-countdown", time_out->hide_break_countdown);
          xfce_rc_write_bool_entry (rc, "chronoguard-hide-break-window", time_out->hide_break_window);
          xfce_rc_write_entry (rc, "chronoguard-message-font",
                               time_out->message_font != NULL ? time_out->message_font : "");
          /* Written under the newest (percentage) names; the older pixel and
           * corner keys are left untouched as a one-way record of what was
           * there before, so a downgrade still finds its own values. */
          xfce_rc_write_int_entry (rc, "chronoguard-break-position-x", time_out->break_window_x);
          xfce_rc_write_int_entry (rc, "chronoguard-break-position-y", time_out->break_window_y);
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

      /* Log only on a transition, not once per second: the reported symptom
       * "it pauses after five minutes whatever I set" is exactly what the
       * threshold and the raw idle time answer. */
      if ((time_out->pause_reasons & PAUSE_REASON_IDLE) &&
          !(old_reasons & PAUSE_REASON_IDLE))
        CG_DEBUG ("idle %d s >= threshold %d s -> pausing the break countdown",
             idle_seconds, time_out->idle_threshold_seconds);
      else if (!(time_out->pause_reasons & PAUSE_REASON_IDLE) &&
               (old_reasons & PAUSE_REASON_IDLE))
        CG_DEBUG ("idle %d s < threshold %d s -> resuming the break countdown",
             idle_seconds, time_out->idle_threshold_seconds);
    }
  else
    time_out->pause_reasons &= ~PAUSE_REASON_IDLE;

  /* Busy-screen source: fullscreen window, meeting/media app, or lock screen.
   *
   * The lock/screensaver check is deliberately NOT passed here. A screensaver
   * that starts on its own fires purely on idleness, so treating "screen is
   * covered" as a busy signal made the break countdown pause at the system's
   * screensaver timeout (five minutes on a stock XFCE) instead of at
   * chronoguard-idle-threshold-seconds. Since a covered screen is only ever a
   * consequence of the user being away, the idle bit above already covers it,
   * and it does so with the threshold the user configured. Real busy states -
   * a fullscreen video, a meeting app, playing audio - cannot happen without
   * the user being present, so they keep their own bit. */
  if (time_out->focus_detection &&
      chronoguard_focus_is_busy (time_out->focus_app_list,
                                 time_out->focus_detect_fullscreen,
                                 time_out->focus_detect_apps,
                                 FALSE /* screen lock: governed by the idle threshold */,
                                 time_out->focus_detect_audio))
    time_out->pause_reasons |= PAUSE_REASON_FOCUS;
  else
    time_out->pause_reasons &= ~PAUSE_REASON_FOCUS;

  if (time_out->pause_reasons != old_reasons)
    {
      CG_DEBUG ("pause reasons changed 0x%x -> 0x%x", old_reasons,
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
                                    time_out->focus_detect_screen_lock,
                                    time_out->focus_detect_audio);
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


/* Re-enable the postpone/cancel buttons after the disabled period expires. */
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

  filename = chronoguard_host_config_path (time_out->host, TRUE);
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
  CG_DEBUG ("starting break countdown");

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



/* Choose the message the break window shows.
 *
 * Both sources are optional: the built-in table takes part only when "use
 * default messages" is ticked, and each custom group takes part when it is
 * enabled and non-empty. They compete in ONE weighted draw, so ticking only
 * the built-ins gives "defaults only", ticking only custom groups gives
 * "custom only", and ticking both mixes them proportionally. As a last resort,
 * when every source is off we still fall back to the built-ins so a fresh
 * install never shows an empty message area.
 *
 * Split out of time_out_start_lock_countdown so the settings dialog can
 * preview the window with a real message in it. A preview that showed a
 * hard-coded placeholder would not answer "is my font big enough for my
 * poems", which is exactly what it is for. */
static void
time_out_pick_break_message (TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);

  if (time_out->random_messages)
    {
      guint custom_count = (time_out->message_groups != NULL)
          ? chronoguard_messages_enabled_count (time_out->message_groups) : 0;
      guint default_count = time_out->use_default_messages
          ? BREAK_MESSAGE_COUNT : 0;
      guint total = custom_count + default_count;

      /* If the user switched off every source, keep the fallback rather than
       * showing nothing at all. */
      if (total == 0)
        default_count = BREAK_MESSAGE_COUNT;

      if (g_random_int_range (0, (gint) (default_count + custom_count)) <
          (gint) default_count)
        {
          gint index = (gint) g_random_int_range (0, (gint) default_count);
          time_out_lock_screen_set_message_index (time_out->lock_screen, index);
        }
      else
        {
          gchar *custom = chronoguard_messages_pick_random (
              time_out->message_groups);

          if (custom != NULL)
            {
              time_out_lock_screen_set_message_text (time_out->lock_screen, custom);
              g_free (custom);
            }
          else
            {
              /* Defensive: custom_count > 0 but pick failed. Fall back. */
              gint index = (gint) g_random_int_range (0, BREAK_MESSAGE_COUNT);
              time_out_lock_screen_set_message_index (time_out->lock_screen, index);
            }
        }
    }
  else
    {
      time_out_lock_screen_set_message_text (time_out->lock_screen, NULL);
      time_out_lock_screen_set_message_index (time_out->lock_screen, -1);
    }
}



/* Whether the break-window panel should be hidden for the current action.
 * Videos and "nothing" never show the break window in the first place, so the
 * switch only changes the actions that do: the lock-screen cover, the
 * screensaver and the full-screen pictures. */
static gboolean
time_out_break_window_hidden (TimeOutPlugin *time_out)
{
  if (!time_out->hide_break_window)
    return FALSE;

  return time_out->break_action == BREAK_ACTION_WINDOW ||
         time_out->break_action == BREAK_ACTION_SCREENSAVER ||
         time_out->break_action == BREAK_ACTION_IMAGE;
}



/* The lock screen says this when a preview ends, by timeout, by click, or by
 * hide(). Anything the preview started outside the window has to stop here, or
 * it would outlive the preview: a rotating picture over the settings dialog,
 * or a video player with no break left to stop it. */
static void
time_out_preview_ended (TimeOutLockScreen *lock_screen,
                        TimeOutPlugin     *time_out)
{
  g_return_if_fail (time_out != NULL);

  time_out_stop_image_rotation (time_out);
  time_out_stop_video (time_out);
  time_out_lock_screen_clear_background (time_out->lock_screen);
}



/* Re-run a preview that is already on screen, so a change to the font, the
 * position or the message shows up immediately instead of only on the next
 * preview. Does nothing when no preview is running. */
static void
time_out_refresh_preview (TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);

  if (!time_out_lock_screen_preview_active (time_out->lock_screen))
    return;

  time_out_pick_break_message (time_out);
  time_out_lock_screen_set_countdown_visible (time_out->lock_screen,
                                              !time_out->hide_break_countdown);
  time_out_lock_screen_set_hide_content (time_out->lock_screen,
                                         time_out_break_window_hidden (time_out));
  /* Keep the layout the preview was started with: a full-screen preview of a
   * picture must not fall back to the small window just because the font was
   * changed, and a small preview must not become full screen. */
  time_out_lock_screen_show_preview (
      time_out->lock_screen,
      time_out->lock_countdown_seconds,
      (time_out->break_action == BREAK_ACTION_IMAGE ||
       time_out->break_action == BREAK_ACTION_VIDEO));
}



/* "Preview" button in the settings dialog.
 *
 * Shows the break the way it will really happen, with every setting as it is
 * right now - the action, the content, the position, the size, the font, the
 * message, the buttons. Reading numbers out of spin buttons cannot answer
 * "what will this look like?", so the preview drives the same objects and the
 * same helpers a real break does.
 *
 * It is a preview and not a break, but the only thing it deliberately keeps
 * out is the break's *consequences*:
 *
 *   - the countdown does not run, so the panel's work timer is untouched;
 *   - the keyboard is not grabbed (a preview that swallowed all input would
 *     trap the user inside the settings dialog);
 *   - the screensaver action is shown, not invoked: locking is irreversible,
 *     and a preview that locks the session cannot be dismissed by the five
 *     second timeout that dismisses everything else;
 *   - the break command is not run (it would outlive the preview).
 *
 * Everything on screen *is* real: the message window with its position, size,
 * font and buttons, the picture (full screen, rotating, one per monitor), and
 * the video (a real full-screen player). Whatever those start outside the
 * window - the rotation timer, the player process - is stopped again through
 * the "preview-ended" signal when the preview closes. */
static void
time_out_preview_break (GtkButton     *button,
                        TimeOutPlugin *time_out)
{
  gboolean fullscreen_action;

  g_return_if_fail (GTK_IS_BUTTON (button));
  g_return_if_fail (time_out != NULL);

  /* Nothing to preview when the break is meant to be silent on screen. Say so
   * instead of showing a window that the real break would not show. */
  if (time_out->break_action == BREAK_ACTION_NONE)
    {
      GtkWidget *dialog;

      dialog = gtk_message_dialog_new (
          GTK_WINDOW (time_out->settings_dialog),
          GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
          GTK_MESSAGE_INFO, GTK_BUTTONS_OK,
          "%s", _("This break action shows nothing on screen."));
      gtk_message_dialog_format_secondary_text (
          GTK_MESSAGE_DIALOG (dialog),
          "%s", _("Pick another action to preview the break window."));
      g_signal_connect (dialog, "response", G_CALLBACK (gtk_widget_destroy), NULL);
      gtk_widget_show (dialog);
      return;
    }

  /* Stop anything the previous preview left running before starting a new
   * one: re-previewing after switching the action must not stack a player on
   * top of the old picture. */
  time_out_stop_image_rotation (time_out);
  time_out_stop_video (time_out);
  time_out_lock_screen_clear_background (time_out->lock_screen);

  /* Bring the window's appearance in line with what a real break would do, so
   * the preview answers the whole question and not just the font. Order
   * matters: the image background and the opacity are applied before the
   * window is shown, because a CSS change after mapping is visible as a
   * flicker. */
  time_out_lock_screen_set_language (time_out->lock_screen,
                                     time_out->break_window_language);
  time_out_lock_screen_set_message_font (time_out->lock_screen,
                                         time_out->message_font);
  time_out_lock_screen_set_window_position (time_out->lock_screen,
                                            time_out->break_window_x,
                                            time_out->break_window_y);
  time_out_lock_screen_set_countdown_visible (time_out->lock_screen,
                                              !time_out->hide_break_countdown);
  time_out_lock_screen_set_hide_content (time_out->lock_screen,
                                         time_out_break_window_hidden (time_out));

  /* A fresh message for every preview. Repeating a preview is a way of
   * flipping through the messages, which is how you check that a long poem and
   * a short line both fit. */
  time_out_pick_break_message (time_out);

  /* Escape hatches appear in the preview exactly where a real break would
   * show them, so their presence can be judged too. A click on them closes the
   * preview instead of acting on the next break (see show_preview). */
  time_out_lock_screen_set_allow_cancel (time_out->lock_screen,
                                         time_out->allow_cancel &&
                                         !time_out->strict_mode);
  time_out_lock_screen_set_allow_postpone (time_out->lock_screen,
                                           time_out->allow_postpone &&
                                           !time_out->strict_mode);
  time_out_lock_screen_set_allow_lock (time_out->lock_screen,
                                       !time_out->strict_mode);
  time_out_lock_screen_show_resume (time_out->lock_screen, FALSE);

  /* Image and video cover the screen in a real break, so their preview covers
   * the screen too; the message window keeps the small, positioned layout
   * because that is the part the user is positioning. */
  fullscreen_action = (time_out->break_action == BREAK_ACTION_IMAGE ||
                       time_out->break_action == BREAK_ACTION_VIDEO);

  if (time_out->break_action == BREAK_ACTION_IMAGE)
    {
      /* Exactly what a real image break does: collect every configured
       * picture (single file, folder and extra list merged), show the first
       * and start the rotation. Previewing only the first frame would hide
       * the rotation interval the user just configured. */
      time_out_start_image_rotation (time_out);
    }
  else if (time_out->break_action == BREAK_ACTION_VIDEO &&
           time_out->break_video_path != NULL &&
           *time_out->break_video_path != '\0')
    {
      /* A real full-screen player, same arguments as a break. It is stopped by
       * the "preview-ended" handler when the preview closes. */
      time_out_start_video (time_out);
    }
  else if (time_out->break_action == BREAK_ACTION_SCREENSAVER)
    {
      /* The screensaver action is deliberately *not* invoked: Lock() cannot be
       * undone by the preview's own timeout, so the user would be left at a
       * password prompt. Its on-screen result is the same window plus a dark
       * backdrop, so the window is shown and a note in the settings dialog
       * explains that the session itself is not locked here. */
      time_out_lock_screen_clear_background (time_out->lock_screen);
    }

  /* No fade-in for a preview: a window that starts invisible and fades in
   * over a configured duration makes the position and size impossible to
   * judge for the first seconds. */
  time_out_lock_screen_set_opacity (time_out->lock_screen, 1.0);

  /* A preview always shows the window, including over a video: the window is
   * what carries the click/timeout dismissal, and without it the only way to
   * close the preview would be to wait for the player. In a real video break
   * the window is skipped, but a preview must always stay dismissible. */
  if (!time_out_lock_screen_show_preview (time_out->lock_screen,
                                          time_out->lock_countdown_seconds,
                                          fullscreen_action))
    {
      /* A real break owns the screen right now; the preview would have to
       * fight it for the window and the grab. */
      CG_DEBUG ("preview refused: a break is already on screen");
      time_out_stop_video (time_out);
      time_out_stop_image_rotation (time_out);
    }
}



static void
time_out_start_lock_countdown (TimeOutPlugin *time_out)
{
  gboolean hide_window;

  g_return_if_fail (time_out != NULL);
  CG_DEBUG ("starting lock countdown");

  /* Decide once whether this break shows the message/countdown/button panel.
   * The lock screen keeps the flag until hide(), so the picture-only and
   * cover-only paths below can rely on it. */
  hide_window = time_out_break_window_hidden (time_out);
  time_out_lock_screen_set_hide_content (time_out->lock_screen, hide_window);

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

  time_out_pick_break_message (time_out);

  /* The countdown text can be hidden for breaks where looking at the screen
   * is exactly what the user is trying to avoid. The window still closes by
   * itself when the time is up. */
  time_out_lock_screen_set_countdown_visible (time_out->lock_screen,
                                              !time_out->hide_break_countdown);

  /* Disable postpone/cancel briefly so the break cannot be dismissed by a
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

  /* Choose what to show/start during the break. The command is started first
   * so that a slow-to-launch action (a video player, a screensaver round trip)
   * cannot delay it. */
  if (time_out->break_command_enabled)
    time_out_run_break_command (time_out);

  /* "Nothing on screen" is only honoured when there really is a command to
   * run; with the switch off or the command empty the break would be a silent
   * no-op, so the normal window is shown instead. */
  if (time_out->break_action == BREAK_ACTION_NONE &&
      time_out->break_command_enabled &&
      time_out->break_command != NULL && *time_out->break_command != '\0')
    {
      /* The command is the whole break. The lock countdown still runs, but
       * there is no window to show and no Resume button, so the break has to
       * end by itself - the same situation as a video break, handled in
       * time_out_lock_countdown_finish(). */
      CG_DEBUG ("break action is 'nothing'; running headless break");
      return;
    }

  if (time_out->break_action == BREAK_ACTION_SCREENSAVER)
    {
      /* Ask the desktop's screensaver to activate; the plugin window is
       * still on top so the countdown remains visible where supported. */
      time_out_start_screensaver ();
      if (hide_window)
        {
          /* Only the screensaver: no break panel on top of it. The lock
           * countdown still runs and ends the break below. */
          CG_DEBUG ("break window hidden; screensaver only");
          return;
        }
    }
  else if (time_out->break_action == BREAK_ACTION_IMAGE)
    {
      /* Show the configured images, switching every image_rotate_seconds.
       * Starting the rotation here means it always reflects the settings as
       * they are when the break begins. */
      time_out_start_image_rotation (time_out);
    }
  else if (time_out->break_action == BREAK_ACTION_VIDEO &&
           time_out->break_video_path != NULL)
    {
      /* A fullscreen video player replaces the lock-screen overlay so the
       * clip (e.g. an eye-exercise video) is actually visible. The lock
       * countdown keeps running; its finish handler stops the player. If no
       * file was chosen we fall through to the normal lock-screen window. */
      time_out_start_video (time_out);
      return;
    }

  /* Display the lock screen. If the keyboard is already grabbed (screen saver
   * or lock screen active), show() returns FALSE: skip this break quietly and
   * start a fresh work cycle instead of leaving a stuck modal/overlay behind. */
  if (!time_out_lock_screen_show (time_out->lock_screen,
                                  time_out->lock_countdown_seconds))
    {
      CG_DEBUG ("screen is locked; skipping break");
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
  CG_DEBUG ("stopping break countdown");

  /* Stop the countdown */
  time_out_countdown_stop (time_out->break_countdown);
}



static void 
time_out_stop_lock_countdown (TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);
  CG_DEBUG ("stopping lock countdown");

  /* Stop a break video player if one was launched */
  time_out_stop_video (time_out);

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

  /* Stop the image rotation before the window goes away, so the timer cannot
   * fire against a hidden window and the file list is freed. */
  time_out_stop_image_rotation (time_out);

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



/* Show the next image in the rotation. Returns FALSE once the source is gone
 * so a finished break stops the timer. */
static gboolean
time_out_image_rotate_tick (gpointer user_data)
{
  TimeOutPlugin *time_out = user_data;

  g_return_val_if_fail (time_out != NULL, G_SOURCE_REMOVE);

  if (time_out->image_rotation == NULL || time_out->image_rotation->len == 0)
    {
      time_out->image_rotate_source = 0;
      return G_SOURCE_REMOVE;
    }

  time_out->image_rotation_index =
      (time_out->image_rotation_index + 1) % time_out->image_rotation->len;

  time_out_lock_screen_set_background_image (
      time_out->lock_screen,
      (const gchar *) g_ptr_array_index (time_out->image_rotation,
                                         time_out->image_rotation_index),
      time_out->image_fade_ms);

  return G_SOURCE_CONTINUE;
}

/* Build the image set for this break and start switching. With one image, or
 * with rotation switched off, the first image is shown and no timer runs. */
static void
time_out_start_image_rotation (TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);

  time_out_stop_image_rotation (time_out);

  time_out->image_rotation = chronoguard_images_collect (
      time_out->break_image_path,
      time_out->break_image_dir,
      time_out->break_image_list);
  time_out->image_rotation_index = 0;

  if (time_out->image_rotation->len == 0)
    {
      /* Nothing usable was configured. Clear the background rather than
       * leaving whatever the previous break put there. */
      time_out_lock_screen_clear_background (time_out->lock_screen);
      CG_DEBUG ("break images: no usable files configured");
      return;
    }

  CG_DEBUG ("break images: %u file(s), switching every %d s, fade %d ms",
       time_out->image_rotation->len, time_out->image_rotate_seconds,
       time_out->image_fade_ms);

  /* The first image shows immediately; the cross-fade only applies when the
   * rotation switches to the next picture. */
  time_out_lock_screen_set_background_image (
      time_out->lock_screen,
      (const gchar *) g_ptr_array_index (time_out->image_rotation, 0),
      0);

  if (time_out->image_rotation->len > 1 && time_out->image_rotate_seconds > 0)
    {
      time_out->image_rotate_source =
          g_timeout_add_seconds ((guint) time_out->image_rotate_seconds,
                                 time_out_image_rotate_tick, time_out);
    }
}

static void
time_out_stop_image_rotation (TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);

  if (time_out->image_rotate_source != 0)
    {
      g_source_remove (time_out->image_rotate_source);
      time_out->image_rotate_source = 0;
    }

  if (time_out->image_rotation != NULL)
    {
      g_ptr_array_free (time_out->image_rotation, TRUE);
      time_out->image_rotation = NULL;
    }

  time_out->image_rotation_index = 0;
}



/* Ask the desktop's screensaver to take over the screen. Used both by the
 * "Start screensaver" break action and by the still-idle auto-resume path.
 *
 * `xset s activate` only forces the X server's own blanking, which is a
 * different mechanism from the screensaver daemon: measured on XFCE 4.20 the
 * X11 state flipped to ScreenSaverOn while xfce4-screensaver kept reporting
 * GetActive() == false, i.e. nothing was actually covering the desktop and no
 * lock happened. The daemon's D-Bus interface is the way to really start it,
 * so that is tried first and `xset` is kept as a last resort for a bare X
 * session without a screensaver service. */
static void
time_out_start_screensaver (void)
{
  GDBusConnection *bus;
  GVariant        *reply;
  GError          *error = NULL;
  gboolean         activated = FALSE;

  bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, NULL);
  if (bus != NULL)
    {
      /* Lock() is preferred over SetActive(TRUE): it also locks the session,
       * which is what "keep the screen covered" has to mean after a break. */
      reply = g_dbus_connection_call_sync (
          bus, "org.xfce.ScreenSaver", "/org/xfce/ScreenSaver",
          "org.xfce.ScreenSaver", "Lock", NULL, NULL,
          G_DBUS_CALL_FLAGS_NO_AUTO_START, 1000, NULL, &error);

      if (reply == NULL)
        {
          g_clear_error (&error);
          reply = g_dbus_connection_call_sync (
              bus, "org.gnome.ScreenSaver", "/org/gnome/ScreenSaver",
              "org.gnome.ScreenSaver", "Lock", NULL, NULL,
              G_DBUS_CALL_FLAGS_NO_AUTO_START, 1000, NULL, &error);
        }

      if (reply != NULL)
        {
          activated = TRUE;
          g_variant_unref (reply);
        }
      else
        {
          CG_DEBUG ("no screensaver service answered Lock(): %s",
                    error != NULL ? error->message : "unknown error");
          g_clear_error (&error);
        }

      g_object_unref (bus);
    }

  if (activated)
    return;

  if (!g_spawn_command_line_async ("xset s activate", &error))
    {
      g_warning ("Failed to start screensaver: %s",
                 error != NULL ? error->message : "unknown error");
      g_clear_error (&error);
    }
}


/* Run the user's break command. This is deliberately fire-and-forget: the
 * command may be a long-running helper (a lamp driver, a music player), so its
 * exit is not watched and its output is discarded. A shell is used so that
 * pipes, quoting and environment expansion behave the way the user expects
 * from a terminal. */
static void
time_out_run_break_command (TimeOutPlugin *time_out)
{
  GError *error = NULL;

  g_return_if_fail (time_out != NULL);

  if (!time_out->break_command_enabled)
    return;

  if (time_out->break_command == NULL || *time_out->break_command == '\0')
    {
      CG_DEBUG ("break command enabled but empty; nothing to run");
      return;
    }

  CG_DEBUG ("running break command: %s", time_out->break_command);

  if (!g_spawn_command_line_async (time_out->break_command, &error))
    {
      /* A broken command must not break the break itself. */
      g_warning ("Failed to run break command \"%s\": %s",
                 time_out->break_command,
                 error != NULL ? error->message : "unknown error");
      g_clear_error (&error);
    }
}


/* Launch a fullscreen video player for the "Play a video" break action.
 * mpv is preferred (quiet, loops the file, and can be stopped by PID when the
 * break ends); vlc and ffplay are fallbacks, and the desktop's default video
 * handler is the last resort. The player replaces the lock-screen overlay so
 * the video is actually visible (e.g. an eye-exercise clip). */
static void
time_out_start_video (TimeOutPlugin *time_out)
{
  const gchar   *path;
  gchar         *player = NULL;
  const gchar   *candidates[] = { "mpv", "vlc", "ffplay", NULL };
  GPtrArray     *args;
  GError        *error = NULL;
  GPid           pid = 0;
  gint           i;

  g_return_if_fail (time_out != NULL);

  /* Never stack two players. */
  time_out_stop_video (time_out);

  path = time_out->break_video_path;
  if (path == NULL || *path == '\0')
    {
      g_warning ("No video file configured for the break video action");
      return;
    }

  for (i = 0; candidates[i] != NULL; i++)
    {
      player = g_find_program_in_path (candidates[i]);
      if (player != NULL)
        break;
    }

  if (player != NULL)
    {
      args = g_ptr_array_new_with_free_func (g_free);
      g_ptr_array_add (args, g_strdup (player));
      if (g_strstr_len (player, -1, "mpv") != NULL)
        {
          g_ptr_array_add (args, g_strdup ("--fullscreen"));
          g_ptr_array_add (args, g_strdup ("--loop-file=inf"));
          g_ptr_array_add (args, g_strdup ("--no-osd-bar"));
          g_ptr_array_add (args, g_strdup ("--force-window=yes"));
        }
      else if (g_strstr_len (player, -1, "vlc") != NULL)
        {
          g_ptr_array_add (args, g_strdup ("--fullscreen"));
          g_ptr_array_add (args, g_strdup ("--loop"));
          g_ptr_array_add (args, g_strdup ("--no-video-title-show"));
        }
      else
        {
          g_ptr_array_add (args, g_strdup ("-fs"));
          g_ptr_array_add (args, g_strdup ("-loop"));
          g_ptr_array_add (args, g_strdup ("0"));
        }
      g_ptr_array_add (args, g_strdup (path));
      g_ptr_array_add (args, NULL);

      if (!g_spawn_async (NULL, (gchar **) args->pdata, NULL,
                          G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD,
                          NULL, NULL, &pid, &error))
        {
          g_warning ("Failed to start video player: %s",
                     error != NULL ? error->message : "unknown error");
          g_clear_error (&error);
          pid = 0;
        }
      g_ptr_array_free (args, TRUE);
      g_free (player);
    }

  if (pid > 0)
    time_out->video_player_pid = pid;
  else
    {
      /* Last resort: hand the file to the desktop's default video app. */
      gchar *argv[] = { (gchar *) "xdg-open", (gchar *) path, NULL };
      if (!g_spawn_async (NULL, argv, NULL, G_SPAWN_SEARCH_PATH,
                          NULL, NULL, NULL, &error))
        {
          g_warning ("Failed to open break video: %s",
                     error != NULL ? error->message : "unknown error");
          g_clear_error (&error);
        }
    }
}


/* Terminate the external player started for a video break. Safe when no
 * player is running (the common case for the other break actions). */
static void
time_out_stop_video (TimeOutPlugin *time_out)
{
  g_return_if_fail (time_out != NULL);

  if (time_out->video_player_pid > 0)
    {
      kill (time_out->video_player_pid, SIGTERM);
      g_spawn_close_pid (time_out->video_player_pid);
      time_out->video_player_pid = 0;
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

  /* A video break has no overlay window with a Resume button, so it must end
   * automatically regardless of the auto-resume switch (otherwise the player
   * would keep running with no way for the user to dismiss it). A "nothing"
   * break has no window at all and needs the same treatment - but only when it
   * really ran headless; with no command it fell back to the normal window. */
  if (time_out->break_action == BREAK_ACTION_VIDEO ||
      (time_out->break_action == BREAK_ACTION_NONE &&
       time_out->break_command_enabled &&
       time_out->break_command != NULL && *time_out->break_command != '\0') ||
      time_out_break_window_hidden (time_out))
    {
      /* No panel means no Resume button to wait for, so the break has to end
       * by itself: the hidden panel/cover is torn down and a new work cycle
       * starts, exactly like a video break. */
      time_out_stop_lock_countdown (time_out);
      time_out_start_break_countdown (time_out, time_out->break_countdown_seconds);
      return;
    }

  if (time_out->auto_resume)
  {
    gboolean still_away = FALSE;

    /* The decision has to be made before the window is torn down, as that
     * release of the keyboard grab counts as activity on some setups. */
    if (time_out->resume_screensaver)
      {
        gint idle_seconds = time_out_idle_get_seconds ();

        still_away = idle_seconds >= time_out->resume_idle_seconds;
        CG_DEBUG ("break over, idle %d s (threshold %d s) -> %s",
             idle_seconds, time_out->resume_idle_seconds,
             still_away ? "keep screen covered" : "resume work");
      }

    /* Stop lock countdown (also hides the break window) */
    time_out_stop_lock_countdown (time_out);

    if (still_away)
      {
        time_out_start_screensaver ();
        CG_DEBUG ("still idle after the break; screensaver started");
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
