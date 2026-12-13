/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 ramble
 * GPL-2.0-or-later. Derived in part from xfce4-timer-plugin (XFCE team).
 */

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include <glib/gi18n-lib.h>
#include <gtk/gtk.h>

#include "chronoguard-alarm.h"
#include "chronoguard-alarm-ui.h"

/* Model columns of the reminder list, shared by the row builder and the cell
 * data functions. The status column comes first so every row starts with a
 * visible state, and the kind column makes "repeating" vs "one-shot" explicit
 * instead of leaving it to be inferred from the time format. */
enum { COL_STATUS = 0, COL_NAME, COL_TIME, COL_KIND, COL_COMMAND, COL_ALARM, N_COLS };

/* Forward declarations: defined with the other calendar-schedule helpers below. */
static gchar *schedule_date_to_text (gint date);
static gchar *format_schedule_kind (ChronoGuardAlarm *alarm);
static gchar *format_schedule (ChronoGuardAlarm *alarm);

typedef struct
{
  GtkWidget              *dialog;
  GtkWidget              *name_entry;
  GtkWidget              *command_entry;
  GtkWidget              *info_entry;
  GtkWidget              *message_entry;

  GtkWidget              *rb_countdown;
  GtkWidget              *spin_ch, *spin_cm, *spin_cs; /* countdown h:m:s */
  GtkWidget              *rb_alarmtime;
  GtkWidget              *spin_ah, *spin_am;          /* alarm time h:m */
  GtkWidget              *rb_interval;
  GtkWidget              *spin_interval;              /* interval amount */
  GtkWidget              *combo_unit;                 /* interval unit */
  GtkWidget              *rb_schedule;                /* calendar schedule */
  GtkWidget              *cb_utc;

  /* Calendar schedule controls, all inside one expandable box */
  GtkWidget              *schedule_box;
  GtkWidget              *combo_schedule_kind;   /* Once/Daily/Weekly/Monthly/Yearly */
  GtkWidget              *weekday_box;            /* seven toggles */
  GtkWidget              *btn_weekday[7];         /* index 0=Sun .. 6=Sat */
  GtkWidget              *entry_start_date;       /* YYYY-MM-DD */
  GtkWidget              *entry_end_date;         /* YYYY-MM-DD, empty = never */
  GtkWidget              *spin_end_count;         /* 0 = unlimited */
  GtkWidget              *spin_schedule_hour;
  GtkWidget              *spin_schedule_min;

  GtkWidget              *cb_autostart;
  /* The repeat switch is one control across all three trigger types, so its
   * label stays the same and only the trailing hint changes. Previously the
   * label itself was swapped ("Restart automatically…" vs "Repeat every day…"),
   * which made the same checkbox look like two unrelated features. */
  GtkWidget              *repeat_box;      /* row holding checkbox + hint */
  GtkWidget              *cb_repeat;
  GtkWidget              *lbl_repeat_hint; /* what "repeat" means here */
  GtkWidget              *combo_next;

  ChronoGuardAlarmEngine *engine;
  ChronoGuardAlarm       *alarm;   /* non-NULL when editing */
  gint                    next_index;
} AlarmDialogData;

/* The state of a reminder, as shown at the start of every row. Enabled is the
 * interesting case; "done" only applies to a one-shot that already fired, and
 * is kept distinct from "off" so the user can tell a finished reminder from one
 * that was never started. */
typedef enum
{
  ALARM_STATE_OFF = 0,   /* not started (or explicitly stopped) */
  ALARM_STATE_ON,        /* counting down */
  ALARM_STATE_PAUSED,    /* started but the clock is held */
  ALARM_STATE_DONE       /* one-shot that already fired */
} AlarmState;

static AlarmState
alarm_state_of (ChronoGuardAlarm *alarm)
{
  if (chronoguard_alarm_get_timer_on (alarm))
    return chronoguard_alarm_get_is_paused (alarm) ? ALARM_STATE_PAUSED : ALARM_STATE_ON;

  if (chronoguard_alarm_get_fired (alarm))
    return ALARM_STATE_DONE;

  return ALARM_STATE_OFF;
}

/* Short status word plus the colour that carries the same meaning at a glance.
 * Colour alone would fail for colour-blind users and in a monochrome theme, so
 * the word is always present and the colour only reinforces it. */
static const gchar *
alarm_state_text (AlarmState state)
{
  switch (state)
    {
      case ALARM_STATE_ON:     return _("Running");
      case ALARM_STATE_PAUSED: return _("Paused");
      case ALARM_STATE_DONE:   return _("Done");
      case ALARM_STATE_OFF:
      default:                 return _("Stopped");
    }
}

/* Whether the reminder re-arms after firing, i.e. repeating vs one-shot. */
static gchar *
format_alarm_kind (ChronoGuardAlarm *alarm)
{
  switch (chronoguard_alarm_get_mode (alarm))
    {
      case CHRONOGUARD_ALARM_SCHEDULE:
        return format_schedule_kind (alarm);

      case CHRONOGUARD_ALARM_INTERVAL:
        /* "Every 30 minutes" is already a schedule; the Type column should say
         * that it recurs rather than repeat the interval. */
        return g_strdup (_("Recurring"));

      case CHRONOGUARD_ALARM_TIME_OF_DAY:
        return g_strdup (chronoguard_alarm_get_repeat (alarm) ? _("Every day")
                                                             : _("Once"));

      case CHRONOGUARD_ALARM_COUNTDOWN:
      default:
        return g_strdup (chronoguard_alarm_get_repeat (alarm) ? _("Repeats")
                                                             : _("One-shot"));
    }
}

/* Colour the status cell according to the state word in it. Deriving the colour
 * from the rendered text keeps a single source of truth: the row already stores
 * the state, so there is no second column that could disagree with it. */
static void
status_cell_data_func (GtkTreeViewColumn *col, GtkCellRenderer *renderer,
                       GtkTreeModel *model, GtkTreeIter *iter, gpointer data)
{
  gchar *text = NULL;

  (void) col; (void) data;

  gtk_tree_model_get (model, iter, COL_STATUS, &text, -1);

  if (text != NULL)
    {
      if (g_strcmp0 (text, _("Running")) == 0)
        g_object_set (renderer, "foreground", "#2e7d32", NULL);       /* green */
      else if (g_strcmp0 (text, _("Paused")) == 0)
        g_object_set (renderer, "foreground", "#b26a00", NULL);       /* amber */
      else if (g_strcmp0 (text, _("Done")) == 0)
        g_object_set (renderer, "foreground", "#6a1b9a", NULL);       /* purple */
      else
        g_object_set (renderer, "foreground", "#9e9e9e", NULL);       /* gray */

      g_free (text);
    }
}

/* Compact h:mm:ss / mm:ss form used for the live remaining time. Durations of
 * a day or more switch to "3d 05:20" because "135:41:02" for a weekly reminder
 * is hard to read at a glance. */
static gchar *
format_remaining_time (gint seconds)
{
  if (seconds < 0)
    seconds = 0;

  if (seconds >= 24 * 60 * 60)
    return g_strdup_printf ("%dd %02d:%02d", seconds / (24 * 60 * 60),
                            (seconds % (24 * 60 * 60)) / 3600,
                            (seconds % 3600) / 60);

  if (seconds >= 3600)
    return g_strdup_printf ("%d:%02d:%02d", seconds / 3600,
                            (seconds % 3600) / 60, seconds % 60);
  return g_strdup_printf ("%d:%02d", seconds / 60, seconds % 60);
}

/* Localized name of an interval unit, in the plural form used by "every N ...".
 * Singular is not needed: the amount is always part of the sentence. */
static const gchar *
interval_unit_name (ChronoGuardAlarmUnit unit)
{
  switch (unit)
    {
      case CHRONOGUARD_UNIT_MINUTES: return _("minutes");
      case CHRONOGUARD_UNIT_HOURS:   return _("hours");
      case CHRONOGUARD_UNIT_DAYS:    return _("days");
      case CHRONOGUARD_UNIT_WEEKS:   return _("weeks");
      case CHRONOGUARD_UNIT_MONTHS:  return _("months");
      case CHRONOGUARD_UNIT_YEARS:
      default:                       return _("years");
    }
}

/* "every 30 minutes" / "every 1 hours" is avoided by giving the amount its own
 * noun when it is one: "every minute", "every hour", and so on. */
