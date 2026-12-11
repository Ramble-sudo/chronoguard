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
  CHRONOGUARD_ALARM_INTERVAL
} ChronoGuardAlarmMode;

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

/* Persistence: save/load alarms + global options into the plugin rc file.
 * Uses dedicated groups 'chronoguard-alarm-N' and 'chronoguard-alarm-options'.
 * The rc object must be open for writing/reading respectively. */
void                    chronoguard_alarm_engine_save  (ChronoGuardAlarmEngine *engine, gpointer rc);
void                    chronoguard_alarm_engine_load  (ChronoGuardAlarmEngine *engine, gpointer rc);

G_END_DECLS

#endif /* !__CHRONOGUARD_ALARM_H__ */
