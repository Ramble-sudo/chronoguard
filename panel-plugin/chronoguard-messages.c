/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 The Xfce development team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * User-defined break message groups. See chronoguard-messages.h.
 *
 * Persisted layout: one rc group per message group, named "message-group-N",
 * so adding or removing a group never renumbers the others and an unreadable
 * group can be skipped without losing the rest. Group 0 is not special - the
 * built-in messages live in code, not here.
 *
 *   [message-group-0]
 *   name=格言
 *   enabled=true
 *   text0=第一句
 *   text1=第二句
 *
 * The textN keys are used instead of one delimited blob because a message may
 * legitimately contain commas, semicolons or newlines, and escaping those in
 * a single string is where "my text got cut in half" bugs come from.
 */

#include "chronoguard-messages.h"

#include <libxfce4util/libxfce4util.h>
#include <string.h>

#define GROUP_GROUP_PREFIX  "message-group-"
#define GROUP_KEY_NAME      "name"
#define GROUP_KEY_ENABLED   "enabled"
#define GROUP_KEY_TEXT      "text"

/* g_array_set_clear_func needs a single-argument destructor; the public one
 * takes the same pointer but is declared separately for readability. */
static void
group_free_in_array (gpointer data)
{
  /* data points inside the GArray's own block, so only the contents may be
   * released here - not the struct. */
  chronoguard_messages_group_clear (data);
}

/* Sort the numeric suffixes as numbers so group 10 follows group 9 instead of
 * group 1. Falls back to a string compare for anything non-numeric. */
static gint
index_compare (gconstpointer a,
               gconstpointer b)
{
  const gchar *sa = *(const gchar * const *) a;
  const gchar *sb = *(const gchar * const *) b;
  gchar       *end_a = NULL;
  gchar       *end_b = NULL;
  glong        na;
  glong        nb;

  na = g_ascii_strtoll (sa, &end_a, 10);
  nb = g_ascii_strtoll (sb, &end_b, 10);

  if (end_a != sa && end_b != sb)
    {
      if (na != nb)
        return na < nb ? -1 : 1;
    }

  return g_strcmp0 (sa, sb);
}

ChronoGuardMessageGroup *
chronoguard_messages_group_new (const gchar *name)
{
  ChronoGuardMessageGroup *group = g_new0 (ChronoGuardMessageGroup, 1);

  group->name = g_strdup (name != NULL ? name : "");
  group->enabled = TRUE;
  group->texts = g_ptr_array_new_with_free_func (g_free);
  return group;
}

/* Release the contents of a group but not the struct itself. The struct may
 * live inside a GArray, where it is not a heap allocation of its own: calling
 * g_free() on it is an invalid free and aborts the process. Zeroing after
 * freeing makes a second call a no-op, which the clear func relies on. */
void
chronoguard_messages_group_clear (ChronoGuardMessageGroup *group)
{
  if (group == NULL)
    return;

  g_free (group->name);
  group->name = NULL;

  if (group->texts != NULL)
    {
      g_ptr_array_free (group->texts, TRUE);
      group->texts = NULL;
    }

  group->enabled = FALSE;
}

/* Free a group allocated by chronoguard_messages_group_new(). Only for heap
 * pointers - see the note on _group_clear(). */
void
chronoguard_messages_group_free (ChronoGuardMessageGroup *group)
{
  if (group == NULL)
    return;

  chronoguard_messages_group_clear (group);
  g_free (group);
}

void
chronoguard_messages_free (GArray *groups)
{
  if (groups != NULL)
    g_array_free (groups, TRUE);
}

/* Read every message-group-* group out of the rc file. Groups are collected
 * into a temporary hash keyed by the numeric suffix so they come out in the
 * order they were written rather than in hash order. */