static gchar *
format_interval (ChronoGuardAlarm *alarm)
{
  const gchar *amount = _("every %d %s");
  gint n = chronoguard_alarm_get_time (alarm);
  ChronoGuardAlarmUnit unit = chronoguard_alarm_get_interval_unit (alarm);

  if (n == 1)
    {
      switch (unit)
        {
          case CHRONOGUARD_UNIT_MINUTES: return g_strdup (_("every minute"));
          case CHRONOGUARD_UNIT_HOURS:   return g_strdup (_("every hour"));
          case CHRONOGUARD_UNIT_DAYS:    return g_strdup (_("every day"));
          case CHRONOGUARD_UNIT_WEEKS:   return g_strdup (_("every week"));
          case CHRONOGUARD_UNIT_MONTHS:  return g_strdup (_("every month"));
          case CHRONOGUARD_UNIT_YEARS:
          default:                       return g_strdup (_("every year"));
        }
    }

  return g_strdup_printf (amount, n, interval_unit_name (unit));
}

/* Compact weekday list for a weekly schedule: "Mon-Fri" or "Mon, Wed, Fri". */
static gchar *
format_weekdays (guint8 mask)
{
  const gchar *names[7] = { _("Sun"), _("Mon"), _("Tue"), _("Wed"),
                            _("Thu"), _("Fri"), _("Sat") };
  GString *s = g_string_new (NULL);
  gint i;
  gint first = -1, last = -1;

  if (mask == 0)
    return g_strdup (_("no days"));

  /* Collapse a contiguous run (e.g. Mon-Fri) into a range. */
  for (i = 0; i < 7; i++)
    if (mask & (1u << i))
      {
        if (first < 0) first = i;
        last = i;
      }

  if (first >= 0 && last - first >= 2 &&
      (mask & (((1u << (last - first + 1)) - 1) << first)) ==
      (((1u << (last - first + 1)) - 1) << first))
    return g_strdup_printf ("%s-%s", names[first], names[last]);

  for (i = 0; i < 7; i++)
    if (mask & (1u << i))
      {
        if (s->len > 0)
          g_string_append (s, ", ");
        g_string_append (s, names[i]);
      }

  return g_string_free (s, FALSE);
}

/* Human-readable description of a calendar schedule, e.g.
 * "Mon-Fri 13:00", "2026-12-25 10:00", "every day 09:00". */
static gchar *
format_schedule (ChronoGuardAlarm *alarm)
{
  ChronoGuardScheduleKind kind = chronoguard_alarm_get_schedule_kind (alarm);
  gint t = chronoguard_alarm_get_time (alarm);
  gchar *date, *rule, *result;

  switch (kind)
    {
    case CHRONOGUARD_SCHEDULE_ONCE:
      date = schedule_date_to_text (chronoguard_alarm_get_start_date (alarm));
      if (*date == '\0')
        {
          g_free (date);
          return g_strdup_printf (_("once at %02d:%02d"), t / 60, t % 60);
        }
      result = g_strdup_printf ("%s %02d:%02d", date, t / 60, t % 60);
      g_free (date);
      return result;

    case CHRONOGUARD_SCHEDULE_WEEKLY:
      rule = format_weekdays (chronoguard_alarm_get_weekdays (alarm));
      result = g_strdup_printf ("%s %02d:%02d", rule, t / 60, t % 60);
      g_free (rule);
      return result;

    case CHRONOGUARD_SCHEDULE_MONTHLY:
      {
        gint start = chronoguard_alarm_get_start_date (alarm);
        gint day = start > 0 ? start % 100 : 1;
        return g_strdup_printf (_("day %d %02d:%02d"), day, t / 60, t % 60);
      }

    case CHRONOGUARD_SCHEDULE_YEARLY:
      {
        gint start = chronoguard_alarm_get_start_date (alarm);
        gchar *d = schedule_date_to_text (start);
        gint md = (*d != '\0') ? atoi (d + 5) : 101;
        g_free (d);
        return g_strdup_printf (_("yearly %02d-%02d %02d:%02d"),
                                md / 100, md % 100, t / 60, t % 60);
      }

    case CHRONOGUARD_SCHEDULE_DAILY:
    default:
      return g_strdup_printf (_("daily %02d:%02d"), t / 60, t % 60);
    }
}

/* What the Type column says for a schedule: one-shot vs permanent vs bounded. */
static gchar *
format_schedule_kind (ChronoGuardAlarm *alarm)
{
  ChronoGuardScheduleKind kind = chronoguard_alarm_get_schedule_kind (alarm);
  gint end_count = chronoguard_alarm_get_end_count (alarm);
  gint end_date = chronoguard_alarm_get_end_date (alarm);

  if (kind == CHRONOGUARD_SCHEDULE_ONCE)
    return g_strdup (_("Once"));

  if (end_count > 0)
    return g_strdup_printf (_("%d times"), end_count);

  if (end_date > 0)
    {
      gchar *d = schedule_date_to_text (end_date);
      gchar *r = g_strdup_printf (_("until %s"), d);
      g_free (d);
      return r;
    }

  return g_strdup (_("Forever"));
}

/* Format the alarm time for the list view.
 *
 * A time-of-day reminder shows its configured time and, while running, the time
 * left: "14:00 -> 22:21:42". Without the configured value a reminder counting
 * down 22 hours would look as if its 14:00 setting had been lost.
 *
 * A countdown only shows the remaining time while it runs. Its configured value
 * would repeat the same information ("0h 10m 00s -> 9:59"), so it is shown only
 * when the reminder is idle.
 *
 * An interval reminder shows its schedule and the time left, e.g.
 * "every 30 minutes -> 0:12". */
static gchar *
format_alarm_time (ChronoGuardAlarm *alarm)
{
  gint   remaining = chronoguard_alarm_get_remaining (alarm);
  gchar *configured;
  gchar *left;
  gchar *result;

  if (chronoguard_alarm_get_mode (alarm) == CHRONOGUARD_ALARM_SCHEDULE)
    {
      configured = format_schedule (alarm);
      if (remaining < 0)
        return configured;
      left = format_remaining_time (remaining);
      result = g_strdup_printf ("%s \342\206\222 %s", configured, left);
      g_free (configured);
      g_free (left);
      return result;
    }

  if (chronoguard_alarm_get_mode (alarm) == CHRONOGUARD_ALARM_INTERVAL)
    {
      configured = format_interval (alarm);

      if (remaining < 0)
        return configured;

      left = format_remaining_time (remaining);
      result = g_strdup_printf ("%s \342\206\222 %s", configured, left);
      g_free (configured);
      g_free (left);
      return result;
    }

  if (chronoguard_alarm_get_is_countdown (alarm))
    {
      gint t = chronoguard_alarm_get_time (alarm);

      if (remaining >= 0)
        return format_remaining_time (remaining);

      return g_strdup_printf (_("%dh %02dm %02ds"), t / 3600, (t % 3600) / 60, t % 60);
    }

  {
    gint t = chronoguard_alarm_get_time (alarm);
    configured = g_strdup_printf (_("%02d:%02d%s"), t / 60, t % 60,
                                  chronoguard_alarm_get_is_utc (alarm) ? " UTC" : "");
  }

  if (remaining < 0)
    return configured;

  /* The arrow reads as "configured at -> fires in". */
  left = format_remaining_time (remaining);
  result = g_strdup_printf ("%s \342\206\222 %s", configured, left);

  g_free (configured);
  g_free (left);
  return result;
}

/* Populate the "next alarm" combo. Index 0 = none, then alarms by index+1. */
static void
fill_next_combo (GtkComboBoxText *combo, ChronoGuardAlarmEngine *engine,
                 ChronoGuardAlarm *current, gint selected_index)
{
  GList *li;

  gtk_combo_box_text_remove_all (combo);
  gtk_combo_box_text_append_text (combo, _("None"));

  for (li = chronoguard_alarm_engine_get_alarms (engine);
       li != NULL; li = li->next)
    {
      ChronoGuardAlarm *a = li->data;
      if (a == current)
        continue;
      gtk_combo_box_text_append_text (combo, chronoguard_alarm_get_name (a));
    }

  /* selected_index maps to combo position: -1 -> 0, else position of that alarm.
   * We store the alarm index directly in the dialog data instead. */
  gtk_combo_box_set_active (GTK_COMBO_BOX (combo), 0);
  (void) selected_index;
}

