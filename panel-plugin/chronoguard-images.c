/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 The Xfce development team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * The set of images a break can show. See chronoguard-images.h.
 */

#include "chronoguard-images.h"

#include <string.h>

/* Extensions GdkPixbuf loads out of the box for the common desktop installs.
 * Kept as a list rather than asking GdkPixbuf for its formats because the
 * answer depends on which loaders happen to be installed, and building the
 * list must not decode anything. */
static const gchar * const supported_extensions[] = {
  "png", "jpg", "jpeg", "jpe", "webp", "bmp", "gif",
  "tif", "tiff", "svg", "svgz", "ico", "pnm", "ppm", "pgm", "tga", NULL
};

gboolean
chronoguard_images_is_supported (const gchar *path)
{
  const gchar *dot;
  gchar       *ext;
  gboolean     ok = FALSE;
  gint         i;

  if (path == NULL)
    return FALSE;

  dot = strrchr (path, '.');
  if (dot == NULL || dot[1] == '\0')
    return FALSE;

  ext = g_ascii_strdown (dot + 1, -1);
  for (i = 0; supported_extensions[i] != NULL && !ok; i++)
    {
      if (strcmp (ext, supported_extensions[i]) == 0)
        ok = TRUE;
    }
  g_free (ext);
  return ok;
}

static gboolean
path_is_regular_file (const gchar *path)
{
  return g_file_test (path, G_FILE_TEST_IS_REGULAR);
}

static void
add_if_image (GPtrArray   *out,
              const gchar *path)
{
  if (path == NULL || *path == '\0')
    return;

  if (!path_is_regular_file (path))
    return;

  if (!chronoguard_images_is_supported (path))
    return;

  g_ptr_array_add (out, g_strdup (path));
}

/* Scan one directory, non-recursively. Recursing would let a home directory
 * be walked by accident when the user picks the wrong folder, and the images
 * for a break are not worth that risk. */
static void
scan_directory (GPtrArray   *out,
                const gchar *directory)
{
  GDir        *dir;
  const gchar *name;

  dir = g_dir_open (directory, 0, NULL);
  if (dir == NULL)
    return;

  while ((name = g_dir_read_name (dir)) != NULL)
    {
      gchar *full;

      if (name[0] == '.')
        continue;
      if (!chronoguard_images_is_supported (name))
        continue;

      full = g_build_filename (directory, name, NULL);
      add_if_image (out, full);
      g_free (full);
    }

  g_dir_close (dir);
}

static gint
path_compare (gconstpointer a,
              gconstpointer b)
{
  return g_strcmp0 (*(const gchar * const *) a, *(const gchar * const *) b);
}

GPtrArray *
chronoguard_images_collect (const gchar *single_file,
                            const gchar *directory,
                            const gchar *file_list)
{
  GPtrArray *out = g_ptr_array_new_with_free_func (g_free);
  GPtrArray *unique;
  GHashTable *seen;
  guint      i;

  add_if_image (out, single_file);

  if (directory != NULL && *directory != '\0' &&
      g_file_test (directory, G_FILE_TEST_IS_DIR))
    scan_directory (out, directory);

  if (file_list != NULL && *file_list != '\0')
    {
      gchar **lines = g_strsplit (file_list, "\n", -1);

      for (i = 0; lines[i] != NULL; i++)
        {
          gchar *line = g_strstrip (lines[i]);

          if (*line != '\0')
            add_if_image (out, line);
        }
      g_strfreev (lines);
    }

  /* Drop duplicates while keeping the sort stable, then sort by path so the
   * directory listing order (which the filesystem does not guarantee) cannot
   * reshuffle the rotation between sessions. */
  seen = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
  unique = g_ptr_array_new_with_free_func (g_free);

  g_ptr_array_sort (out, path_compare);
  for (i = 0; i < out->len; i++)
    {
      const gchar *p = g_ptr_array_index (out, i);

      if (g_hash_table_contains (seen, p))
        continue;

      g_hash_table_add (seen, g_strdup (p));
      g_ptr_array_add (unique, g_strdup (p));
    }

  g_hash_table_destroy (seen);
  g_ptr_array_free (out, TRUE);
  return unique;
}
