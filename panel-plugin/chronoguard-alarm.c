/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 ramble
 * Derived in part from xfce4-timer-plugin (XFCE team, GPL-2.0-or-later).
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

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include <glib.h>
#include <glib/gi18n-lib.h>
#include <time.h>
#include <gtk/gtk.h>
#include <libxfce4util/libxfce4util.h>

#ifdef HAVE_LIBNOTIFY
#include <libnotify/notify.h>
#endif

#include "chronoguard-alarm.h"

struct _ChronoGuardAlarm
{
  gchar    *name;
  gchar    *command;
  gchar    *info;
  gchar    *message;           /* notification text shown when it fires */
  gint      time;              /* seconds, wall-clock minutes, or interval amount */
  ChronoGuardAlarmMode mode;
  ChronoGuardAlarmUnit interval_unit;
  gboolean  is_utc;
  gboolean  auto_start;

  /* Calendar schedule (mode == CHRONOGUARD_ALARM_SCHEDULE). `time` holds the
   * firing time of day as minutes since midnight. Dates are YYYYMMDD ints. */
  ChronoGuardScheduleKind schedule_kind;
  guint8    weekdays;          /* bitmask, bit 0 = Sunday */
  gint      start_date;        /* 0 = from today */
  gint      end_date;          /* 0 = forever */
  gint      end_count;         /* 0 = unlimited */
  gint      fired_count;       /* firings so far, persisted for count limits */

  /* Whether the reminder re-arms after firing. Time-of-day reminders repeat by
   * default (same time the next day); countdowns do not, they are one-shot
   * unless the user explicitly asks for a repeat. */
  gboolean  repeat;

  gboolean  timer_on;
  gboolean  is_paused;
  gboolean  is_repeating;
  /* Runtime only, never persisted: TRUE once the reminder has fired and stayed
   * stopped. Lets the list say "done" for a finished one-shot instead of the
   * ambiguous "stopped", which also describes a never-started reminder. */
  gboolean  fired;
  gint      rem_repetitions;

  ChronoGuardAlarm *next_alarm;
  gint      next_index;        /* persisted index of next alarm, -1 = none */

  /* Restored from the rc file so a reminder the user left running comes back
   * running. resume_remaining is the seconds that were left when the session
   * ended; it is 0 for time-of-day reminders, which recompute their target. */
  gboolean  resume_on_load;
  gint      resume_remaining;
  /* The user pressed Stop on a reminder that is marked "start when the panel
   * loads". That decision must outlive the session, otherwise the reminder
   * came back running after every reboot and Stop looked useless. */
  gboolean  stopped_explicitly;

  GTimer   *timer;
  guint     timeout_id;
  guint     repeat_timeout_id;
  gint      timeout_period_in_sec;

  gint      index;             /* stable position in engine list */
  gpointer  engine;            /* owning engine */
};

struct _ChronoGuardAlarmEngine
{
  GList    *alarms;
  gboolean  nowin_if_command;
  gboolean  use_global_command;
  gchar    *global_command;
  gboolean  repeat_command;
  gint      repetitions;
  gint      repeat_interval;
  guint     update_timeout_id; /* single shared tick for all alarms */
  /* Owner-supplied "is the screen busy?" probe. When it returns TRUE at fire
   * time the engine uses a transient notification instead of a dialog. */
  ChronoGuardBusyCheck busy_check;
  gpointer             busy_check_data;
};


/* ==================== Alarm ==================== */

ChronoGuardAlarm *
chronoguard_alarm_new (const gchar *name)
{
  ChronoGuardAlarm *alarm = g_new0 (ChronoGuardAlarm, 1);

  alarm->name = g_strdup (name != NULL ? name : "");
  alarm->command = g_strdup ("");
  alarm->info = g_strdup ("");
  alarm->message = g_strdup ("");
  alarm->time = 300;
  alarm->mode = CHRONOGUARD_ALARM_COUNTDOWN;
  alarm->interval_unit = CHRONOGUARD_UNIT_MINUTES;
  alarm->schedule_kind = CHRONOGUARD_SCHEDULE_ONCE;
  alarm->weekdays = 0;
  alarm->start_date = 0;
  alarm->end_date = 0;
  alarm->end_count = 0;
  alarm->fired_count = 0;
  alarm->is_utc = FALSE;
  alarm->auto_start = FALSE;
  alarm->repeat = FALSE;
  alarm->resume_on_load = FALSE;
  alarm->resume_remaining = 0;
  alarm->stopped_explicitly = FALSE;
  alarm->next_index = -1;
  alarm->index = -1;
  alarm->engine = NULL;

  return alarm;
}

void
chronoguard_alarm_free (ChronoGuardAlarm *alarm)
{
  if (alarm == NULL)
    return;

  if (alarm->timer != NULL)
    g_timer_destroy (alarm->timer);
  if (alarm->timeout_id != 0)
    g_source_remove (alarm->timeout_id);
  if (alarm->repeat_timeout_id != 0)
    g_source_remove (alarm->repeat_timeout_id);

  g_free (alarm->name);
  g_free (alarm->command);
  g_free (alarm->info);
  g_free (alarm->message);
  g_free (alarm);
}

const gchar *
chronoguard_alarm_get_name (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->name : "";
}

void
chronoguard_alarm_set_name (ChronoGuardAlarm *alarm, const gchar *name)
{
  g_return_if_fail (alarm != NULL);
  g_free (alarm->name);
  alarm->name = g_strdup (name != NULL ? name : "");
}

const gchar *
chronoguard_alarm_get_command (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->command : "";
}

void
chronoguard_alarm_set_command (ChronoGuardAlarm *alarm, const gchar *command)
{
  g_return_if_fail (alarm != NULL);
  g_free (alarm->command);
  alarm->command = g_strdup (command != NULL ? command : "");
}

const gchar *
chronoguard_alarm_get_info (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->info : "";
}

void
chronoguard_alarm_set_info (ChronoGuardAlarm *alarm, const gchar *info)
{
  g_return_if_fail (alarm != NULL);
  g_free (alarm->info);
  alarm->info = g_strdup (info != NULL ? info : "");
}

const gchar *
chronoguard_alarm_get_message (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->message : "";
}

void
chronoguard_alarm_set_message (ChronoGuardAlarm *alarm, const gchar *message)
{
  g_return_if_fail (alarm != NULL);
  g_free (alarm->message);
  alarm->message = g_strdup (message != NULL ? message : "");
}

gint
chronoguard_alarm_get_time (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->time : 0;
}

void
chronoguard_alarm_set_time (ChronoGuardAlarm *alarm, gint time)
{
  g_return_if_fail (alarm != NULL);
  alarm->time = time;
}

ChronoGuardAlarmMode
chronoguard_alarm_get_mode (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->mode : CHRONOGUARD_ALARM_COUNTDOWN;
}

void
chronoguard_alarm_set_mode (ChronoGuardAlarm *alarm, ChronoGuardAlarmMode mode)
{
  g_return_if_fail (alarm != NULL);

  /* Switching the kind of reminder retunes the repeat default, because the
   * three kinds differ in what "firing once" means: a time-of-day reminder
   * naturally recurs every day, a plain countdown is normally one-shot, and an
   * interval reminder is repeating by definition (that is what "every N"
   * means). Without this an edited alarm could keep a repeat flag that
   * contradicts its new type. */
  /* A calendar schedule manages its own re-arming through its end conditions,
   * so repeat has no meaning there; treat it as repeating for the UI's sake. */
  if (alarm->mode != mode)
    alarm->repeat = (mode != CHRONOGUARD_ALARM_COUNTDOWN);

  alarm->mode = mode;
}