/* Which of the four time mode rows is currently selected. */
static ChronoGuardAlarmMode
dialog_selected_mode (AlarmDialogData *data)
{
  if (data->rb_schedule != NULL &&
      gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (data->rb_schedule)))
    return CHRONOGUARD_ALARM_SCHEDULE;

  if (data->rb_interval != NULL &&
      gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (data->rb_interval)))
    return CHRONOGUARD_ALARM_INTERVAL;

  if (data->rb_alarmtime != NULL &&
      gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (data->rb_alarmtime)))
    return CHRONOGUARD_ALARM_TIME_OF_DAY;

  return CHRONOGUARD_ALARM_COUNTDOWN;
}

/* ---- Calendar schedule helpers ------------------------------------------ */

/* YYYYMMDD integer -> "YYYY-MM-DD" text for a GtkEntry. 0 -> empty. */
static gchar *
schedule_date_to_text (gint date)
{
  gint y, m, d;

  if (date <= 0)
    return g_strdup ("");

  y = date / 10000;
  m = (date / 100) % 100;
  d = date % 100;
  return g_strdup_printf ("%04d-%02d-%02d", y, m, d);
}

/* Parse a "YYYY-MM-DD" (also YYYY/MM/DD or YYYYMMDD) entry into YYYYMMDD.
 * Returns 0 for empty/invalid input, which means "not set". */
static gint
schedule_text_to_date (const gchar *text)
{
  gint y = 0, m = 0, d = 0;

  if (text == NULL || *text == '\0')
    return 0;

  if (sscanf (text, "%4d-%2d-%2d", &y, &m, &d) != 3 &&
      sscanf (text, "%4d/%2d/%2d", &y, &m, &d) != 3 &&
      sscanf (text, "%4d%2d%2d", &y, &m, &d) != 3)
    return 0;

  if (y < 1 || m < 1 || m > 12 || d < 1 || d > 31 || !g_date_valid_dmy (d, m, y))
    return 0;

  return y * 10000 + m * 100 + d;
}

/* Trailing explanation shown next to the repeat checkbox. The control itself is
 * identical in every mode; only this hint says what "repeat" means there. */
static void
repeat_hint_update (AlarmDialogData *data)
{
  gchar *text;

  if (data->lbl_repeat_hint == NULL)
    return;

  switch (dialog_selected_mode (data))
    {
      case CHRONOGUARD_ALARM_TIME_OF_DAY:
        text = g_strdup_printf (_("every day at %02d:%02d"),
            gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (data->spin_ah)),
            gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (data->spin_am)));
        break;

      case CHRONOGUARD_ALARM_INTERVAL:
        text = g_strdup (_("a fixed interval repeats by itself"));
        break;

      case CHRONOGUARD_ALARM_COUNTDOWN:
      default:
        text = g_strdup (_("after it finishes"));
        break;
    }

  gtk_label_set_text (GTK_LABEL (data->lbl_repeat_hint), text);
  g_free (text);
}

/* Weekly is the only kind that uses the weekday chips; show them just then. */
static void
on_schedule_kind_changed (GtkComboBox *combo, AlarmDialogData *data)
{
  gint kind;

  g_return_if_fail (data != NULL);
  kind = gtk_combo_box_get_active (combo);
  gtk_widget_set_visible (data->weekday_box,
                          kind == CHRONOGUARD_SCHEDULE_WEEKLY);
}

static void
on_countdown_toggled (GtkToggleButton *button, AlarmDialogData *data)
{
  ChronoGuardAlarmMode mode = dialog_selected_mode (data);
  gboolean countdown = (mode == CHRONOGUARD_ALARM_COUNTDOWN);
  gboolean alarmtime = (mode == CHRONOGUARD_ALARM_TIME_OF_DAY);
  gboolean interval = (mode == CHRONOGUARD_ALARM_INTERVAL);
  gboolean schedule = (mode == CHRONOGUARD_ALARM_SCHEDULE);

  gtk_widget_set_sensitive (data->spin_ch, countdown);
  gtk_widget_set_sensitive (data->spin_cm, countdown);
  gtk_widget_set_sensitive (data->spin_cs, countdown);
  gtk_widget_set_sensitive (data->spin_ah, alarmtime);
  gtk_widget_set_sensitive (data->spin_am, alarmtime);
  gtk_widget_set_sensitive (data->cb_utc, alarmtime);
  gtk_widget_set_sensitive (data->spin_interval, interval);
  gtk_widget_set_sensitive (data->combo_unit, interval);

  /* The schedule editor occupies its own box. The repeat row is redundant for
   * both interval (repeats by definition) and schedule (end conditions decide),
   * so hide it in those two modes rather than showing a greyed-out control.
   *
   * Showing the box needs show_all(), not set_visible(): the dialog is built
   * with the box already marked no_show_all, so the gtk_widget_show_all() at the
   * end of build_alarm_dialog() skips the whole subtree. The children therefore
   * never become visible, and calling set_visible(box, TRUE) later leaves an
   * empty box on screen. So: hold no_show_all while hidden (it also protects
   * the box from that final show_all), and clear it only when showing, where
   * show_all(box) is then required to catch the children up. */
  if (schedule)
    {
      gtk_widget_set_no_show_all (data->schedule_box, FALSE);
      gtk_widget_show_all (data->schedule_box);
    }
  else
    {
      gtk_widget_set_no_show_all (data->schedule_box, TRUE);
      gtk_widget_set_visible (data->schedule_box, FALSE);
    }
  if (data->repeat_box != NULL)
    {
      gboolean hide_repeat = interval || schedule;

      gtk_widget_set_no_show_all (data->repeat_box, hide_repeat);
      if (hide_repeat)
        gtk_widget_set_visible (data->repeat_box, FALSE);
      else
        gtk_widget_show_all (data->repeat_box);
      if (interval)
        gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (data->cb_repeat), TRUE);
      else if (!schedule)
        repeat_hint_update (data);
    }

  if (schedule)
    on_schedule_kind_changed (GTK_COMBO_BOX (data->combo_schedule_kind), data);

  (void) button;
}

/* The hint quotes the configured time, so editing the hour or minute has to
 * refresh it. */
static void
on_repeat_hint_needs_update (GtkSpinButton *spin, AlarmDialogData *data)
{
  repeat_hint_update (data);
  (void) spin;
}

