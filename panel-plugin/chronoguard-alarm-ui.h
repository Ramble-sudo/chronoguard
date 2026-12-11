/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 ramble
 * GPL-2.0-or-later. Derived in part from xfce4-timer-plugin (XFCE team).
 */

#ifndef __CHRONOGUARD_ALARM_UI_H__
#define __CHRONOGUARD_ALARM_UI_H__

#include <gtk/gtk.h>
#include "chronoguard-alarm.h"

G_BEGIN_DECLS

/* Open a dialog to add a new alarm. If added, the engine is updated. */
void chronoguard_alarm_ui_add   (GtkWindow              *parent,
                                 ChronoGuardAlarmEngine *engine);

/* Open a dialog to edit an existing alarm. */
void chronoguard_alarm_ui_edit  (GtkWindow              *parent,
                                 ChronoGuardAlarmEngine *engine,
                                 ChronoGuardAlarm       *alarm);

/* Called after any change made from the tab, so the owner can write the
 * settings to disk. The tab cannot do it itself: the panel plugin object is
 * what knows the rc file location. */
typedef void (*ChronoGuardSaveFunc) (gpointer user_data);

/* Build the "Timed reminders" tab content (list + buttons + global options)
 * and return its top-level widget. parent is used for modal sub-dialogs.
 * save_func may be NULL; when given, it is called after every change so a
 * Start/Stop or an added reminder survives a restart. */
GtkWidget *chronoguard_alarm_ui_build_tab (ChronoGuardAlarmEngine *engine,
                                           GtkWindow              *parent,
                                           ChronoGuardSaveFunc     save_func,
                                           gpointer                save_data);

G_END_DECLS

#endif /* !__CHRONOGUARD_ALARM_UI_H__ */