gboolean
chronoguard_alarm_get_is_countdown (ChronoGuardAlarm *alarm)
{
  return alarm == NULL || alarm->mode == CHRONOGUARD_ALARM_COUNTDOWN;
}

void
chronoguard_alarm_set_is_countdown (ChronoGuardAlarm *alarm, gboolean value)
{
  g_return_if_fail (alarm != NULL);
  chronoguard_alarm_set_mode (alarm, value ? CHRONOGUARD_ALARM_COUNTDOWN
                                            : CHRONOGUARD_ALARM_TIME_OF_DAY);
}

ChronoGuardAlarmUnit
chronoguard_alarm_get_interval_unit (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->interval_unit : CHRONOGUARD_UNIT_MINUTES;
}

void
chronoguard_alarm_set_interval_unit (ChronoGuardAlarm *alarm, ChronoGuardAlarmUnit unit)
{
  g_return_if_fail (alarm != NULL);
  alarm->interval_unit = unit;
}

ChronoGuardScheduleKind
chronoguard_alarm_get_schedule_kind (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->schedule_kind : CHRONOGUARD_SCHEDULE_ONCE;
}

void
chronoguard_alarm_set_schedule_kind (ChronoGuardAlarm      *alarm,
                                     ChronoGuardScheduleKind kind)
{
  g_return_if_fail (alarm != NULL);
  alarm->schedule_kind = kind;
}

guint8
chronoguard_alarm_get_weekdays (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->weekdays : 0;
}

void
chronoguard_alarm_set_weekdays (ChronoGuardAlarm *alarm, guint8 mask)
{
  g_return_if_fail (alarm != NULL);
  alarm->weekdays = mask;
}

gint
chronoguard_alarm_get_start_date (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->start_date : 0;
}

void
chronoguard_alarm_set_start_date (ChronoGuardAlarm *alarm, gint date)
{
  g_return_if_fail (alarm != NULL);
  alarm->start_date = date;
}

gint
chronoguard_alarm_get_end_date (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->end_date : 0;
}

void
chronoguard_alarm_set_end_date (ChronoGuardAlarm *alarm, gint date)
{
  g_return_if_fail (alarm != NULL);
  alarm->end_date = date;
}

gint
chronoguard_alarm_get_end_count (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->end_count : 0;
}

void
chronoguard_alarm_set_end_count (ChronoGuardAlarm *alarm, gint count)
{
  g_return_if_fail (alarm != NULL);
  alarm->end_count = count;
}

gint
chronoguard_alarm_get_fired_count (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->fired_count : 0;
}

void
chronoguard_alarm_set_fired_count (ChronoGuardAlarm *alarm, gint count)
{
  g_return_if_fail (alarm != NULL);
  alarm->fired_count = count;
}

gboolean
chronoguard_alarm_get_is_utc (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->is_utc : FALSE;
}

void
chronoguard_alarm_set_is_utc (ChronoGuardAlarm *alarm, gboolean value)
{
  g_return_if_fail (alarm != NULL);
  alarm->is_utc = value;
}

gboolean
chronoguard_alarm_get_auto_start (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->auto_start : FALSE;
}

void
chronoguard_alarm_set_auto_start (ChronoGuardAlarm *alarm, gboolean value)
{
  g_return_if_fail (alarm != NULL);
  alarm->auto_start = value;
  /* Ticking "start automatically" is the user asking for it to run, so it
   * cancels an earlier explicit Stop. During load this runs before the
   * "stopped" entry is read, so the file still has the last word. */
  if (value)
    alarm->stopped_explicitly = FALSE;
}

gboolean
chronoguard_alarm_get_repeat (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->repeat : FALSE;
}

void
chronoguard_alarm_set_repeat (ChronoGuardAlarm *alarm, gboolean value)
{
  g_return_if_fail (alarm != NULL);
  alarm->repeat = value;
}

ChronoGuardAlarm *
chronoguard_alarm_get_next_alarm (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->next_alarm : NULL;
}

void
chronoguard_alarm_set_next_alarm (ChronoGuardAlarm *alarm, ChronoGuardAlarm *next)
{
  g_return_if_fail (alarm != NULL);
  alarm->next_alarm = next;
  alarm->next_index = (next != NULL) ? next->index : -1;
}

gboolean
chronoguard_alarm_get_timer_on (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->timer_on : FALSE;
}

gboolean
chronoguard_alarm_get_is_paused (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->is_paused : FALSE;
}

gboolean
chronoguard_alarm_get_fired (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->fired : FALSE;
}

gint
chronoguard_alarm_get_remaining (ChronoGuardAlarm *alarm)
{
  gint elapsed;

  if (alarm == NULL || !alarm->timer_on || alarm->timer == NULL)
    return -1;

  elapsed = (gint) g_timer_elapsed (alarm->timer, NULL);
  return alarm->timeout_period_in_sec - elapsed;
}

gint
chronoguard_alarm_get_index (ChronoGuardAlarm *alarm)
{
  return alarm != NULL ? alarm->index : -1;
}

/* ==================== Engine lifecycle ==================== */

ChronoGuardAlarmEngine *
chronoguard_alarm_engine_new (void)
{
  ChronoGuardAlarmEngine *engine = g_new0 (ChronoGuardAlarmEngine, 1);

  engine->global_command = g_strdup ("");
  engine->repetitions = 1;
  engine->repeat_interval = 10;

  return engine;
}

void
chronoguard_alarm_engine_set_busy_check (ChronoGuardAlarmEngine *engine,
                                         ChronoGuardBusyCheck    cb,
                                         gpointer                user_data)
{
  g_return_if_fail (engine != NULL);

  engine->busy_check = cb;
  engine->busy_check_data = user_data;
}

void
chronoguard_alarm_engine_free (ChronoGuardAlarmEngine *engine)
{
  GList *li;

  if (engine == NULL)
    return;

  if (engine->update_timeout_id != 0)
    g_source_remove (engine->update_timeout_id);

  for (li = engine->alarms; li != NULL; li = li->next)
    {
      ChronoGuardAlarm *alarm = li->data;
      alarm->engine = NULL;
      chronoguard_alarm_free (alarm);
    }
  g_list_free (engine->alarms);

  g_free (engine->global_command);
  g_free (engine);
}

GList *
chronoguard_alarm_engine_get_alarms (ChronoGuardAlarmEngine *engine)
{
  return engine != NULL ? engine->alarms : NULL;
}

static void
alarm_engine_reindex (ChronoGuardAlarmEngine *engine)
{
  GList *li;
  gint i = 0;

  for (li = engine->alarms; li != NULL; li = li->next, i++)
    ((ChronoGuardAlarm *) li->data)->index = i;
}

void
chronoguard_alarm_engine_add (ChronoGuardAlarmEngine *engine, ChronoGuardAlarm *alarm)
{
  g_return_if_fail (engine != NULL && alarm != NULL);

  if (g_list_find (engine->alarms, alarm) != NULL)
    return;

  alarm->engine = engine;
  engine->alarms = g_list_append (engine->alarms, alarm);
  alarm_engine_reindex (engine);
}