static AlarmDialogData *
build_alarm_dialog (GtkWindow *parent, ChronoGuardAlarmEngine *engine,
                    ChronoGuardAlarm *alarm)
{
  AlarmDialogData *data = g_new0 (AlarmDialogData, 1);
  GtkWidget *vbox, *hbox, *label;
  GtkWidget *content;
  gboolean is_edit = (alarm != NULL);

  data->engine = engine;
  data->alarm = alarm;

  data->dialog = gtk_dialog_new_with_buttons (
      is_edit ? _("Edit reminder") : _("Add new reminder"),
      parent, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
      _("_Cancel"), GTK_RESPONSE_CANCEL,
      is_edit ? _("_Apply") : _("_Add"), GTK_RESPONSE_OK,
      NULL);
  gtk_window_set_icon_name (GTK_WINDOW (data->dialog), "chronoguard");
  gtk_container_set_border_width (GTK_CONTAINER (gtk_dialog_get_content_area (GTK_DIALOG (data->dialog))), 12);
  content = gtk_dialog_get_content_area (GTK_DIALOG (data->dialog));

  vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 8);
  gtk_container_add (GTK_CONTAINER (content), vbox);

  /* Name */
  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_pack_start (GTK_BOX (vbox), hbox, FALSE, FALSE, 0);
  label = gtk_label_new (_("Name:"));
  gtk_widget_set_size_request (label, 90, -1);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  data->name_entry = gtk_entry_new ();
  gtk_entry_set_text (GTK_ENTRY (data->name_entry),
                      is_edit ? chronoguard_alarm_get_name (alarm) : _("Reminder"));
  gtk_box_pack_start (GTK_BOX (hbox), data->name_entry, TRUE, TRUE, 0);

  /* Countdown radio + h:m:s */
  data->rb_countdown = gtk_radio_button_new_with_label (NULL,
                         _("Countdown time (h:m:s)"));
  gtk_box_pack_start (GTK_BOX (vbox), data->rb_countdown, FALSE, FALSE, 0);

  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_margin_start (hbox, 24);
  gtk_box_pack_start (GTK_BOX (vbox), hbox, FALSE, FALSE, 0);
  data->spin_ch = gtk_spin_button_new_with_range (0, 999, 1);
  data->spin_cm = gtk_spin_button_new_with_range (0, 59, 1);
  data->spin_cs = gtk_spin_button_new_with_range (0, 59, 1);
  gtk_box_pack_start (GTK_BOX (hbox), data->spin_ch, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (hbox), gtk_label_new (_("h")), FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (hbox), data->spin_cm, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (hbox), gtk_label_new (_("m")), FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (hbox), data->spin_cs, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (hbox), gtk_label_new (_("s")), FALSE, FALSE, 0);

  /* Alarm time radio + h:m + UTC */
  data->rb_alarmtime = gtk_radio_button_new_with_label (
      gtk_radio_button_get_group (GTK_RADIO_BUTTON (data->rb_countdown)),
      _("Alarm at time of day (24h)"));
  gtk_box_pack_start (GTK_BOX (vbox), data->rb_alarmtime, FALSE, FALSE, 0);

  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_margin_start (hbox, 24);
  gtk_box_pack_start (GTK_BOX (vbox), hbox, FALSE, FALSE, 0);
  data->spin_ah = gtk_spin_button_new_with_range (0, 23, 1);
  data->spin_am = gtk_spin_button_new_with_range (0, 59, 1);
  data->cb_utc = gtk_check_button_new_with_label (_("UTC"));
  gtk_box_pack_start (GTK_BOX (hbox), data->spin_ah, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (hbox), gtk_label_new (":"), FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (hbox), data->spin_am, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (hbox), data->cb_utc, FALSE, FALSE, 6);

  /* Interval radio + amount + unit */
  data->rb_interval = gtk_radio_button_new_with_label (
      gtk_radio_button_get_group (GTK_RADIO_BUTTON (data->rb_countdown)),
      _("Repeat on a fixed interval"));
  gtk_box_pack_start (GTK_BOX (vbox), data->rb_interval, FALSE, FALSE, 0);

  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_margin_start (hbox, 24);
  gtk_box_pack_start (GTK_BOX (vbox), hbox, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (hbox), gtk_label_new (_("Every")), FALSE, FALSE, 0);
  data->spin_interval = gtk_spin_button_new_with_range (1, 999, 1);
  gtk_box_pack_start (GTK_BOX (hbox), data->spin_interval, FALSE, FALSE, 0);
  data->combo_unit = gtk_combo_box_text_new ();
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (data->combo_unit), _("minutes"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (data->combo_unit), _("hours"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (data->combo_unit), _("days"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (data->combo_unit), _("weeks"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (data->combo_unit), _("months"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (data->combo_unit), _("years"));
  gtk_combo_box_set_active (GTK_COMBO_BOX (data->combo_unit), 0);
  gtk_box_pack_start (GTK_BOX (hbox), data->combo_unit, FALSE, FALSE, 0);

  /* ---- Calendar schedule radio + expanded rule editor ---- */
  data->rb_schedule = gtk_radio_button_new_with_label (
      gtk_radio_button_get_group (GTK_RADIO_BUTTON (data->rb_countdown)),
      _("On a schedule (date / weekday)"));
  gtk_box_pack_start (GTK_BOX (vbox), data->rb_schedule, FALSE, FALSE, 0);

  data->schedule_box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_margin_start (data->schedule_box, 24);
  gtk_box_pack_start (GTK_BOX (vbox), data->schedule_box, FALSE, FALSE, 0);

  /* Occurs: Once / Daily / Weekly / Monthly / Yearly */
  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_pack_start (GTK_BOX (data->schedule_box), hbox, FALSE, FALSE, 0);
  label = gtk_label_new (_("Occurs:"));
  gtk_widget_set_size_request (label, 90, -1);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  data->combo_schedule_kind = gtk_combo_box_text_new ();
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (data->combo_schedule_kind),
                                  _("Once (single date and time)"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (data->combo_schedule_kind),
                                  _("Daily"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (data->combo_schedule_kind),
                                  _("Weekly (choose weekdays)"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (data->combo_schedule_kind),
                                  _("Monthly (day of month)"));
  gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (data->combo_schedule_kind),
                                  _("Yearly (month and day)"));
  gtk_combo_box_set_active (GTK_COMBO_BOX (data->combo_schedule_kind), 0);
  gtk_box_pack_start (GTK_BOX (hbox), data->combo_schedule_kind, TRUE, TRUE, 0);

  /* Weekday toggles: Sunday .. Saturday, shown only for Weekly. */
  data->weekday_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 4);
  gtk_box_pack_start (GTK_BOX (data->schedule_box), data->weekday_box, FALSE, FALSE, 0);
  {
    const gchar *day_names[7] = { N_("Sun"), N_("Mon"), N_("Tue"), N_("Wed"),
                                  N_("Thu"), N_("Fri"), N_("Sat") };
    gint i;
    for (i = 0; i < 7; i++)
      {
        data->btn_weekday[i] = gtk_toggle_button_new_with_label (_(day_names[i]));
        gtk_box_pack_start (GTK_BOX (data->weekday_box), data->btn_weekday[i],
                            TRUE, TRUE, 0);
      }
  }

  /* Start date / end date / end count */
  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_pack_start (GTK_BOX (data->schedule_box), hbox, FALSE, FALSE, 0);
  label = gtk_label_new (_("Start date:"));
  gtk_widget_set_size_request (label, 90, -1);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  data->entry_start_date = gtk_entry_new ();
  gtk_entry_set_placeholder_text (GTK_ENTRY (data->entry_start_date), "YYYY-MM-DD");
  gtk_widget_set_tooltip_text (data->entry_start_date,
      _("For Once this is the firing date; for repeating rules it is the first day."));
  gtk_box_pack_start (GTK_BOX (hbox), data->entry_start_date, TRUE, TRUE, 0);

  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_pack_start (GTK_BOX (data->schedule_box), hbox, FALSE, FALSE, 0);
  label = gtk_label_new (_("End date:"));
  gtk_widget_set_size_request (label, 90, -1);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  data->entry_end_date = gtk_entry_new ();
  gtk_entry_set_placeholder_text (GTK_ENTRY (data->entry_end_date),
                                  _("never"));
  gtk_widget_set_tooltip_text (data->entry_end_date,
      _("Last day to fire; leave empty to repeat forever."));
  gtk_box_pack_start (GTK_BOX (hbox), data->entry_end_date, TRUE, TRUE, 0);

  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_pack_start (GTK_BOX (data->schedule_box), hbox, FALSE, FALSE, 0);
  label = gtk_label_new (_("End after (times):"));
  gtk_widget_set_size_request (label, 90, -1);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  data->spin_end_count = gtk_spin_button_new_with_range (0, 9999, 1);
  gtk_widget_set_tooltip_text (data->spin_end_count,
      _("0 = no limit; otherwise stop after this many firings."));
  gtk_box_pack_start (GTK_BOX (hbox), data->spin_end_count, FALSE, FALSE, 0);

  /* Time of day for all schedule kinds */
  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_pack_start (GTK_BOX (data->schedule_box), hbox, FALSE, FALSE, 0);
  label = gtk_label_new (_("At time:"));
  gtk_widget_set_size_request (label, 90, -1);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  data->spin_schedule_hour = gtk_spin_button_new_with_range (0, 23, 1);
  data->spin_schedule_min = gtk_spin_button_new_with_range (0, 59, 1);
  gtk_box_pack_start (GTK_BOX (hbox), data->spin_schedule_hour, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (hbox), gtk_label_new (":"), FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (hbox), data->spin_schedule_min, FALSE, FALSE, 0);

  /* Initialize time widgets from alarm */
  /* Schedule controls are always initialised from the alarm so switching into
   * schedule mode shows the stored rule, even when the alarm uses another mode. */
  {
    gchar *start_text, *end_text;
    guint8 wd = is_edit ? chronoguard_alarm_get_weekdays (alarm) : 0;
    gint i;

    gtk_combo_box_set_active (GTK_COMBO_BOX (data->combo_schedule_kind),
        is_edit ? (gint) chronoguard_alarm_get_schedule_kind (alarm)
                : (gint) CHRONOGUARD_SCHEDULE_ONCE);
    gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_schedule_hour),
        is_edit ? chronoguard_alarm_get_time (alarm) / 60 : 13);
    gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_schedule_min),
        is_edit ? chronoguard_alarm_get_time (alarm) % 60 : 0);
    gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_end_count),
        is_edit ? chronoguard_alarm_get_end_count (alarm) : 0);

    start_text = schedule_date_to_text (
        is_edit ? chronoguard_alarm_get_start_date (alarm) : 0);
    end_text = schedule_date_to_text (
        is_edit ? chronoguard_alarm_get_end_date (alarm) : 0);
    gtk_entry_set_text (GTK_ENTRY (data->entry_start_date), start_text);
    gtk_entry_set_text (GTK_ENTRY (data->entry_end_date), end_text);
    g_free (start_text);
    g_free (end_text);

    /* A new reminder has no stored date. Defaulting the start to today keeps
     * the rule satisfiable the moment the user picks "On a schedule": an empty
     * start date makes a Once rule impossible, and a Weekly one with no weekday
     * ticked is equally dead. Filling today plus the current weekday means the
     * reminder already has a sensible, working configuration. */
    if (!is_edit)
      {
        GDateTime *now = g_date_time_new_now_local ();
        gchar *today = g_strdup_printf ("%04d-%02d-%02d",
            g_date_time_get_year (now), g_date_time_get_month (now),
            g_date_time_get_day_of_month (now));
        GDateWeekday gwd = g_date_time_get_day_of_week (now);
        gint bit;

        gtk_entry_set_text (GTK_ENTRY (data->entry_start_date), today);
        g_free (today);

        /* GDateTime weekdays are 1=Monday..7=Sunday; our mask is
         * bit 0 = Sunday .. bit 6 = Saturday, so Sunday wraps to bit 0. */
        bit = (gwd == G_DATE_SUNDAY) ? 0 : (gint) gwd;
        wd |= (guint8) (1u << bit);

        g_date_time_unref (now);
      }

    for (i = 0; i < 7; i++)
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (data->btn_weekday[i]),
                                    (wd & (1u << i)) != 0);
  }

  if (is_edit)
    {
      gint t = chronoguard_alarm_get_time (alarm);

      switch (chronoguard_alarm_get_mode (alarm))
        {
          case CHRONOGUARD_ALARM_SCHEDULE:
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_schedule_hour), t / 60);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_schedule_min), t % 60);
            break;

          case CHRONOGUARD_ALARM_INTERVAL:
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_interval), t);
            gtk_combo_box_set_active (GTK_COMBO_BOX (data->combo_unit),
                                      (gint) chronoguard_alarm_get_interval_unit (alarm));
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_ch), 0);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_cm), 5);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_cs), 0);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_ah), 8);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_am), 0);
            break;

          case CHRONOGUARD_ALARM_TIME_OF_DAY:
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_ah), t / 60);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_am), t % 60);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_ch), 0);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_cm), 0);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_cs), 0);
            gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (data->cb_utc),
                                          chronoguard_alarm_get_is_utc (alarm));
            break;

          case CHRONOGUARD_ALARM_COUNTDOWN:
          default:
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_ch), t / 3600);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_cm), (t % 3600) / 60);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_cs), t % 60);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_ah), 0);
            gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_am), 0);
            break;
        }

      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (data->rb_countdown),
          chronoguard_alarm_get_mode (alarm) == CHRONOGUARD_ALARM_COUNTDOWN);
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (data->rb_alarmtime),
          chronoguard_alarm_get_mode (alarm) == CHRONOGUARD_ALARM_TIME_OF_DAY);
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (data->rb_interval),
          chronoguard_alarm_get_mode (alarm) == CHRONOGUARD_ALARM_INTERVAL);
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (data->rb_schedule),
          chronoguard_alarm_get_mode (alarm) == CHRONOGUARD_ALARM_SCHEDULE);
    }
  else
    {
      gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_ch), 0);
      gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_cm), 5);
      gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_cs), 0);
      gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_ah), 8);
      gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_am), 0);
      gtk_spin_button_set_value (GTK_SPIN_BUTTON (data->spin_interval), 30);
      gtk_combo_box_set_active (GTK_COMBO_BOX (data->combo_unit), 0);
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (data->rb_countdown), TRUE);
    }
  /* All four radios drive the same handler: whichever becomes active last
   * wins, so connecting each one keeps the widget sensitivity in sync no matter
   * how the mode was changed. */
  g_signal_connect (data->rb_countdown, "toggled",
                    G_CALLBACK (on_countdown_toggled), data);
  g_signal_connect (data->rb_alarmtime, "toggled",
                    G_CALLBACK (on_countdown_toggled), data);
  g_signal_connect (data->rb_interval, "toggled",
                    G_CALLBACK (on_countdown_toggled), data);
  g_signal_connect (data->rb_schedule, "toggled",
                    G_CALLBACK (on_countdown_toggled), data);
  /* Weekly shows the weekday chips; other kinds hide them. */
  g_signal_connect (data->combo_schedule_kind, "changed",
                    G_CALLBACK (on_schedule_kind_changed), data);
  on_countdown_toggled (GTK_TOGGLE_BUTTON (data->rb_countdown), data);

  /* Command to run */
  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_pack_start (GTK_BOX (vbox), hbox, FALSE, FALSE, 0);
  label = gtk_label_new (_("Command:"));
  gtk_widget_set_size_request (label, 90, -1);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  data->command_entry = gtk_entry_new ();
  gtk_entry_set_placeholder_text (GTK_ENTRY (data->command_entry),
                                  _("Optional, e.g. notify-send 'Break time'"));
  if (is_edit && chronoguard_alarm_get_command (alarm))
    gtk_entry_set_text (GTK_ENTRY (data->command_entry), chronoguard_alarm_get_command (alarm));
  gtk_box_pack_start (GTK_BOX (hbox), data->command_entry, TRUE, TRUE, 0);

  /* Note / info */
  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_pack_start (GTK_BOX (vbox), hbox, FALSE, FALSE, 0);
  label = gtk_label_new (_("Note:"));
  gtk_widget_set_size_request (label, 90, -1);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  data->info_entry = gtk_entry_new ();
  if (is_edit && chronoguard_alarm_get_info (alarm))
    gtk_entry_set_text (GTK_ENTRY (data->info_entry), chronoguard_alarm_get_info (alarm));
  gtk_box_pack_start (GTK_BOX (hbox), data->info_entry, TRUE, TRUE, 0);

  /* Notification text */
  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_pack_start (GTK_BOX (vbox), hbox, FALSE, FALSE, 0);
  label = gtk_label_new (_("Notification text:"));
  gtk_widget_set_size_request (label, 90, -1);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  data->message_entry = gtk_entry_new ();
  gtk_entry_set_placeholder_text (GTK_ENTRY (data->message_entry),
                                  _("Optional; empty = default message"));
  if (is_edit && chronoguard_alarm_get_message (alarm))
    gtk_entry_set_text (GTK_ENTRY (data->message_entry),
                        chronoguard_alarm_get_message (alarm));
  gtk_box_pack_start (GTK_BOX (hbox), data->message_entry, TRUE, TRUE, 0);

  /* Repeat after firing. on_countdown_toggled() already ran while this row did
   * not exist yet (it bails out on a NULL repeat_box), so the visible state and
   * the hint have to be applied explicitly once the widgets are there. */
  data->repeat_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  data->cb_repeat = gtk_check_button_new_with_label (_("Repeat"));
  if (is_edit)
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (data->cb_repeat),
                                  chronoguard_alarm_get_repeat (alarm));
  else
    /* A fresh countdown is a one-shot: the user asks for a repeat explicitly. */
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (data->cb_repeat), FALSE);
  gtk_box_pack_start (GTK_BOX (data->repeat_box), data->cb_repeat, FALSE, FALSE, 0);

  /* Dim, secondary-coloured hint so it reads as an explanation of the checkbox
   * rather than a second, competing label. The box spacing already separates it
   * from the checkbox, so no extra margin is needed. */
  data->lbl_repeat_hint = gtk_label_new (NULL);
  gtk_label_set_xalign (GTK_LABEL (data->lbl_repeat_hint), 0);
  {
    GtkStyleContext *ctx = gtk_widget_get_style_context (data->lbl_repeat_hint);
    gtk_style_context_add_class (ctx, GTK_STYLE_CLASS_DIM_LABEL);
  }
  gtk_box_pack_start (GTK_BOX (data->repeat_box), data->lbl_repeat_hint, FALSE, FALSE, 0);

  gtk_box_pack_start (GTK_BOX (vbox), data->repeat_box, FALSE, FALSE, 0);

  /* The hint quotes the alarm time, so it has to follow those spin buttons. */
  g_signal_connect (data->spin_ah, "value-changed",
                    G_CALLBACK (on_repeat_hint_needs_update), data);
  g_signal_connect (data->spin_am, "value-changed",
                    G_CALLBACK (on_repeat_hint_needs_update), data);

  /* Now that the row exists, let the mode handler set its visibility and hint. */
  on_countdown_toggled (GTK_TOGGLE_BUTTON (data->rb_countdown), data);

  /* Auto start */
  data->cb_autostart = gtk_check_button_new_with_label (_("Start automatically when panel loads"));
  if (is_edit)
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (data->cb_autostart),
                                  chronoguard_alarm_get_auto_start (alarm));
  gtk_box_pack_start (GTK_BOX (vbox), data->cb_autostart, FALSE, FALSE, 0);

  /* Next alarm */
  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_pack_start (GTK_BOX (vbox), hbox, FALSE, FALSE, 0);
  label = gtk_label_new (_("Then start:"));
  gtk_widget_set_size_request (label, 90, -1);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  data->combo_next = gtk_combo_box_text_new ();
  fill_next_combo (GTK_COMBO_BOX_TEXT (data->combo_next), engine, alarm, -1);
  if (is_edit && chronoguard_alarm_get_next_alarm (alarm) != NULL)
    {
      /* Find the combo position matching the next alarm */
      GList *li; gint pos = 0;
      ChronoGuardAlarm *next = chronoguard_alarm_get_next_alarm (alarm);
      for (li = chronoguard_alarm_engine_get_alarms (engine);
           li != NULL; li = li->next)
        {
          ChronoGuardAlarm *a = li->data;
          if (a == alarm) continue;
          pos++;
          if (a == next)
            {
              gtk_combo_box_set_active (GTK_COMBO_BOX (data->combo_next), pos);
              break;
            }
        }
    }
  gtk_box_pack_start (GTK_BOX (hbox), data->combo_next, TRUE, TRUE, 0);

  gtk_widget_show_all (data->dialog);

  return data;
}