GArray *
chronoguard_messages_load (const gchar *rc_path)
{
  GArray       *groups;
  XfceRc       *rc;
  gchar       **group_names;
  gint          i;
  GHashTable   *by_index;
  GList        *indices;
  GList        *lp;

  groups = g_array_new (FALSE, FALSE, sizeof (ChronoGuardMessageGroup));
  g_array_set_clear_func (groups, (GDestroyNotify) group_free_in_array);

  if (rc_path == NULL)
    return groups;

  rc = xfce_rc_simple_open (rc_path, TRUE);
  if (rc == NULL)
    return groups;

  group_names = xfce_rc_get_groups (rc);
  by_index = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);

  for (i = 0; group_names != NULL && group_names[i] != NULL; i++)
    {
      const gchar *suffix;

      if (!g_str_has_prefix (group_names[i], GROUP_GROUP_PREFIX))
        continue;

      suffix = group_names[i] + strlen (GROUP_GROUP_PREFIX);
      g_hash_table_insert (by_index, g_strdup (suffix),
                           g_strdup (group_names[i]));
    }

  indices = g_list_sort (g_hash_table_get_keys (by_index), index_compare);

  for (lp = indices; lp != NULL; lp = lp->next)
    {
      const gchar *group_name = g_hash_table_lookup (by_index, lp->data);
      ChronoGuardMessageGroup *group;
      gint         t;

      xfce_rc_set_group (rc, group_name);

      group = chronoguard_messages_group_new (
          xfce_rc_read_entry (rc, GROUP_KEY_NAME, ""));
      group->enabled = xfce_rc_read_bool_entry (rc, GROUP_KEY_ENABLED, TRUE);

      for (t = 0; ; t++)
        {
          gchar        key[32];
          const gchar *text;

          g_snprintf (key, sizeof key, "%s%d", GROUP_KEY_TEXT, t);
          text = xfce_rc_read_entry (rc, key, NULL);
          if (text == NULL)
            break;
          g_ptr_array_add (group->texts, g_strdup (text));
        }

      g_array_append_val (groups, *group);
      g_free (group);
    }

  g_list_free (indices);
  g_hash_table_destroy (by_index);
  g_strfreev (group_names);
  xfce_rc_close (rc);

  return groups;
}

/* Write all groups back. The whole message-group-* namespace is cleared first
 * so deleting a group or a text really removes it instead of leaving a stale
 * key that comes back on the next load. */
void
chronoguard_messages_save (const gchar *rc_path,
                           GArray      *groups)
{
  XfceRc  *rc;
  gchar  **existing;
  gint    i;
  guint   g;

  if (rc_path == NULL)
    return;

  rc = xfce_rc_simple_open (rc_path, FALSE);
  if (rc == NULL)
    return;

  existing = xfce_rc_get_groups (rc);
  for (i = 0; existing != NULL && existing[i] != NULL; i++)
    {
      if (g_str_has_prefix (existing[i], GROUP_GROUP_PREFIX))
        xfce_rc_delete_group (rc, existing[i], FALSE);
    }
  g_strfreev (existing);

  for (g = 0; groups != NULL && g < groups->len; g++)
    {
      ChronoGuardMessageGroup *group = &g_array_index (groups,
                                                       ChronoGuardMessageGroup, g);
      gchar    group_name[64];
      guint    t;

      g_snprintf (group_name, sizeof group_name, "%s%u", GROUP_GROUP_PREFIX, g);
      xfce_rc_set_group (rc, group_name);
      xfce_rc_write_entry (rc, GROUP_KEY_NAME, group->name != NULL ? group->name : "");
      xfce_rc_write_bool_entry (rc, GROUP_KEY_ENABLED, group->enabled);

      for (t = 0; t < group->texts->len; t++)
        {
          gchar key[32];

          g_snprintf (key, sizeof key, "%s%u", GROUP_KEY_TEXT, t);
          xfce_rc_write_entry (rc, key,
                               (const gchar *) g_ptr_array_index (group->texts, t));
        }
    }

  xfce_rc_close (rc);
}

/* True for a line that is nothing but a separator marker. Both markers are
 * accepted because people reach for either one; "---" is the one shown in the
 * UI hint. */
static gboolean
is_message_separator (const gchar *line)
{
  gchar    *trimmed;
  gboolean  result;

  if (line == NULL)
    return FALSE;

  trimmed = g_strstrip (g_strdup (line));
  result = (g_strcmp0 (trimmed, "---") == 0 ||
            g_strcmp0 (trimmed, "===") == 0);
  g_free (trimmed);
  return result;
}

/* Turn the accumulated block of trimmed lines into one message. Blank lines
 * at the edges are dropped; blank lines inside the block (between stanzas of
 * a poem, say) are kept. The block is emptied so it can be reused. */
static void
append_message_block (ChronoGuardMessageGroup *group,
                      GPtrArray               *block,
                      gint                    *added)
{
  guint     start = 0;
  guint     end = block->len;
  guint     i;
  GString  *joined;

  while (start < end &&
         ((const gchar *) g_ptr_array_index (block, start))[0] == '\0')
    start++;
  while (end > start &&
         ((const gchar *) g_ptr_array_index (block, end - 1))[0] == '\0')
    end--;

  if (start == end)
    {
      g_ptr_array_set_size (block, 0);
      return;
    }

  joined = g_string_new (NULL);
  for (i = start; i < end; i++)
    {
      if (i > start)
        g_string_append_c (joined, '\n');
      g_string_append (joined,
                       (const gchar *) g_ptr_array_index (block, i));
    }

  g_ptr_array_add (group->texts, g_string_free (joined, FALSE));
  (*added)++;
  g_ptr_array_set_size (block, 0);
}