void
chronoguard_alarm_engine_remove (ChronoGuardAlarmEngine *engine, ChronoGuardAlarm *alarm)
{
  GList *li;

  g_return_if_fail (engine != NULL && alarm != NULL);

  /* Clear any alarm that points at the one being removed */
  for (li = engine->alarms; li != NULL; li = li->next)
    {
      ChronoGuardAlarm *a = li->data;
      if (a->next_alarm == alarm)
        a->next_alarm = NULL;
    }

  engine->alarms = g_list_remove (engine->alarms, alarm);
  alarm->engine = NULL;
  chronoguard_alarm_free (alarm);
  alarm_engine_reindex (engine);
}

void
chronoguard_alarm_engine_move_up (ChronoGuardAlarmEngine *engine, ChronoGuardAlarm *alarm)
{
  gint pos;

  g_return_if_fail (engine != NULL && alarm != NULL);
  pos = g_list_index (engine->alarms, alarm);
  if (pos <= 0)
    return;
  engine->alarms = g_list_remove (engine->alarms, alarm);
  engine->alarms = g_list_insert (engine->alarms, alarm, pos - 1);
  alarm_engine_reindex (engine);
}

void
chronoguard_alarm_engine_move_down (ChronoGuardAlarmEngine *engine, ChronoGuardAlarm *alarm)
{
  gint pos, len;

  g_return_if_fail (engine != NULL && alarm != NULL);
  pos = g_list_index (engine->alarms, alarm);
  len = g_list_length (engine->alarms);
  if (pos < 0 || pos >= len - 1)
    return;
  engine->alarms = g_list_remove (engine->alarms, alarm);
  engine->alarms = g_list_insert (engine->alarms, alarm, pos + 1);
  alarm_engine_reindex (engine);
}

void
chronoguard_alarm_engine_clear (ChronoGuardAlarmEngine *engine)
{
  GList *li;

  g_return_if_fail (engine != NULL);
  for (li = engine->alarms; li != NULL; li = li->next)
    {
      ChronoGuardAlarm *alarm = li->data;
      alarm->engine = NULL;
      chronoguard_alarm_free (alarm);
    }
  g_list_free (engine->alarms);
  engine->alarms = NULL;
}

/* ---- Global options ---- */

gboolean
chronoguard_alarm_engine_get_nowin_if_command (ChronoGuardAlarmEngine *engine)
{ return engine ? engine->nowin_if_command : FALSE; }

void
chronoguard_alarm_engine_set_nowin_if_command (ChronoGuardAlarmEngine *engine, gboolean v)
{ if (engine) engine->nowin_if_command = v; }

gboolean
chronoguard_alarm_engine_get_use_global_command (ChronoGuardAlarmEngine *engine)
{ return engine ? engine->use_global_command : FALSE; }

void
chronoguard_alarm_engine_set_use_global_command (ChronoGuardAlarmEngine *engine, gboolean v)
{ if (engine) engine->use_global_command = v; }

const gchar *
chronoguard_alarm_engine_get_global_command (ChronoGuardAlarmEngine *engine)
{ return engine ? engine->global_command : ""; }

void
chronoguard_alarm_engine_set_global_command (ChronoGuardAlarmEngine *engine, const gchar *v)
{
  if (engine == NULL) return;
  g_free (engine->global_command);
  engine->global_command = g_strdup (v != NULL ? v : "");
}

gboolean
chronoguard_alarm_engine_get_repeat_command (ChronoGuardAlarmEngine *engine)
{ return engine ? engine->repeat_command : FALSE; }

void
chronoguard_alarm_engine_set_repeat_command (ChronoGuardAlarmEngine *engine, gboolean v)
{ if (engine) engine->repeat_command = v; }

gint
chronoguard_alarm_engine_get_repetitions (ChronoGuardAlarmEngine *engine)
{ return engine ? engine->repetitions : 1; }

void
chronoguard_alarm_engine_set_repetitions (ChronoGuardAlarmEngine *engine, gint v)
{ if (engine) engine->repetitions = v; }

gint
chronoguard_alarm_engine_get_repeat_interval (ChronoGuardAlarmEngine *engine)
{ return engine ? engine->repeat_interval : 10; }

void
chronoguard_alarm_engine_set_repeat_interval (ChronoGuardAlarmEngine *engine, gint v)
{ if (engine) engine->repeat_interval = v; }

/* ---- Timer engine ---- */

#define ALARM_UPDATE_INTERVAL 1000 /* ms */

static gboolean alarm_update_function (gpointer data);

/* Data carried by a pending notification dialog. The alarm is referenced by its
 * index rather than by pointer, because the user may remove it from the list
 * while the notification is still on screen. */
typedef struct
{
  ChronoGuardAlarmEngine *engine;
  gint                    alarm_index;
} AlarmNotifyData;

static void
alarm_notify_response (GtkDialog *dialog, gint response_id, AlarmNotifyData *nd)
{
  if (response_id == GTK_RESPONSE_ACCEPT)
    {
      ChronoGuardAlarm *alarm = g_list_nth_data (nd->engine->alarms, nd->alarm_index);
      if (alarm != NULL)
        chronoguard_alarm_engine_restart_alarm (nd->engine, alarm);
    }
  gtk_widget_destroy (GTK_WIDGET (dialog));
}

static void
alarm_notify_destroy (GtkWidget *dialog, AlarmNotifyData *nd)
{
  (void) dialog;
  g_free (nd);
}

/* The centre-screen dialog. Shown only when the screen is idle, or as a
 * fallback when a desktop notification cannot be delivered. It never uses
 * gtk_dialog_run(): that enters a nested main loop and would block chained
 * "then start" reminders until the user clicked a button. */
static void
alarm_show_dialog (ChronoGuardAlarmEngine *engine,
                   ChronoGuardAlarm        *alarm,
                   const gchar             *message,
                   const gchar             *title)
{
  GtkWidget       *dialog;
  AlarmNotifyData *nd;

  dialog = gtk_message_dialog_new (NULL, GTK_DIALOG_DESTROY_WITH_PARENT,
                                   GTK_MESSAGE_INFO, GTK_BUTTONS_NONE,
                                   "%s", message);
  gtk_window_set_keep_above (GTK_WINDOW (dialog), TRUE);
  gtk_window_set_title (GTK_WINDOW (dialog), title);
  gtk_window_set_icon_name (GTK_WINDOW (dialog), "chronoguard");
  gtk_dialog_add_button (GTK_DIALOG (dialog), _("_Close"), GTK_RESPONSE_CLOSE);
  gtk_dialog_add_button (GTK_DIALOG (dialog), _("_Restart timer"), GTK_RESPONSE_ACCEPT);

  nd = g_new0 (AlarmNotifyData, 1);
  nd->engine = engine;
  nd->alarm_index = alarm->index;

  g_signal_connect (dialog, "response", G_CALLBACK (alarm_notify_response), nd);
  g_signal_connect (dialog, "destroy", G_CALLBACK (alarm_notify_destroy), nd);

  gtk_widget_show (dialog);
}

#ifdef HAVE_LIBNOTIFY
/* Transient desktop notification for a busy screen: lives in the notification
 * area, never grabs focus or covers the screen, and expires after a few
 * seconds. If no daemon answers, fall back to alarm_show_dialog() directly
 * (never back into the dispatcher, which would recurse). */