/* Read values from the dialog into an alarm object. */
static void
read_alarm_dialog (AlarmDialogData *data, ChronoGuardAlarm *alarm)
{
  const gchar *name = gtk_entry_get_text (GTK_ENTRY (data->name_entry));
  const gchar *command = gtk_entry_get_text (GTK_ENTRY (data->command_entry));
  const gchar *info = gtk_entry_get_text (GTK_ENTRY (data->info_entry));
  const gchar *message = gtk_entry_get_text (GTK_ENTRY (data->message_entry));
  gboolean countdown;
  ChronoGuardAlarmMode mode;

  chronoguard_alarm_set_name (alarm, name);
  chronoguard_alarm_set_command (alarm, command);
  chronoguard_alarm_set_info (alarm, info);
  chronoguard_alarm_set_message (alarm, message);

  /* The mode must be stored before the repeat flag: set_mode() retunes the
   * repeat default when the kind changes, which would otherwise overwrite the
   * user's choice. */
  mode = dialog_selected_mode (data);
  chronoguard_alarm_set_mode (alarm, mode);
  countdown = (mode == CHRONOGUARD_ALARM_COUNTDOWN);

  chronoguard_alarm_set_auto_start (
      alarm, gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (data->cb_autostart)));
  chronoguard_alarm_set_repeat (
      alarm, gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (data->cb_repeat)));

  switch (mode)
    {
      case CHRONOGUARD_ALARM_SCHEDULE:
        {
          gint h, m, i;
          guint8 mask = 0;

          chronoguard_alarm_set_schedule_kind (alarm,
              (ChronoGuardScheduleKind)
                  gtk_combo_box_get_active (GTK_COMBO_BOX (data->combo_schedule_kind)));
          for (i = 0; i < 7; i++)
            if (gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (data->btn_weekday[i])))
              mask |= (guint8) (1u << i);
          chronoguard_alarm_set_weekdays (alarm, mask);
          chronoguard_alarm_set_start_date (alarm,
              schedule_text_to_date (gtk_entry_get_text (GTK_ENTRY (data->entry_start_date))));
          chronoguard_alarm_set_end_date (alarm,
              schedule_text_to_date (gtk_entry_get_text (GTK_ENTRY (data->entry_end_date))));
          chronoguard_alarm_set_end_count (alarm,
              gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (data->spin_end_count)));
          h = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (data->spin_schedule_hour));
          m = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (data->spin_schedule_min));
          chronoguard_alarm_set_time (alarm, h * 60 + m);
          /* A schedule manages re-arming itself; keep repeat honest for the UI. */
          chronoguard_alarm_set_repeat (alarm, TRUE);
        }
        break;

      case CHRONOGUARD_ALARM_INTERVAL:
        chronoguard_alarm_set_time (alarm,
            gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (data->spin_interval)));
        chronoguard_alarm_set_interval_unit (alarm,
            (ChronoGuardAlarmUnit) gtk_combo_box_get_active (GTK_COMBO_BOX (data->combo_unit)));
        break;

      case CHRONOGUARD_ALARM_TIME_OF_DAY:
        {
          gint h = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (data->spin_ah));
          gint m = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (data->spin_am));
          chronoguard_alarm_set_is_utc (
              alarm, gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (data->cb_utc)));
          chronoguard_alarm_set_time (alarm, h * 60 + m);
        }
        break;

      case CHRONOGUARD_ALARM_COUNTDOWN:
      default:
        {
          gint h = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (data->spin_ch));
          gint m = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (data->spin_cm));
          gint s = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (data->spin_cs));
          chronoguard_alarm_set_time (alarm, h * 3600 + m * 60 + s);
        }
        break;
    }

  (void) countdown;

  /* Resolve the "next alarm" combo selection back to an alarm pointer.
   * Combo position 0 = None; position N = the N-th non-self alarm. */
  {
    gint active = gtk_combo_box_get_active (GTK_COMBO_BOX (data->combo_next));
    ChronoGuardAlarm *next = NULL;
    if (active > 0)
      {
        GList *li; gint pos = 0;
        for (li = chronoguard_alarm_engine_get_alarms (data->engine);
             li != NULL; li = li->next)
          {
            ChronoGuardAlarm *a = li->data;
            if (a == alarm) continue;
            pos++;
            if (pos == active) { next = a; break; }
          }
      }
    chronoguard_alarm_set_next_alarm (alarm, next);
  }
}

