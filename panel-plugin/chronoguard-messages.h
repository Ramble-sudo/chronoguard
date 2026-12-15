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

/* Free a group that was allocated on the heap (the struct, its name and its
 * texts). Use this only for pointers from chronoguard_messages_group_new().
 *
 * A group stored inside a GArray is NOT such a pointer: it lives in the
 * array's own block, so freeing it as a heap object corrupts the heap. For
 * those use _group_clear(), which releases the contents and leaves the
 * struct itself to the array. Mixing the two up is what made the plugin
 * disappear from the panel with "free(): invalid pointer". */
void    chronoguard_messages_group_free  (ChronoGuardMessageGroup *group);

/* Release a group's contents without touching the struct. Safe to call on a
 * group held inside a GArray (e.g. before g_array_remove_index, or in a
 * GArray clear func). Leaves the struct zeroed so a second call is harmless. */
void    chronoguard_messages_group_clear (ChronoGuardMessageGroup *group);

/* Append messages from a UTF-8 text file to the group. Returns the number of
 * messages added, or -1 when the file could not be read.
 *
 * A line containing only "---" (or "===") is an explicit separator: the text
 * between two separators becomes ONE message, newlines included, so a poem or
 * a multi-line paragraph stays together. Leading and trailing blank lines of
 * each block are dropped, internal ones are kept.
 *
 * When the file has NO separator line, the historical behaviour applies:
 * every non-empty line is one message. That keeps old quote files working. */
gint    chronoguard_messages_import_file (ChronoGuardMessageGroup *group,
                                          const gchar             *path,
                                          GError                 **error);

/* Pick one message at random from all enabled groups. Returns a newly
 * allocated string, or NULL when no enabled group has any text. */
gchar * chronoguard_messages_pick_random  (GArray         *groups);

/* TRUE when at least one enabled group has at least one text. */
gboolean chronoguard_messages_any_enabled (GArray         *groups);

/* Total number of texts across all enabled groups. Used to weight the draw
 * between the built-in messages and the user's own groups. */
guint    chronoguard_messages_enabled_count (GArray       *groups);

G_END_DECLS

#endif /* !__CHRONOGUARD_MESSAGES_H__ */