static void
alarm_fire_transient_notification (ChronoGuardAlarmEngine *engine,
                                   ChronoGuardAlarm        *alarm,
                                   const gchar             *message,
                                   const gchar             *title)
{
  NotifyNotification *note;
  GError             *error = NULL;

  if (!notify_is_initted () && !notify_init ("chronoguard"))
    {
      alarm_show_dialog (engine, alarm, message, title);
      return;
    }

  note = notify_notification_new (title, message, "chronoguard");
  notify_notification_set_timeout (note, NOTIFY_EXPIRES_DEFAULT);
  notify_notification_set_urgency (note, NOTIFY_URGENCY_NORMAL);

  if (!notify_notification_show (note, &error))
    {
      g_warning ("Failed to show reminder notification: %s",
                 error != NULL ? error->message : "unknown error");
      if (error != NULL)
        g_error_free (error);
      g_object_unref (note);
      alarm_show_dialog (engine, alarm, message, title);
      return;
    }

  g_object_unref (note);
}
#endif

/* Decide how to present a fired reminder. Busy screen + libnotify available
 * means a transient notification; otherwise the familiar dialog. */
static void
alarm_fire_notification (ChronoGuardAlarmEngine *engine, ChronoGuardAlarm *alarm)
{
  gchar *message, *title;

  if (alarm->message != NULL && *alarm->message != '\0')
    message = g_strdup (alarm->message);
  else
    message = g_strdup_printf (_("Time is up for the reminder \"%s\"."), alarm->name);
  title = g_strdup (_("ChronoGuard reminder"));

#ifdef HAVE_LIBNOTIFY
  if (engine->busy_check != NULL &&
      engine->busy_check (engine->busy_check_data))
    alarm_fire_transient_notification (engine, alarm, message, title);
  else
#endif
    alarm_show_dialog (engine, alarm, message, title);

  g_free (message);
  g_free (title);
}

static gboolean
alarm_repeat_command (gpointer data)
{
  ChronoGuardAlarm *alarm = data;
  ChronoGuardAlarmEngine *engine = alarm->engine;

  if (alarm->rem_repetitions <= 0)
    {
      alarm->repeat_timeout_id = 0;
      alarm->is_repeating = FALSE;
      return FALSE;
    }

  if (alarm->command && *alarm->command)
    g_spawn_command_line_async (alarm->command, NULL);
  else if (engine && engine->use_global_command && engine->global_command && *engine->global_command)
    g_spawn_command_line_async (engine->global_command, NULL);

  alarm->rem_repetitions--;
  return TRUE;
}

/* Seconds covered by one unit of an interval reminder, for the units that have
 * a fixed length. Month and year return -1 because their length varies; they
 * are walked with GDateTime instead. */
static gint
interval_unit_seconds (ChronoGuardAlarmUnit unit)
{
  switch (unit)
    {
      case CHRONOGUARD_UNIT_MINUTES: return 60;
      case CHRONOGUARD_UNIT_HOURS:   return 60 * 60;
      case CHRONOGUARD_UNIT_DAYS:    return 24 * 60 * 60;
      case CHRONOGUARD_UNIT_WEEKS:   return 7 * 24 * 60 * 60;
      case CHRONOGUARD_UNIT_MONTHS:
      case CHRONOGUARD_UNIT_YEARS:
      default:                       return -1;
    }
}

/* Number of seconds from `now` until the next multiple of the interval.
 *
 * The delay is computed against the wall clock instead of simply returning the
 * interval, so the firing times stay on a fixed grid: "every 30 minutes" fires
 * at :00 and :30 rather than drifting later by the tick latency on every
 * round. A remainder of 0 (we are exactly on a boundary) means the next
 * occurrence is one full interval away, not zero - returning 0 would make the
 * reminder fire, restart, compute 0 again and fire once per second.
 */
static gint
interval_seconds_until_next_fixed (ChronoGuardAlarm *alarm)
{
  gint unit_seconds = interval_unit_seconds (alarm->interval_unit);
  gint step = alarm->time * unit_seconds;
  GDateTime *now;
  gint64 now_secs;
  gint remainder;

  if (step <= 0)
    return 0;

  now = alarm->is_utc ? g_date_time_new_now_utc () : g_date_time_new_now_local ();
  now_secs = g_date_time_to_unix (now);
  g_date_time_unref (now);

  remainder = (gint) (((now_secs % step) + step) % step);

  if (remainder == 0)
    return step;

  return step - remainder;
}

/* Seconds until the next calendar occurrence of a month/year interval.
 *
 * Month lengths vary, so adding N*30 days would slowly rotate the reminder
 * through the calendar. GDateTime walks real calendar months and clamps the
 * day (31 Jan + 1 month is 28/29 Feb), which is what a user means by "every
 * month".
 */
static gint
interval_seconds_until_next_calendar (ChronoGuardAlarm *alarm)
{
  GDateTime *now, *next;
  gint amount = alarm->time;
  gint64 diff;

  if (amount <= 0)
    return 0;

  now = alarm->is_utc ? g_date_time_new_now_utc () : g_date_time_new_now_local ();

  if (alarm->interval_unit == CHRONOGUARD_UNIT_MONTHS)
    next = g_date_time_add_months (now, amount);
  else
    next = g_date_time_add_years (now, amount);

  diff = g_date_time_difference (next, now) / G_TIME_SPAN_SECOND;

  g_date_time_unref (next);
  g_date_time_unref (now);

  /* Round up so we never land a fraction of a second before the target. */
  return (gint) diff;
}

static gint
interval_seconds_until_next (ChronoGuardAlarm *alarm)
{
  if (alarm->interval_unit == CHRONOGUARD_UNIT_MONTHS
      || alarm->interval_unit == CHRONOGUARD_UNIT_YEARS)
    return interval_seconds_until_next_calendar (alarm);

  return interval_seconds_until_next_fixed (alarm);
}

/* ---- Calendar schedule -------------------------------------------------- */

/* Helper: does this GDate match the schedule's day rule? */
static gboolean
schedule_day_matches (ChronoGuardScheduleKind kind,
                      guint8                  weekdays,
                      const GDate            *day,
                      gint                    start_date)
{
  guint      d, m;
  guint8     bit;
  GDateWeekday wd;

  switch (kind)
    {
    case CHRONOGUARD_SCHEDULE_ONCE:
    case CHRONOGUARD_SCHEDULE_DAILY:
      return TRUE;

    case CHRONOGUARD_SCHEDULE_WEEKLY:
      wd = g_date_get_weekday (day); /* 1=Monday .. 7=Sunday */
      /* Map GDate's weekday to our bit layout (bit 0 = Sunday). */
      bit = (wd == G_DATE_SUNDAY) ? CHRONOGUARD_WEEKDAY_SUNDAY
                                  : (guint8) (1u << wd);
      return (weekdays & bit) != 0;

    case CHRONOGUARD_SCHEDULE_MONTHLY:
      d = (guint) (start_date % 100);
      return (guint) g_date_get_day (day) == d;

    case CHRONOGUARD_SCHEDULE_YEARLY:
      d = (guint) (start_date % 100);
      m = (guint) ((start_date / 100) % 100);
      return (guint) g_date_get_day (day) == d &&
             (guint) g_date_get_month (day) == m;

    default:
      return FALSE;
    }
}

/* Convert a YYYYMMDD integer to a GDate. Returns FALSE for invalid dates. */
static gboolean
schedule_parse_date (gint date, GDate *out)
{
  gint y, m, d;

  if (date <= 0)
    return FALSE;

  y = date / 10000;
  m = (date / 100) % 100;
  d = date % 100;

  if (y < 1 || m < 1 || m > 12 || d < 1 || d > 31)
    return FALSE;
  if (!g_date_valid_dmy (d, m, y))
    return FALSE;

  g_date_set_dmy (out, d, m, y);
  return TRUE;
}

