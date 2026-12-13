/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2026 The Xfce development team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 *
 * Focus / "busy scene" detection for the break countdown. A busy scene is
 * a fullscreen window (video, slideshow, screen share), a window whose
 * WM_CLASS matches a user-editable list (meeting apps, media players), an
 * active screensaver / screen lock, or any running audio stream. On
 * Wayland, or when libX11 is disabled, detection degrades to "never busy"
 * so the countdown keeps running exactly as it did before this feature
 * existed.
 */

#ifndef __CHRONOGUARD_FOCUS_H__
#define __CHRONOGUARD_FOCUS_H__

#include <glib.h>

G_BEGIN_DECLS

/* Comma- or semicolon-separated application names matched against WM_CLASS.
 * Matching is case-insensitive and token based: the class name is split on
 * non-alphanumeric characters and a list entry matches only when it lines up
 * with whole tokens ("obs" matches class "obs" or "obs-studio", but not
 * "Obsidian"; "chrome" matches "google-chrome"). */
gchar   *chronoguard_focus_get_active_class  (void);
gboolean chronoguard_focus_is_fullscreen     (void);
gboolean chronoguard_focus_is_screen_locked  (void);

/* Pure matching helper, exported so it can be unit-tested without X11.
 * list may be NULL. Returns TRUE when class_name matches a non-empty token
 * from list on token boundaries (case-insensitive). */
gboolean chronoguard_focus_class_matches     (const gchar *class_name,
                                              const gchar *list);

/* TRUE when class_name looks like a web browser. Browsers are only treated
 * as busy while a fullscreen window is showing, because an ordinary browser
 * window may just as well be a documentation page or a ticket. */
gboolean chronoguard_focus_class_is_browser  (const gchar *class_name);

/* The built-in default application list. Caller must not free it. */
const gchar *chronoguard_focus_default_list  (void);

/* Combined check used by the plugin's one-second tick. Each flag can be
 * switched off independently from the settings dialog.
 *
 * detect_apps additionally requires the window to be fullscreen when the
 * matching class belongs to a browser. detect_audio reports busy while any
 * playback stream is running, which is what actually distinguishes a video
 * or an online meeting from a static page. */
gboolean chronoguard_focus_is_busy           (const gchar *app_list,
                                               gboolean     detect_fullscreen,
                                               gboolean     detect_apps,
                                               gboolean     detect_screen_lock,
                                               gboolean     detect_audio);

void     chronoguard_focus_shutdown          (void);

G_END_DECLS

#endif /* !__CHRONOGUARD_FOCUS_H__ */