/* Append messages from a UTF-8 file. Reading the whole file and splitting on
 * newlines keeps \r\n, \n and a missing final newline all working without a
 * per-byte state machine.
 *
 * Files with an explicit "---" separator are grouped into multi-line
 * messages; files without one keep the old one-line-per-message behaviour. */
gint
chronoguard_messages_import_file (ChronoGuardMessageGroup *group,
                                  const gchar             *path,
                                  GError                 **error)
{
  gchar   *contents = NULL;
  gchar  **lines;
  gboolean delimited = FALSE;
  gint     added = 0;
  gint     i;

  g_return_val_if_fail (group != NULL, -1);
  g_return_val_if_fail (path != NULL, -1);

  if (!g_file_get_contents (path, &contents, NULL, error))
    return -1;

  if (!g_utf8_validate (contents, -1, NULL))
    {
      /* Fall back to the locale encoding rather than refusing the file: a
       * plain "quotes.txt" written by an older editor is usually not UTF-8
       * and the user has no way to know. */
      gchar *converted = g_locale_to_utf8 (contents, -1, NULL, NULL, NULL);

      if (converted == NULL)
        {
          g_free (contents);
          g_set_error_literal (error, G_CONVERT_ERROR,
                               G_CONVERT_ERROR_ILLEGAL_SEQUENCE,
                               "cannot decode the file as UTF-8 or the locale encoding");
          return -1;
        }
      g_free (contents);
      contents = converted;
    }

  /* A UTF-8 BOM at the start would otherwise become part of the first line. */
  if (g_str_has_prefix (contents, "\xEF\xBB\xBF"))
    memmove (contents, contents + 3, strlen (contents + 3) + 1);

  lines = g_strsplit (contents, "\n", -1);

  for (i = 0; lines[i] != NULL; i++)
    {
      if (is_message_separator (lines[i]))
        {
          delimited = TRUE;
          break;
        }
    }

  if (delimited)
    {
      GPtrArray *block = g_ptr_array_new_with_free_func (g_free);

      for (i = 0; ; i++)
        {
          gchar *line;

          if (lines[i] == NULL || is_message_separator (lines[i]))
            {
              append_message_block (group, block, &added);
              if (lines[i] == NULL)
                break;
              continue;
            }

          line = g_strstrip (g_strdup (lines[i]));
          g_ptr_array_add (block, line);
        }

      g_ptr_array_unref (block);
    }
  else
    {
      for (i = 0; lines[i] != NULL; i++)
        {
          gchar *line = g_strstrip (lines[i]);

          if (*line == '\0')
            continue;

          g_ptr_array_add (group->texts, g_strdup (line));
          added++;
        }
    }

  g_strfreev (lines);
  g_free (contents);
  return added;
}

gboolean
chronoguard_messages_any_enabled (GArray *groups)
{
  guint g;

  for (g = 0; groups != NULL && g < groups->len; g++)
    {
      ChronoGuardMessageGroup *group = &g_array_index (groups,
                                                       ChronoGuardMessageGroup, g);
      if (group->enabled && group->texts->len > 0)
        return TRUE;
    }

  return FALSE;
}

guint
chronoguard_messages_enabled_count (GArray *groups)
{
  guint total = 0;
  guint g;

  for (g = 0; groups != NULL && g < groups->len; g++)
    {
      ChronoGuardMessageGroup *group = &g_array_index (groups,
                                                       ChronoGuardMessageGroup, g);
      if (group->enabled)
        total += group->texts->len;
    }

  return total;
}

gchar *
chronoguard_messages_pick_random (GArray *groups)
{
  guint total = 0;
  guint g;
  guint pick;

  for (g = 0; groups != NULL && g < groups->len; g++)
    {
      ChronoGuardMessageGroup *group = &g_array_index (groups,
                                                       ChronoGuardMessageGroup, g);
      if (group->enabled)
        total += group->texts->len;
    }

  if (total == 0)
    return NULL;

  pick = g_random_int_range (0, (gint) total);

  for (g = 0; groups != NULL && g < groups->len; g++)
    {
      ChronoGuardMessageGroup *group = &g_array_index (groups,
                                                       ChronoGuardMessageGroup, g);
      if (!group->enabled)
        continue;

      if (pick < group->texts->len)
        return g_strdup ((const gchar *) g_ptr_array_index (group->texts, pick));

      pick -= group->texts->len;
    }

  return NULL;
}