/* Seconds from `now_unix` until the next occurrence of a calendar schedule.
 * Returns -1 when there is no future occurrence (expired one-shot, or a
 * repeating rule whose end_date has passed). `time_of_day` is minutes since
 * midnight (hour*60+minute). This is a pure function of its arguments so it
 * can be unit-tested without an alarm object. */
gint
chronoguard_schedule_seconds_until_next (ChronoGuardScheduleKind kind,
                                         guint8                  weekdays,
                                         gint                    start_date,
                                         gint                    end_date,
                                         gint                    time_of_day,
                                         gint64                  now_unix,
                                         gboolean                utc)
{
  GDateTime *now_dt;
  GDate      now_date, day, end_gdate, start_gdate;
  gint       cur_h, cur_m, cur_s;
  gint       target_secs;
  gint       i;

  /* Reject a meaningless time of day. */
  if (time_of_day < 0 || time_of_day >= 24 * 60)
    return -1;

  /* Callers that want a deterministic result (tests) pass a fixed instant in
   * now_unix; otherwise the real clock is used. */
  if (now_unix > 0)
    now_dt = g_date_time_new_from_unix_local (now_unix);
  else
    now_dt = utc ? g_date_time_new_now_utc () : g_date_time_new_now_local ();
  if (G_UNLIKELY (now_dt == NULL))
    return -1;

  cur_h = g_date_time_get_hour (now_dt);
  cur_m = g_date_time_get_minute (now_dt);
  cur_s = g_date_time_get_second (now_dt);
  g_date_set_dmy (&now_date,
                  g_date_time_get_day_of_month (now_dt),
                  g_date_time_get_month (now_dt),
                  g_date_time_get_year (now_dt));
  target_secs = time_of_day * 60;

  /* One-shot: fire at start_date/time; a past target has no next occurrence. */
  if (kind == CHRONOGUARD_SCHEDULE_ONCE)
    {
      GDateTime *target;
      gint64     diff;
      gint       y, m, d;

      if (!schedule_parse_date (start_date, &start_gdate))
        {
          g_date_time_unref (now_dt);
          return -1;
        }
      y = g_date_get_year (&start_gdate);
      m = g_date_get_month (&start_gdate);
      d = g_date_get_day (&start_gdate);
      target = utc ? g_date_time_new_utc (y, m, d, time_of_day / 60,
                                          time_of_day % 60, 0)
                   : g_date_time_new_local (y, m, d, time_of_day / 60,
                                            time_of_day % 60, 0);
      if (target == NULL)
        {
          g_date_time_unref (now_dt);
          return -1;
        }
      diff = g_date_time_difference (target, now_dt) / G_TIME_SPAN_SECOND;
      g_date_time_unref (target);
      g_date_time_unref (now_dt);
      return diff > 0 ? (gint) diff : -1;
    }

  /* Repeating: scan forward day by day from today (or start_date if later),
   * up to one year ahead, stopping at end_date. A day matches when its rule
   * applies AND its target time is still in the future. */
  g_date_clear (&end_gdate, 1);
  if (end_date > 0 && schedule_parse_date (end_date, &end_gdate))
    {
      if (g_date_compare (&now_date, &end_gdate) > 0)
        {
          g_date_time_unref (now_dt);
          return -1;
        }
    }
  else
    g_date_clear (&end_gdate, 1);

  day = now_date;
  if (start_date > 0 && schedule_parse_date (start_date, &start_gdate))
    {
      if (g_date_compare (&day, &start_gdate) < 0)
        day = start_gdate;
    }

  for (i = 0; i < 366; i++)
    {
      GDateTime *target;
      gint64     diff;

      if (g_date_valid (&end_gdate) && g_date_compare (&day, &end_gdate) > 0)
        break;

      if (schedule_day_matches (kind, weekdays, &day, start_date))
        {
          target = utc ? g_date_time_new_utc (g_date_get_year (&day),
                                              g_date_get_month (&day),
                                              g_date_get_day (&day),
                                              time_of_day / 60,
                                              time_of_day % 60, 0)
                       : g_date_time_new_local (g_date_get_year (&day),
                                                g_date_get_month (&day),
                                                g_date_get_day (&day),
                                                time_of_day / 60,
                                                time_of_day % 60, 0);
          if (target != NULL)
            {
              diff = g_date_time_difference (target, now_dt) / G_TIME_SPAN_SECOND;
              g_date_time_unref (target);
              /* A future target on the matching day is the next occurrence.
               * target_secs <= now => diff <= 0 => keep scanning tomorrow. */
              if (diff > 0)
                {
                  g_date_time_unref (now_dt);
                  return (gint) diff;
                }
            }
        }

      if (!g_date_valid (&day))
        break;
      g_date_add_days (&day, 1);
    }

  (void) cur_h; (void) cur_m; (void) cur_s; (void) target_secs;
  g_date_time_unref (now_dt);
  return -1;
}

void
chronoguard_alarm_engine_start_alarm (ChronoGuardAlarmEngine *engine, ChronoGuardAlarm *alarm)
{
  chronoguard_alarm_engine_start_alarm_full (engine, alarm, TRUE);
}

static gint
alarm_time_of_day_seconds (ChronoGuardAlarm *alarm, gboolean allow_now)
{
  GDateTime *now;
  gint       cur_h, cur_m, cur_s, cur_minute, period;

  now = alarm->is_utc ? g_date_time_new_now_utc () : g_date_time_new_now_local ();
  cur_h = g_date_time_get_hour (now);
  cur_m = g_date_time_get_minute (now);
  cur_s = g_date_time_get_second (now);
  g_date_time_unref (now);

  cur_minute = cur_h * 60 + cur_m;
  period = alarm->time * 60 - (cur_minute * 60 + cur_s);

  /* Whether the target belongs to tomorrow is decided by comparing whole
   * minutes, not the raw second difference. A target inside the current minute
   * differs by only the seconds already elapsed, so a raw "period <= 0" test
   * pushed a 17:18 reminder set at 17:18:21 a full day ahead -- the reminder
   * then sat at "23:59:39" instead of firing, which is exactly what it looked
   * like on the panel. */
  if (cur_minute > alarm->time)
    period += 24 * 60 * 60;
  else if (cur_minute == alarm->time && !allow_now)
    /* We are re-arming right after this minute fired; aiming at the same
     * minute again would fire once per second forever. */
    period += 24 * 60 * 60;

  return period;
}

/* Arm a reminder. allow_now is FALSE for the automatic re-arm that follows a
 * firing: a time-of-day reminder whose target is the current minute must then
 * point at tomorrow, or it would fire again on the very next tick. */