static void
free_alarm_dialog (AlarmDialogData *data)
{
  g_free (data);
}

void
chronoguard_alarm_ui_add (GtkWindow *parent, ChronoGuardAlarmEngine *engine)
{
  AlarmDialogData *data = build_alarm_dialog (parent, engine, NULL);
  if (gtk_dialog_run (GTK_DIALOG (data->dialog)) == GTK_RESPONSE_OK)
    {
      ChronoGuardAlarm *alarm = chronoguard_alarm_new (_("Reminder"));
      read_alarm_dialog (data, alarm);
      chronoguard_alarm_engine_add (engine, alarm);
    }
  gtk_widget_destroy (data->dialog);
  free_alarm_dialog (data);
}

void
chronoguard_alarm_ui_edit (GtkWindow *parent, ChronoGuardAlarmEngine *engine,
                           ChronoGuardAlarm *alarm)
{
  AlarmDialogData *data = build_alarm_dialog (parent, engine, alarm);
  if (gtk_dialog_run (GTK_DIALOG (data->dialog)) == GTK_RESPONSE_OK)
    {
      read_alarm_dialog (data, alarm);
    }
  gtk_widget_destroy (data->dialog);
  free_alarm_dialog (data);
}

/* ---- Tab 3: reminders list + global options ---- */

typedef struct
{
  ChronoGuardAlarmEngine *engine;
  GtkWindow              *parent;
  GtkWidget              *tree;
  GtkListStore           *store;
  guint                   refresh_id;   /* 1s tick, keeps running alarms live */
  gchar                  *state_signature; /* last start/stop snapshot */
  ChronoGuardSaveFunc     save_func;    /* writes the settings to disk, may be NULL */
  gpointer                save_data;
} AlarmTabData;

/* local variable block types for the tree view columns */

static void refresh_alarm_store (AlarmTabData *td);

/* Persist after every change made from this tab. Without it a Start/Stop, an
 * added or a removed reminder only lived in memory: the dialog's response
 * handler saves on close, but the tab can change the engine long before that
 * and the value was lost if the session ended without closing the dialog. */
