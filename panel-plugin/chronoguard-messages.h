/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 The Xfce development team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * User-defined break message groups. A group has a name the user can change
 * and a list of texts; every enabled group takes part in the random draw
 * together with the built-in messages, so "quotes" and "gentle reminders" can
 * be kept apart in the settings dialog while both still show up during a
 * break.
 */

#ifndef __CHRONOGUARD_MESSAGES_H__
#define __CHRONOGUARD_MESSAGES_H__

#include <glib.h>

G_BEGIN_DECLS

/* One group of messages. Stored as plain data on purpose: the whole set is
 * loaded from and saved to the rc file, and nothing here needs a GTK widget
 * lifetime. */
typedef struct
{
  gchar   *name;      /* user-visible group name, e.g. "格言" */
  gboolean enabled;   /* whether the group takes part in the random draw */
  GPtrArray *texts;   /* gchar*, one per message; never NULL, may be empty */
} ChronoGuardMessageGroup;

/* Both take the panel plugin's rc path (xfce_panel_plugin_save_location).
 * The module never guesses a filename: the panel appends the plugin id, and
 * that number differs per installation. */
GArray *chronoguard_messages_load        (const gchar    *rc_path);
void    chronoguard_messages_save        (const gchar    *rc_path,
                                          GArray         *groups);
void    chronoguard_messages_free        (GArray         *groups);

ChronoGuardMessageGroup *
        chronoguard_messages_group_new   (const gchar    *name);
void    chronoguard_messages_group_free  (ChronoGuardMessageGroup *group);

/* Append every non-empty line of a UTF-8 text file to the group. Returns the
 * number of lines added, or -1 when the file could not be read. Blank lines
 * and lines that are only whitespace are skipped, and each line is trimmed. */
gint    chronoguard_messages_import_file (ChronoGuardMessageGroup *group,
                                          const gchar             *path,
                                          GError                 **error);

/* Pick one message at random from all enabled groups. Returns a newly
 * allocated string, or NULL when no enabled group has any text. */
gchar * chronoguard_messages_pick_random  (GArray         *groups);

/* TRUE when at least one enabled group has at least one text. */
gboolean chronoguard_messages_any_enabled (GArray         *groups);

G_END_DECLS

#endif /* !__CHRONOGUARD_MESSAGES_H__ */