void
chronoguard_alarm_engine_start_alarm_full (ChronoGuardAlarmEngine *engine,
                                           ChronoGuardAlarm       *alarm,
                                           gboolean                allow_now)
{
  gint timeout_period = 0;

  g_return_if_fail (engine != NULL && alarm != NULL);

  if (alarm->timer_on && alarm->timer != NULL)
    g_timer_destroy (alarm->timer);

  switch (alarm->mode)
    {
      case CHRONOGUARD_ALARM_COUNTDOWN:
        timeout_period = alarm->time;
        break;

      case CHRONOGUARD_ALARM_TIME_OF_DAY:
        timeout_period = alarm_time_of_day_seconds (alarm, allow_now);
        break;

      case CHRONOGUARD_ALARM_INTERVAL:
        timeout_period = interval_seconds_until_next (alarm);
        break;

      case CHRONOGUARD_ALARM_SCHEDULE:
        timeout_period = chronoguard_schedule_seconds_until_next (
            alarm->schedule_kind, alarm->weekdays,
            alarm->start_date, alarm->end_date, alarm->time,
            0, alarm->is_utc);
        /* -1 means the rule has no future occurrence at all: the start date is
         * missing or in the past, no weekday is ticked for a Weekly rule, or
         * the end date has already gone by. Clamping that to 1 second (what the
         * generic guard below does) made such a reminder fire on the next tick
         * and, because a schedule re-arms itself, keep firing every second.
         * Staying disarmed is the honest outcome: the row shows "never" and the
         * user can fix the rule. */
        if (timeout_period < 0)
          {
            alarm->timeout_period_in_sec = 0;
            alarm->timer_on = FALSE;
            alarm->is_paused = FALSE;
            alarm->fired = FALSE;
            alarm->stopped_explicitly = FALSE;
            return;
          }
        break;
    }

  /* A countdown configured as 0 would otherwise never fire. */
  if (timeout_period <= 0)
    timeout_period = 1;

  alarm->timeout_period_in_sec = timeout_period;
  alarm->timer = g_timer_new ();
  g_timer_start (alarm->timer);
  alarm->timer_on = TRUE;
  alarm->is_paused = FALSE;
  alarm->fired = FALSE;
  /* Starting it again cancels an earlier explicit Stop. */
  alarm->stopped_explicitly = FALSE;

  if (engine->update_timeout_id == 0)
    engine->update_timeout_id = g_timeout_add (ALARM_UPDATE_INTERVAL,
                                               alarm_update_function, engine);
}

void
chronoguard_alarm_engine_stop_alarm (ChronoGuardAlarmEngine *engine, ChronoGuardAlarm *alarm)
{
  g_return_if_fail (engine != NULL && alarm != NULL);

  alarm->timer_on = FALSE;
  alarm->is_paused = FALSE;
  /* Remember that this stop was a decision, not a side effect: the engine uses
   * it to keep a "start when the panel loads" reminder stopped after a reboot.
   * start_alarm() clears it again, so an internal stop-then-start sequence
   * (restart_alarm) leaves no trace. */
  alarm->stopped_explicitly = TRUE;
  if (alarm->timer != NULL)
    {
      g_timer_destroy (alarm->timer);
      alarm->timer = NULL;
    }
  if (alarm->repeat_timeout_id != 0)
    {
      g_source_remove (alarm->repeat_timeout_id);
      alarm->repeat_timeout_id = 0;
    }
}

void
chronoguard_alarm_engine_restart_alarm (ChronoGuardAlarmEngine *engine, ChronoGuardAlarm *alarm)
{
  chronoguard_alarm_engine_stop_alarm (engine, alarm);
  chronoguard_alarm_engine_start_alarm (engine, alarm);
}

void
chronoguard_alarm_engine_toggle_pause (ChronoGuardAlarmEngine *engine, ChronoGuardAlarm *alarm)
{
  g_return_if_fail (engine != NULL && alarm != NULL);
  if (!alarm->timer_on || alarm->timer == NULL)
    return;

  if (alarm->is_paused)
    {
      g_timer_start (alarm->timer);
      alarm->is_paused = FALSE;
    }
  else
    {
      g_timer_stop (alarm->timer);
      alarm->is_paused = TRUE;
    }
}

void
chronoguard_alarm_engine_start_auto (ChronoGuardAlarmEngine *engine)
{
  GList *li;
  g_return_if_fail (engine != NULL);

  for (li = engine->alarms; li != NULL; li = li->next)
    {
      ChronoGuardAlarm *alarm = li->data;

      /* A reminder that was running when the session ended is resumed even if
       * "start automatically" is off, because that flag describes loading
       * behaviour and the user already expressed the intent by starting it.
       * auto_start still applies to reminders that were never started, but it
       * must not resurrect one the user explicitly stopped. */
      if (alarm->resume_on_load)
        {
          chronoguard_alarm_engine_start_alarm (engine, alarm);

          /* A countdown continues from where it stopped instead of restarting
           * from the top. get_remaining() is timeout_period minus the time the
           * GTimer has run, and that timer was just started, so overwriting the
           * period right here is equivalent to "re-arm with N seconds left". */
          if (alarm->mode == CHRONOGUARD_ALARM_COUNTDOWN && alarm->resume_remaining > 0)
            alarm->timeout_period_in_sec = alarm->resume_remaining;

          continue;
        }

      if (alarm->auto_start && !alarm->stopped_explicitly)
        chronoguard_alarm_engine_start_alarm (engine, alarm);
    }
}

ChronoGuardAlarm *
chronoguard_alarm_engine_get_next_active (ChronoGuardAlarmEngine *engine)
{
  GList *li;
  ChronoGuardAlarm *best = NULL;
  gint best_remaining = G_MAXINT;

  g_return_val_if_fail (engine != NULL, NULL);

  for (li = engine->alarms; li != NULL; li = li->next)
    {
      ChronoGuardAlarm *alarm = li->data;
      gint remaining;

      if (!alarm->timer_on)
        continue;
      remaining = chronoguard_alarm_get_remaining (alarm);
      if (remaining >= 0 && remaining < best_remaining)
        {
          best_remaining = remaining;
          best = alarm;
        }
    }

  return best;
}