static void
tab_save (AlarmTabData *td)
{
  if (td->save_func != NULL)
    td->save_func (td->save_data);
}

static void
on_add_clicked (GtkButton *button, AlarmTabData *td)
{
  chronoguard_alarm_ui_add (td->parent, td->engine);
  refresh_alarm_store (td);
  tab_save (td);
  (void) button;
}

static void
on_edit_clicked (GtkButton *button, AlarmTabData *td)
{
  GtkTreeSelection *sel;
  GtkTreeIter iter;
  GtkTreeModel *model;
  ChronoGuardAlarm *alarm = NULL;

  sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (td->tree));
  if (gtk_tree_selection_get_selected (sel, &model, &iter))
    gtk_tree_model_get (model, &iter, COL_ALARM, &alarm, -1);
  if (alarm != NULL)
    chronoguard_alarm_ui_edit (td->parent, td->engine, alarm);
  refresh_alarm_store (td);
  tab_save (td);
  (void) button;
}

static void
on_spin_repetitions_changed (GtkSpinButton *spin, AlarmTabData *td)
{
  chronoguard_alarm_engine_set_repetitions (td->engine,
      gtk_spin_button_get_value_as_int (spin));
  tab_save (td);
}

static void
on_spin_interval_changed (GtkSpinButton *spin, AlarmTabData *td)
{
  chronoguard_alarm_engine_set_repeat_interval (td->engine,
      gtk_spin_button_get_value_as_int (spin));
  tab_save (td);
}

static void
on_remove_clicked (GtkButton *button, AlarmTabData *td)
{
  GtkTreeSelection *sel;
  GtkTreeIter iter;
  GtkTreeModel *model;
  ChronoGuardAlarm *alarm = NULL;

  sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (td->tree));
  if (gtk_tree_selection_get_selected (sel, &model, &iter))
    gtk_tree_model_get (model, &iter, COL_ALARM, &alarm, -1);
  if (alarm != NULL)
    chronoguard_alarm_engine_remove (td->engine, alarm);
  refresh_alarm_store (td);
  tab_save (td);
  (void) button;
}

static void
on_start_stop_clicked (GtkButton *button, AlarmTabData *td)
{
  GtkTreeSelection *sel;
  GtkTreeIter iter;
  GtkTreeModel *model;
  ChronoGuardAlarm *alarm = NULL;

  sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (td->tree));
  if (gtk_tree_selection_get_selected (sel, &model, &iter))
    gtk_tree_model_get (model, &iter, COL_ALARM, &alarm, -1);
  if (alarm != NULL)
    {
      if (chronoguard_alarm_get_timer_on (alarm))
        chronoguard_alarm_engine_stop_alarm (td->engine, alarm);
      else
        chronoguard_alarm_engine_start_alarm (td->engine, alarm);
      /* The new running state (and, for a countdown, how much is left) must go
       * to disk now. This is the change that used to disappear on reboot. */
      tab_save (td);
    }
  refresh_alarm_store (td);
  (void) button;
}

static void
on_selection_changed (GtkTreeSelection *sel, AlarmTabData *td)
{
  (void) sel; (void) td;
}

/* Rebuild the list. The selected alarm is remembered (as a pointer, not as a
 * row number) and re-selected afterwards: gtk_list_store_clear() drops the
 * selection, which used to make a second Start/Stop click do nothing because
 * the handler could no longer find the selected alarm. */
static void
refresh_alarm_store (AlarmTabData *td)
{
  GList *li;
  GtkTreeIter iter;
  ChronoGuardAlarm *selected = NULL;
  GtkTreeSelection *sel;
  GtkTreeModel *model;

  /* Remember the current selection before the store is emptied. */
  sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (td->tree));
  if (gtk_tree_selection_get_selected (sel, &model, &iter))
    gtk_tree_model_get (model, &iter, COL_ALARM, &selected, -1);

  gtk_list_store_clear (td->store);
  for (li = chronoguard_alarm_engine_get_alarms (td->engine); li != NULL; li = li->next)
    {
      ChronoGuardAlarm *alarm = li->data;
      gchar *timestr = format_alarm_time (alarm);
      gchar *kindstr = format_alarm_kind (alarm);
      AlarmState state = alarm_state_of (alarm);

      gtk_list_store_insert_with_values (td->store, &iter, -1,
          COL_STATUS, alarm_state_text (state),
          COL_NAME, chronoguard_alarm_get_name (alarm),
          COL_TIME, timestr,
          COL_KIND, kindstr,
          COL_COMMAND, chronoguard_alarm_get_command (alarm),
          COL_ALARM, alarm,
          -1);

      /* Restore the selection on the same alarm. */
      if (alarm == selected)
        gtk_tree_selection_select_iter (sel, &iter);

      g_free (kindstr);
      g_free (timestr);
    }
}

/* Keep the list in sync while the dialog is open: a running alarm shows its
 * live countdown and the [running]/[stopped] tag changes when it expires. */
static gboolean
on_refresh_tick (gpointer user_data)
{
  AlarmTabData *td = user_data;
  GString      *sig;
  GList        *li;
  gchar        *fresh;
  gboolean      changed;

  if (td->store == NULL)
    return G_SOURCE_REMOVE;

  /* While an alarm is running its countdown changes every second, so the list
   * must be rebuilt every second. Nothing else on screen can change on its own,
   * so in the idle case a small signature tells us whether the list is stale:
   * rebuilding it anyway would reset the selection and the scroll position once
   * per second for no reason. */
  if (chronoguard_alarm_engine_get_next_active (td->engine) != NULL)
    {
      refresh_alarm_store (td);
      return G_SOURCE_CONTINUE;
    }

  sig = g_string_new (NULL);
  for (li = chronoguard_alarm_engine_get_alarms (td->engine); li != NULL; li = li->next)
    {
      ChronoGuardAlarm *alarm = li->data;
      /* Every field that the status and kind columns are derived from must be
       * part of the signature, otherwise a change in one of them would not
       * trigger a repaint. */
      g_string_append_printf (sig, "%p:%d:%d:%d:%d:%d:%d:%s;", (void *) alarm,
                              chronoguard_alarm_get_timer_on (alarm),
                              chronoguard_alarm_get_is_paused (alarm),
                              chronoguard_alarm_get_fired (alarm),
                              chronoguard_alarm_get_repeat (alarm),
                              (gint) chronoguard_alarm_get_mode (alarm),
                              (gint) chronoguard_alarm_get_interval_unit (alarm),
                              chronoguard_alarm_get_name (alarm));
    }

  fresh = g_string_free (sig, FALSE);
  changed = g_strcmp0 (fresh, td->state_signature) != 0;

  if (changed)
    {
      g_free (td->state_signature);
      td->state_signature = fresh;
      refresh_alarm_store (td);
    }
  else
    {
      g_free (fresh);
    }

  return G_SOURCE_CONTINUE;
}

/* The tick owns a reference to the tab data, so drop it together with the
 * tree view instead of leaking it or firing into freed memory. */
static void
on_tree_destroy (GtkWidget *widget, AlarmTabData *td)
{
  (void) widget;

  if (td->refresh_id != 0)
    {
      g_source_remove (td->refresh_id);
      td->refresh_id = 0;
    }
  td->store = NULL;
  g_free (td->state_signature);
  g_free (td);
}

/* Global option toggles. They take the tab data rather than the engine so the
 * change is written to disk at once, like every other option in the dialog. */
static void
on_nowin_toggled (GtkToggleButton *b, AlarmTabData *td)
{
  chronoguard_alarm_engine_set_nowin_if_command (td->engine,
                                                 gtk_toggle_button_get_active (b));
  tab_save (td);
}
static void
on_useglobal_toggled (GtkToggleButton *b, AlarmTabData *td)
{
  chronoguard_alarm_engine_set_use_global_command (td->engine,
                                                   gtk_toggle_button_get_active (b));
  tab_save (td);
}
static void
on_repeat_toggled (GtkToggleButton *b, AlarmTabData *td)
{
  chronoguard_alarm_engine_set_repeat_command (td->engine,
                                               gtk_toggle_button_get_active (b));
  tab_save (td);
}
static void
on_globalcmd_changed (GtkEntry *entry, AlarmTabData *td)
{
  chronoguard_alarm_engine_set_global_command (td->engine,
                                               gtk_entry_get_text (entry));
  tab_save (td);
}

