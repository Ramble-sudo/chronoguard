/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 The Xfce development team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * The set of images a break can show. Three sources are merged:
 *
 *   - the single image the "Show an image" action used before rotation
 *     existed, so existing configurations keep working untouched;
 *   - an optional directory, scanned for image files;
 *   - an optional explicit list of files.
 *
 * Duplicates are dropped and the result is sorted, so a directory and a list
 * that overlap do not show the same picture twice, and the order does not
 * change between sessions.
 */

#ifndef __CHRONOGUARD_IMAGES_H__
#define __CHRONOGUARD_IMAGES_H__

#include <glib.h>

G_BEGIN_DECLS

/* Collect every usable image path from the three sources.
 *
 * single_file may be NULL or empty. directory may be NULL or empty, in which
 * case it is not scanned. file_list is a newline-separated list of paths (the
 * format the settings dialog writes) and may be NULL. Returns a newly
 * allocated, sorted GPtrArray of gchar* with no duplicates; the array is
 * never NULL, it is simply empty when nothing was configured. */
GPtrArray *chronoguard_images_collect     (const gchar *single_file,
                                           const gchar *directory,
                                           const gchar *file_list);

/* TRUE when the path has an extension a GdkPixbuf loader is likely to
 * handle. The check is by extension rather than by loading every file: a
 * directory of holiday photos should not be decoded just to build a list. */
gboolean   chronoguard_images_is_supported (const gchar *path);

G_END_DECLS

#endif /* !__CHRONOGUARD_IMAGES_H__ */