static gboolean
alarm_update_function (gpointer data)
{
  ChronoGuardAlarmEngine *engine = data;
  GList *li, *next;
  gboolean call_again = FALSE;

  li = engine->alarms;
  while (li != NULL)
    {
      ChronoGuardAlarm *alarm = li->data;
      next = li->next;

      if (alarm->timer_on)
        {
          if (chronoguard_alarm_get_remaining (alarm) > 0)
            {
              call_again = TRUE;
            }
          else
            {
              /* Timer expired */
              if (alarm->timer != NULL)
                {
                  g_timer_destroy (alarm->timer);
                  alarm->timer = NULL;
                }
              alarm->timer_on = FALSE;
              alarm->fired = TRUE;

              /* A calendar schedule counts its firings so count limits and
               * "once" rules can decide whether to re-arm below. */
              if (alarm->mode == CHRONOGUARD_ALARM_SCHEDULE)
                alarm->fired_count++;

              /* Resolve command: per-alarm first, then global */
              {
                const gchar *command = NULL;
                if (alarm->command && *alarm->command)
                  command = alarm->command;
                else if (engine->use_global_command && engine->global_command && *engine->global_command)
                  command = engine->global_command;

                if (command != NULL && *command != '\0')
                  {
                    g_spawn_command_line_async (command, NULL);
                    if (engine->repeat_command)
                      {
                        alarm->is_repeating = TRUE;
                        alarm->rem_repetitions = engine->repetitions;
                        if (alarm->repeat_timeout_id != 0)
                          g_source_remove (alarm->repeat_timeout_id);
                        alarm->repeat_timeout_id = g_timeout_add (engine->repeat_interval * 1000,
                                                                  alarm_repeat_command, alarm);
                      }
                  }

                /* The notification is not an alternative to running the
                 * command: it tells the user that the reminder fired and, for a
                 * time-of-day one, which occurrence it was. It used to be an
                 * "else if" of the command branch, so setting a command silently
                 * suppressed the window -- the reminder appeared to do nothing
                 * but start an application. nowin-if-command is the switch for
                 * people who really want no window when a command is set. */
                if (command == NULL || *command == '\0' || !engine->nowin_if_command)
                  alarm_fire_notification (engine, alarm);
              }

              /* Chain to the next alarm if configured */
              if (alarm->next_alarm != NULL)
                {
                  chronoguard_alarm_engine_start_alarm (engine, alarm->next_alarm);
                  /* The newly started alarm needs the shared tick to keep
                   * running; start_alarm() cannot install it here because
                   * engine->update_timeout_id is still our own (nonzero) id.
                   * Without this the chain starts but never counts down. */
                  call_again = TRUE;
                }
              else if (alarm->mode == CHRONOGUARD_ALARM_SCHEDULE)
                {
                  /* A calendar schedule re-arms itself while its limits allow:
                   * ONCE never does, a count limit stops after N firings, and
                   * an end_date stops after that day. Otherwise (permanent
                   * schedule) it computes the next matching day. */
                  gboolean schedule_done = FALSE;

                  if (alarm->schedule_kind == CHRONOGUARD_SCHEDULE_ONCE)
                    schedule_done = TRUE;
                  if (alarm->end_count > 0 && alarm->fired_count >= alarm->end_count)
                    schedule_done = TRUE;
                  if (alarm->end_date > 0)
                    {
                      GDate today, limit;
                      g_date_clear (&today, 1);
                      g_date_clear (&limit, 1);
                      g_date_set_time_t (&today, time (NULL));
                      if (schedule_parse_date (alarm->end_date, &limit) &&
                          g_date_compare (&today, &limit) > 0)
                        schedule_done = TRUE;
                    }

                  if (!schedule_done)
                    {
                      chronoguard_alarm_engine_start_alarm_full (engine, alarm, FALSE);
                      call_again = TRUE;
                    }
                }
              else if (alarm->repeat)
                {
                  /* A repeating reminder re-arms itself right away: a
                   * time-of-day one now points at tomorrow's occurrence, a
                   * repeating countdown starts over from its configured
                   * duration. allow_now is FALSE because the current minute has
                   * just fired. A one-shot (repeat == FALSE) simply stays
                   * stopped. */
                  chronoguard_alarm_engine_start_alarm_full (engine, alarm, FALSE);
                  call_again = TRUE;
                }
            }
        }

      li = next;
    }

  if (!call_again)
    {
      engine->update_timeout_id = 0;
      return FALSE;
    }
  return TRUE;
}

/* ---- Persistence ---- */

void
chronoguard_alarm_engine_save (ChronoGuardAlarmEngine *engine, gpointer rc_ptr)
{
  XfceRc *rc = rc_ptr;
  GList *li;
  gchar groupname[64];
  gint row = 0;

  g_return_if_fail (engine != NULL && rc != NULL);

  /* The groups are rewritten in place rather than deleted and recreated:
   * XfceRc appends a recreated group at the end of its internal list, so a
   * delete-all-then-write pass shuffled the file on every single save and made
   * it look like the reminders had changed order. Any group beyond the current
   * count is removed below. */

  for (li = engine->alarms; li != NULL; li = li->next, row++)
    {
      ChronoGuardAlarm *alarm = li->data;
      g_snprintf (groupname, sizeof (groupname), "chronoguard-alarm-%d", row);
      xfce_rc_set_group (rc, groupname);
      xfce_rc_write_entry (rc, "name", alarm->name ? alarm->name : "");
      xfce_rc_write_entry (rc, "command", alarm->command ? alarm->command : "");
      xfce_rc_write_entry (rc, "info", alarm->info ? alarm->info : "");
      xfce_rc_write_entry (rc, "message", alarm->message ? alarm->message : "");
      xfce_rc_write_int_entry (rc, "time", alarm->time);
      xfce_rc_write_int_entry (rc, "mode", (gint) alarm->mode);
      xfce_rc_write_int_entry (rc, "interval-unit", (gint) alarm->interval_unit);
      /* Calendar schedule fields. Written for every reminder so that editing
       * an alarm into schedule mode has a complete record; harmless otherwise. */
      xfce_rc_write_int_entry (rc, "schedule-kind", (gint) alarm->schedule_kind);
      xfce_rc_write_int_entry (rc, "weekdays", (gint) alarm->weekdays);
      xfce_rc_write_int_entry (rc, "start-date", alarm->start_date);
      xfce_rc_write_int_entry (rc, "end-date", alarm->end_date);
      xfce_rc_write_int_entry (rc, "end-count", alarm->end_count);
      xfce_rc_write_int_entry (rc, "fired-count", alarm->fired_count);
      xfce_rc_write_bool_entry (rc, "is_countdown", alarm->mode == CHRONOGUARD_ALARM_COUNTDOWN);
      xfce_rc_write_bool_entry (rc, "is_utc", alarm->is_utc);
      xfce_rc_write_bool_entry (rc, "autostart", alarm->auto_start);
      xfce_rc_write_bool_entry (rc, "repeat", alarm->repeat);

      /* Whether the user had this reminder running. auto_start only records the
       * "start when the panel loads" preference; without this a reminder the
       * user started by hand came back Stopped after a reboot. A countdown also
       * stores how much is left so it resumes there instead of from the top;
       * clock-time and interval reminders recompute their own target, so a
       * stored number would only describe one stale moment. */
      xfce_rc_write_bool_entry (rc, "running", alarm->timer_on);
      /* "stopped" is only meaningful while running is false: it distinguishes
       * "never started, so honour autostart" from "the user stopped it". */
      if (!alarm->timer_on && alarm->stopped_explicitly)
        xfce_rc_write_bool_entry (rc, "stopped", TRUE);
      else
        xfce_rc_delete_entry (rc, "stopped", FALSE);
      if (alarm->timer_on && alarm->mode == CHRONOGUARD_ALARM_COUNTDOWN)
        {
          gint left = chronoguard_alarm_get_remaining (alarm);
          xfce_rc_write_int_entry (rc, "remaining", left > 0 ? left : 0);
        }
      else
        {
          xfce_rc_delete_entry (rc, "remaining", FALSE);
        }

      if (alarm->next_alarm != NULL)
        xfce_rc_write_int_entry (rc, "next", alarm->next_alarm->index);
      else
        xfce_rc_delete_entry (rc, "next", FALSE);
    }

  /* Drop groups left over from a longer list (a reminder was removed). They are
   * collected first because deleting while holding the array would leave the
   * pointers dangling. */
  {
    gchar **groups = xfce_rc_get_groups (rc);
    gint n;
    for (n = 0; groups[n] != NULL; n++)
      {
        gint index;
        if (sscanf (groups[n], "chronoguard-alarm-%d", &index) == 1 && index >= row)
          xfce_rc_delete_group (rc, groups[n], TRUE);
      }
    g_strfreev (groups);
  }

  xfce_rc_set_group (rc, "chronoguard-alarm-options");
  xfce_rc_write_bool_entry (rc, "nowin-if-command", engine->nowin_if_command);
  xfce_rc_write_bool_entry (rc, "use-global-command", engine->use_global_command);
  xfce_rc_write_entry (rc, "global-command", engine->global_command ? engine->global_command : "");
  xfce_rc_write_bool_entry (rc, "repeat-command", engine->repeat_command);
  xfce_rc_write_int_entry (rc, "repetitions", engine->repetitions);
  xfce_rc_write_int_entry (rc, "repeat-interval", engine->repeat_interval);

  /* Leave the handle on the top level. The caller writes the plugin's own keys
   * after this call, and XfceRc would otherwise put them inside this group. */
  xfce_rc_set_group (rc, NULL);
}