GtkWidget *
chronoguard_alarm_ui_build_tab (ChronoGuardAlarmEngine *engine,
                                GtkWindow              *parent,
                                ChronoGuardSaveFunc     save_func,
                                gpointer                save_data)
{
  AlarmTabData *td = g_new0 (AlarmTabData, 1);
  GtkWidget *vbox, *hbox, *sw, *tree, *buttonbox, *button;
  GtkWidget *label, *sep, *cb;
  GtkCellRenderer *renderer;
  GtkTreeViewColumn *col;
  GtkTreeSelection *sel;

  td->engine = engine;
  td->parent = parent;
  td->save_func = save_func;
  td->save_data = save_data;

  vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 8);
  gtk_container_set_border_width (GTK_CONTAINER (vbox), 12);

  /* List + buttons */
  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_box_pack_start (GTK_BOX (vbox), hbox, TRUE, TRUE, 0);

  sw = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (sw), GTK_SHADOW_ETCHED_IN);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_size_request (sw, 360, 180);
  gtk_box_pack_start (GTK_BOX (hbox), sw, TRUE, TRUE, 0);

  td->store = gtk_list_store_new (N_COLS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                  G_TYPE_STRING, G_TYPE_STRING, G_TYPE_POINTER);
  tree = gtk_tree_view_new_with_model (GTK_TREE_MODEL (td->store));
  td->tree = tree;
  g_object_unref (td->store);

  /* Status first: a word plus a colour so the enabled state is visible without
   * selecting a row. The colour is derived from the word by a cell data
   * function; storing it as a model column would duplicate information that
   * can go out of sync. */
  renderer = gtk_cell_renderer_text_new ();
  g_object_set (renderer, "weight", PANGO_WEIGHT_BOLD, NULL);
  col = gtk_tree_view_column_new_with_attributes (_("Status"), renderer, "text", COL_STATUS, NULL);
  gtk_tree_view_column_set_cell_data_func (GTK_TREE_VIEW_COLUMN (col), renderer,
                                           status_cell_data_func, NULL, NULL);
  gtk_tree_view_append_column (GTK_TREE_VIEW (tree), col);

  renderer = gtk_cell_renderer_text_new ();
  col = gtk_tree_view_column_new_with_attributes (_("Reminder"), renderer, "text", COL_NAME, NULL);
  gtk_tree_view_append_column (GTK_TREE_VIEW (tree), col);
  renderer = gtk_cell_renderer_text_new ();
  col = gtk_tree_view_column_new_with_attributes (_("Time"), renderer, "text", COL_TIME, NULL);
  gtk_tree_view_append_column (GTK_TREE_VIEW (tree), col);
  renderer = gtk_cell_renderer_text_new ();
  col = gtk_tree_view_column_new_with_attributes (_("Type"), renderer, "text", COL_KIND, NULL);
  gtk_tree_view_append_column (GTK_TREE_VIEW (tree), col);
  renderer = gtk_cell_renderer_text_new ();
  col = gtk_tree_view_column_new_with_attributes (_("Command"), renderer, "text", COL_COMMAND, NULL);
  gtk_tree_view_append_column (GTK_TREE_VIEW (tree), col);
  gtk_container_add (GTK_CONTAINER (sw), tree);

  sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (tree));
  g_signal_connect (sel, "changed", G_CALLBACK (on_selection_changed), td);

  buttonbox = gtk_button_box_new (GTK_ORIENTATION_VERTICAL);
  gtk_button_box_set_layout (GTK_BUTTON_BOX (buttonbox), GTK_BUTTONBOX_START);
  gtk_box_set_spacing (GTK_BOX (buttonbox), 6);
  gtk_box_pack_start (GTK_BOX (hbox), buttonbox, FALSE, FALSE, 0);

  button = gtk_button_new_with_label (_("Add"));
  g_signal_connect (button, "clicked", G_CALLBACK (on_add_clicked), td);
  gtk_box_pack_start (GTK_BOX (buttonbox), button, FALSE, FALSE, 0);
  button = gtk_button_new_with_label (_("Edit"));
  g_signal_connect (button, "clicked", G_CALLBACK (on_edit_clicked), td);
  gtk_box_pack_start (GTK_BOX (buttonbox), button, FALSE, FALSE, 0);
  button = gtk_button_new_with_label (_("Remove"));
  g_signal_connect (button, "clicked", G_CALLBACK (on_remove_clicked), td);
  gtk_box_pack_start (GTK_BOX (buttonbox), button, FALSE, FALSE, 0);
  button = gtk_button_new_with_label (_("Start/Stop"));
  g_signal_connect (button, "clicked", G_CALLBACK (on_start_stop_clicked), td);
  gtk_box_pack_start (GTK_BOX (buttonbox), button, FALSE, FALSE, 0);

  sep = gtk_separator_new (GTK_ORIENTATION_HORIZONTAL);
  gtk_box_pack_start (GTK_BOX (vbox), sep, FALSE, FALSE, 0);

  /* Global options */
  cb = gtk_check_button_new_with_label (_("Don't show a dialog if a command is set"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (cb),
      chronoguard_alarm_engine_get_nowin_if_command (engine));
  g_signal_connect (cb, "toggled", G_CALLBACK (on_nowin_toggled), td);
  gtk_box_pack_start (GTK_BOX (vbox), cb, FALSE, FALSE, 0);

  cb = gtk_check_button_new_with_label (_("Use a default command"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (cb),
      chronoguard_alarm_engine_get_use_global_command (engine));
  g_signal_connect (cb, "toggled", G_CALLBACK (on_useglobal_toggled), td);
  gtk_box_pack_start (GTK_BOX (vbox), cb, FALSE, FALSE, 0);

  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_margin_start (hbox, 24);
  label = gtk_label_new (_("Default command:"));
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  {
    GtkWidget *entry = gtk_entry_new ();
    gtk_entry_set_text (GTK_ENTRY (entry), chronoguard_alarm_engine_get_global_command (engine));
    g_signal_connect (entry, "changed", G_CALLBACK (on_globalcmd_changed), td);
    gtk_box_pack_start (GTK_BOX (hbox), entry, TRUE, TRUE, 0);
  }
  gtk_box_pack_start (GTK_BOX (vbox), hbox, FALSE, FALSE, 0);

  cb = gtk_check_button_new_with_label (_("Repeat the alarm command"));
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (cb),
      chronoguard_alarm_engine_get_repeat_command (engine));
  g_signal_connect (cb, "toggled", G_CALLBACK (on_repeat_toggled), td);
  gtk_box_pack_start (GTK_BOX (vbox), cb, FALSE, FALSE, 0);

  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_margin_start (hbox, 24);
  label = gtk_label_new (_("Repetitions:"));
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  {
    GtkWidget *spin = gtk_spin_button_new_with_range (1, 50, 1);
    gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin),
        chronoguard_alarm_engine_get_repetitions (engine));
    g_signal_connect (spin, "value-changed", G_CALLBACK (on_spin_repetitions_changed), td);
    gtk_box_pack_start (GTK_BOX (hbox), spin, FALSE, FALSE, 0);
  }
  label = gtk_label_new (_("Interval (sec):"));
  gtk_box_pack_start (GTK_BOX (hbox), label, FALSE, FALSE, 0);
  {
    GtkWidget *spin = gtk_spin_button_new_with_range (1, 600, 1);
    gtk_spin_button_set_value (GTK_SPIN_BUTTON (spin),
        chronoguard_alarm_engine_get_repeat_interval (engine));
    g_signal_connect (spin, "value-changed", G_CALLBACK (on_spin_interval_changed), td);
    gtk_box_pack_start (GTK_BOX (hbox), spin, FALSE, FALSE, 0);
  }
  gtk_box_pack_start (GTK_BOX (vbox), hbox, FALSE, FALSE, 0);

  refresh_alarm_store (td);

  /* The tab data is freed by on_tree_destroy(), and the 1s tick keeps the
   * countdown column live while the dialog stays open. */
  g_signal_connect (tree, "destroy", G_CALLBACK (on_tree_destroy), td);
  td->refresh_id = g_timeout_add (1000, on_refresh_tick, td);

  /* The other configuration tabs show each widget individually; this tab is
   * built in one go, so make sure the whole page (and all its children) is
   * realized and visible when the notebook page is appended. */
  gtk_widget_show_all (vbox);
  return vbox;
}
