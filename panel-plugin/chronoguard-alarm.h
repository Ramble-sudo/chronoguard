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

#ifndef __CHRONOGUARD_ALARM_H__
#define __CHRONOGUARD_ALARM_H__

#include <glib.h>

G_BEGIN_DECLS

typedef struct _ChronoGuardAlarm        ChronoGuardAlarm;
typedef struct _ChronoGuardAlarmEngine  ChronoGuardAlarmEngine;

/* ---- Alarm ---- */

ChronoGuardAlarm *chronoguard_alarm_new            (const gchar *name);
void              chronoguard_alarm_free           (ChronoGuardAlarm *alarm);

const gchar      *chronoguard_alarm_get_name       (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_name       (ChronoGuardAlarm *alarm, const gchar *name);

const gchar      *chronoguard_alarm_get_command    (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_command    (ChronoGuardAlarm *alarm, const gchar *command);

const gchar      *chronoguard_alarm_get_info       (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_info       (ChronoGuardAlarm *alarm, const gchar *info);

/* Notification text shown when the reminder fires (empty = default text). */
const gchar      *chronoguard_alarm_get_message    (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_message    (ChronoGuardAlarm *alarm, const gchar *message);

/* How the reminder decides when it fires. */
typedef enum
{
  /* Fire once after a fixed duration (seconds). */
  CHRONOGUARD_ALARM_COUNTDOWN = 0,
  /* Fire at a wall-clock time of day, stored as minutes since midnight. */
  CHRONOGUARD_ALARM_TIME_OF_DAY,
  /* Fire every N minutes/hours/days/weeks/months/years. The amount lives in
   * `time` and the unit in `interval_unit`. */
  CHRONOGUARD_ALARM_INTERVAL,
  /* Fire on a calendar schedule: once at an absolute date/time, or repeating
   * daily / on chosen weekdays / monthly / yearly, with an optional start
   * date, end date and firing-count limit. See ChronoGuardScheduleKind. */
  CHRONOGUARD_ALARM_SCHEDULE
} ChronoGuardAlarmMode;

/* Calendar rule used by CHRONOGUARD_ALARM_SCHEDULE. */
typedef enum
{
  CHRONOGUARD_SCHEDULE_ONCE = 0,    /* one absolute date + time */
  CHRONOGUARD_SCHEDULE_DAILY,       /* every day at the given time */
  CHRONOGUARD_SCHEDULE_WEEKLY,      /* on selected weekdays at the given time */
  CHRONOGUARD_SCHEDULE_MONTHLY,     /* on a given day of each month */
  CHRONOGUARD_SCHEDULE_YEARLY       /* on a given month+day each year */
} ChronoGuardScheduleKind;

/* Bit positions for the weekday mask (matches GDateTime: 0=Sunday). */
#define CHRONOGUARD_WEEKDAY_SUNDAY    (1u << 0)
#define CHRONOGUARD_WEEKDAY_MONDAY    (1u << 1)
#define CHRONOGUARD_WEEKDAY_TUESDAY   (1u << 2)
#define CHRONOGUARD_WEEKDAY_WEDNESDAY (1u << 3)
#define CHRONOGUARD_WEEKDAY_THURSDAY  (1u << 4)
#define CHRONOGUARD_WEEKDAY_FRIDAY    (1u << 5)
#define CHRONOGUARD_WEEKDAY_SATURDAY  (1u << 6)

/* Convenience: Monday to Friday. */
#define CHRONOGUARD_WEEKDAYS_WORKDAYS (CHRONOGUARD_WEEKDAY_MONDAY | \
                                       CHRONOGUARD_WEEKDAY_TUESDAY | \
                                       CHRONOGUARD_WEEKDAY_WEDNESDAY | \
                                       CHRONOGUARD_WEEKDAY_THURSDAY | \
                                       CHRONOGUARD_WEEKDAY_FRIDAY)

/* Unit of an interval reminder. Month and year are calendar units: they are
 * walked with GDateTime instead of being converted to a fixed number of
 * seconds, so "every 1 month" stays on the same day of the month instead of
 * drifting by 28-31 days. */
typedef enum
{
  CHRONOGUARD_UNIT_MINUTES = 0,
  CHRONOGUARD_UNIT_HOURS,
  CHRONOGUARD_UNIT_DAYS,
  CHRONOGUARD_UNIT_WEEKS,
  CHRONOGUARD_UNIT_MONTHS,
  CHRONOGUARD_UNIT_YEARS
} ChronoGuardAlarmUnit;

/* `time` is a countdown in seconds, a wall-clock time in minutes
 * (hour*60+minute), or an interval amount, depending on the mode. */
gint              chronoguard_alarm_get_time       (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_time       (ChronoGuardAlarm *alarm, gint time);

ChronoGuardAlarmMode chronoguard_alarm_get_mode   (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_mode       (ChronoGuardAlarm *alarm, ChronoGuardAlarmMode mode);

/* Kept for the many call sites that only distinguish "duration" from
 * "clock time"; an interval reminder is not a countdown. */
gboolean          chronoguard_alarm_get_is_countdown (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_is_countdown (ChronoGuardAlarm *alarm, gboolean value);

ChronoGuardAlarmUnit chronoguard_alarm_get_interval_unit (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_interval_unit (ChronoGuardAlarm *alarm,
                                                       ChronoGuardAlarmUnit unit);

gboolean          chronoguard_alarm_get_is_utc     (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_is_utc     (ChronoGuardAlarm *alarm, gboolean value);

gboolean          chronoguard_alarm_get_auto_start (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_auto_start (ChronoGuardAlarm *alarm, gboolean value);

/* Re-arm automatically after firing: a repeating reminder. When FALSE the
 * reminder is a one-shot and stays stopped once it has fired. A time-of-day
 * reminder defaults to TRUE (fires again the next day at the same time), a
 * countdown defaults to FALSE. */
gboolean          chronoguard_alarm_get_repeat     (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_repeat     (ChronoGuardAlarm *alarm, gboolean value);

ChronoGuardAlarm *chronoguard_alarm_get_next_alarm (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_next_alarm (ChronoGuardAlarm *alarm,
                                                    ChronoGuardAlarm *next);

gboolean          chronoguard_alarm_get_timer_on   (ChronoGuardAlarm *alarm);
gboolean          chronoguard_alarm_get_is_paused  (ChronoGuardAlarm *alarm);
gint              chronoguard_alarm_get_remaining  (ChronoGuardAlarm *alarm);

/* ---- Calendar schedule (CHRONOGUARD_ALARM_SCHEDULE) ---- */

ChronoGuardScheduleKind chronoguard_alarm_get_schedule_kind (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_schedule_kind (ChronoGuardAlarm *alarm,
                                                       ChronoGuardScheduleKind kind);
guint8            chronoguard_alarm_get_weekdays     (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_weekdays     (ChronoGuardAlarm *alarm, guint8 mask);
/* Dates are YYYYMMDD integers; 0 means "not set" (start = today, end = never). */
gint              chronoguard_alarm_get_start_date  (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_start_date  (ChronoGuardAlarm *alarm, gint date);
gint              chronoguard_alarm_get_end_date    (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_end_date    (ChronoGuardAlarm *alarm, gint date);
gint              chronoguard_alarm_get_end_count   (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_end_count   (ChronoGuardAlarm *alarm, gint count);
gint              chronoguard_alarm_get_fired_count (ChronoGuardAlarm *alarm);
void              chronoguard_alarm_set_fired_count (ChronoGuardAlarm *alarm, gint count);

/* Pure scheduling kernel: seconds from now_unix to the next occurrence.
 * now_unix <= 0 means "use the real clock"; -1 return means no occurrence. */
gint              chronoguard_schedule_seconds_until_next (
                                         ChronoGuardScheduleKind kind,
                                         guint8                  weekdays,
                                         gint                    start_date,
                                         gint                    end_date,
                                         gint                    time_of_day,
                                         gint64                  now_unix,
                                         gboolean                utc);

/* TRUE when the reminder has already fired and is not armed again (a finished
 * one-shot). Runtime state, cleared whenever the reminder is started. */
gboolean          chronoguard_alarm_get_fired      (ChronoGuardAlarm *alarm);

/* For UI: a stable index used by the "next alarm" combo box. */
gint              chronoguard_alarm_get_index      (ChronoGuardAlarm *alarm);

/* ---- Engine ---- */

ChronoGuardAlarmEngine *chronoguard_alarm_engine_new       (void);
void                    chronoguard_alarm_engine_free      (ChronoGuardAlarmEngine *engine);

GList                  *chronoguard_alarm_engine_get_alarms (ChronoGuardAlarmEngine *engine);
void                    chronoguard_alarm_engine_add       (ChronoGuardAlarmEngine *engine,
                                                            ChronoGuardAlarm *alarm);
void                    chronoguard_alarm_engine_remove    (ChronoGuardAlarmEngine *engine,
                                                            ChronoGuardAlarm *alarm);
void                    chronoguard_alarm_engine_move_up   (ChronoGuardAlarmEngine *engine,
                                                            ChronoGuardAlarm *alarm);
void                    chronoguard_alarm_engine_move_down (ChronoGuardAlarmEngine *engine,
                                                            ChronoGuardAlarm *alarm);
void                    chronoguard_alarm_engine_clear     (ChronoGuardAlarmEngine *engine);

/* Start/stop/pause a single alarm */
void                    chronoguard_alarm_engine_start_alarm  (ChronoGuardAlarmEngine *engine,
                                                               ChronoGuardAlarm *alarm);
/* Same as start_alarm(), but the caller decides whether a time-of-day target
 * inside the current minute may fire immediately. The automatic re-arm after a
 * firing passes FALSE, so it waits for tomorrow instead of firing again on the
 * next tick. */
void                    chronoguard_alarm_engine_start_alarm_full
                                                              (ChronoGuardAlarmEngine *engine,
                                                               ChronoGuardAlarm *alarm,
                                                               gboolean          allow_now);
void                    chronoguard_alarm_engine_stop_alarm   (ChronoGuardAlarmEngine *engine,
                                                               ChronoGuardAlarm *alarm);
void                    chronoguard_alarm_engine_restart_alarm(ChronoGuardAlarmEngine *engine,
                                                               ChronoGuardAlarm *alarm);
void                    chronoguard_alarm_engine_toggle_pause (ChronoGuardAlarmEngine *engine,
                                                               ChronoGuardAlarm *alarm);

/* Start all alarms flagged auto-start (call once at plugin init). */
void                    chronoguard_alarm_engine_start_auto   (ChronoGuardAlarmEngine *engine);

/* The alarm with the least remaining time among active alarms (for panel display).
 * Returns NULL when no alarm is running. */
ChronoGuardAlarm       *chronoguard_alarm_engine_get_next_active (ChronoGuardAlarmEngine *engine);

/* Global options */
gboolean                chronoguard_alarm_engine_get_nowin_if_command (ChronoGuardAlarmEngine *engine);
void                    chronoguard_alarm_engine_set_nowin_if_command (ChronoGuardAlarmEngine *engine, gboolean v);
gboolean                chronoguard_alarm_engine_get_use_global_command (ChronoGuardAlarmEngine *engine);
void                    chronoguard_alarm_engine_set_use_global_command (ChronoGuardAlarmEngine *engine, gboolean v);
const gchar            *chronoguard_alarm_engine_get_global_command (ChronoGuardAlarmEngine *engine);
void                    chronoguard_alarm_engine_set_global_command (ChronoGuardAlarmEngine *engine, const gchar *v);
gboolean                chronoguard_alarm_engine_get_repeat_command (ChronoGuardAlarmEngine *engine);
void                    chronoguard_alarm_engine_set_repeat_command (ChronoGuardAlarmEngine *engine, gboolean v);
gint                    chronoguard_alarm_engine_get_repetitions (ChronoGuardAlarmEngine *engine);
void                    chronoguard_alarm_engine_set_repetitions (ChronoGuardAlarmEngine *engine, gint v);
gint                    chronoguard_alarm_engine_get_repeat_interval (ChronoGuardAlarmEngine *engine);
void                    chronoguard_alarm_engine_set_repeat_interval (ChronoGuardAlarmEngine *engine, gint v);

/* When the engine fires, the owner can ask whether the screen is "busy"
 * (fullscreen video, meeting, screen share, slideshow, screensaver/lock).
 * In that case the engine shows a transient desktop notification instead of
 * the centre-screen dialog, so a notification never covers the presentation.
 * The callback is optional; without it the dialog is always used. */
typedef gboolean (*ChronoGuardBusyCheck) (gpointer user_data);
void                    chronoguard_alarm_engine_set_busy_check (ChronoGuardAlarmEngine *engine,
                                                                 ChronoGuardBusyCheck    cb,
                                                                 gpointer                user_data);

/* Persistence: save/load alarms + global options into the plugin rc file.
 * Uses dedicated groups 'chronoguard-alarm-N' and 'chronoguard-alarm-options'.
 * The rc object must be open for writing/reading respectively. */
void                    chronoguard_alarm_engine_save  (ChronoGuardAlarmEngine *engine, gpointer rc);
void                    chronoguard_alarm_engine_load  (ChronoGuardAlarmEngine *engine, gpointer rc);

G_END_DECLS

#endif /* !__CHRONOGUARD_ALARM_H__ */