void
chronoguard_alarm_engine_load (ChronoGuardAlarmEngine *engine, gpointer rc_ptr)
{
  XfceRc *rc = rc_ptr;
  GList *alarms = NULL;
  GList *li;
  gint i;

  g_return_if_fail (engine != NULL && rc != NULL);

  chronoguard_alarm_engine_clear (engine);

  /* First pass: create alarms */
  for (i = 0; i < 1000; i++)
    {
      gchar groupname[64];
      g_snprintf (groupname, sizeof (groupname), "chronoguard-alarm-%d", i);
      if (!xfce_rc_has_group (rc, groupname))
        break;

      xfce_rc_set_group (rc, groupname);
      {
        ChronoGuardAlarm *alarm = chronoguard_alarm_new (
            xfce_rc_read_entry (rc, "name", _("Reminder")));
        chronoguard_alarm_set_command (
            alarm, xfce_rc_read_entry (rc, "command", ""));
        chronoguard_alarm_set_info (
            alarm, xfce_rc_read_entry (rc, "info", ""));
        chronoguard_alarm_set_message (
            alarm, xfce_rc_read_entry (rc, "message", ""));
        chronoguard_alarm_set_time (
            alarm, xfce_rc_read_int_entry (rc, "time", 0));

        /* "mode" did not exist in older files; they only stored the boolean
         * "is_countdown", so that value decides the mode in that case. */
        {
          ChronoGuardAlarmMode mode;

          if (xfce_rc_has_entry (rc, "mode"))
            {
              gint raw = xfce_rc_read_int_entry (rc, "mode", 0);
              if (raw < CHRONOGUARD_ALARM_COUNTDOWN || raw > CHRONOGUARD_ALARM_SCHEDULE)
                raw = CHRONOGUARD_ALARM_COUNTDOWN;
              mode = (ChronoGuardAlarmMode) raw;
            }
          else
            {
              mode = xfce_rc_read_bool_entry (rc, "is_countdown", TRUE)
                       ? CHRONOGUARD_ALARM_COUNTDOWN
                       : CHRONOGUARD_ALARM_TIME_OF_DAY;
            }

          chronoguard_alarm_set_mode (alarm, mode);
        }

        {
          gint raw = xfce_rc_read_int_entry (rc, "interval-unit", CHRONOGUARD_UNIT_MINUTES);
          if (raw < CHRONOGUARD_UNIT_MINUTES || raw > CHRONOGUARD_UNIT_YEARS)
            raw = CHRONOGUARD_UNIT_MINUTES;
          chronoguard_alarm_set_interval_unit (alarm, (ChronoGuardAlarmUnit) raw);
        }

        /* Calendar schedule fields. Older files have none; the defaults set in
         * chronoguard_alarm_new() then apply (once, no weekdays, no limits). */
        {
          gint kind = xfce_rc_read_int_entry (rc, "schedule-kind",
                                              CHRONOGUARD_SCHEDULE_ONCE);
          if (kind < CHRONOGUARD_SCHEDULE_ONCE || kind > CHRONOGUARD_SCHEDULE_YEARLY)
            kind = CHRONOGUARD_SCHEDULE_ONCE;
          chronoguard_alarm_set_schedule_kind (alarm, (ChronoGuardScheduleKind) kind);
        }
        chronoguard_alarm_set_weekdays (
            alarm, (guint8) xfce_rc_read_int_entry (rc, "weekdays", 0));
        chronoguard_alarm_set_start_date (
            alarm, xfce_rc_read_int_entry (rc, "start-date", 0));
        chronoguard_alarm_set_end_date (
            alarm, xfce_rc_read_int_entry (rc, "end-date", 0));
        chronoguard_alarm_set_end_count (
            alarm, xfce_rc_read_int_entry (rc, "end-count", 0));
        chronoguard_alarm_set_fired_count (
            alarm, xfce_rc_read_int_entry (rc, "fired-count", 0));
        chronoguard_alarm_set_is_utc (
            alarm, xfce_rc_read_bool_entry (rc, "is_utc", FALSE));
        chronoguard_alarm_set_auto_start (
            alarm, xfce_rc_read_bool_entry (rc, "autostart", FALSE));

        /* "repeat" is absent in files written before the flag existed. Fall
         * back to the old implicit behaviour: a time-of-day reminder recurred
         * daily, a countdown did not recur at all. */
        {
          gboolean is_countdown = xfce_rc_read_bool_entry (rc, "is_countdown", TRUE);
          chronoguard_alarm_set_repeat (
              alarm, xfce_rc_read_bool_entry (rc, "repeat", !is_countdown));
        }

        /* Restore whether this reminder was running when the session ended.
         * auto_start alone is not enough: it is a preference about loading, and
         * a reminder the user started by hand is just as much "on". */
        alarm->resume_on_load = xfce_rc_read_bool_entry (rc, "running", FALSE);
        alarm->resume_remaining = xfce_rc_read_int_entry (rc, "remaining", 0);
        /* An explicitly stopped reminder stays stopped even when autostart is
         * on; "running" wins over that flag so an old file without "stopped"
         * behaves as before. The Stop is the user's most recent instruction, so
         * it outranks the autostart preference set earlier; pressing Start
         * clears the flag again. */
        alarm->stopped_explicitly = !alarm->resume_on_load &&
                                    xfce_rc_read_bool_entry (rc, "stopped", FALSE);

        alarms = g_list_append (alarms, alarm);
      }
    }

  /* Assign to engine so indices are correct before resolving 'next' */
  for (li = alarms; li != NULL; li = li->next)
    chronoguard_alarm_engine_add (engine, li->data);
  g_list_free (alarms);

  /* Second pass: resolve next-alarm links by index */
  for (i = 0; i < 1000; i++)
    {
      gchar groupname[64];
      g_snprintf (groupname, sizeof (groupname), "chronoguard-alarm-%d", i);
      if (!xfce_rc_has_group (rc, groupname))
        break;
      xfce_rc_set_group (rc, groupname);
      if (xfce_rc_has_entry (rc, "next"))
        {
          ChronoGuardAlarm *alarm = g_list_nth_data (engine->alarms, i);
          gint next_index = xfce_rc_read_int_entry (rc, "next", -1);
          if (alarm != NULL)
            chronoguard_alarm_set_next_alarm (
                alarm, g_list_nth_data (engine->alarms, next_index));
        }
    }

  if (xfce_rc_has_group (rc, "chronoguard-alarm-options"))
    {
      xfce_rc_set_group (rc, "chronoguard-alarm-options");
      engine->nowin_if_command = xfce_rc_read_bool_entry (rc, "nowin-if-command", FALSE);
      engine->use_global_command = xfce_rc_read_bool_entry (rc, "use-global-command", FALSE);
      g_free (engine->global_command);
      engine->global_command = g_strdup (xfce_rc_read_entry (rc, "global-command", ""));
      engine->repeat_command = xfce_rc_read_bool_entry (rc, "repeat-command", FALSE);
      engine->repetitions = xfce_rc_read_int_entry (rc, "repetitions", 1);
      engine->repeat_interval = xfce_rc_read_int_entry (rc, "repeat-interval", 10);
    }
}
