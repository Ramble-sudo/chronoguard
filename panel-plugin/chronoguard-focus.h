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

/* TRUE when class_name looks like a web browser.
 *
 * No longer used to decide busyness: a browser is treated like any other
 * application, so it counts while fullscreen or while audio is playing and
 * not merely because it is in front. Kept as a public helper because the
 * distinction is still useful and callers outside this file may want it. */
gboolean chronoguard_focus_class_is_browser  (const gchar *class_name);

/* The built-in default application list. Caller must not free it. */
const gchar *chronoguard_focus_default_list  (void);

/* The list shipped before browsers were dropped from the default. Only for
 * recognising an unedited saved list during migration; never write it back. */
const gchar *chronoguard_focus_legacy_default_list (void);

/* TRUE when class_name belongs to a document viewer (evince, okular, ...).
 * Such a window going fullscreen is reading, not a presentation, so it does
 * not hold the countdown. */
gboolean chronoguard_focus_class_is_document_viewer (const gchar *class_name);

/* TRUE when the user has typed or clicked recently (within
 * CHRONOGUARD_ACTIVE_WINDOW_SECONDS). Used to keep a listed application from
 * holding the countdown merely because it is the foreground window: a Zoom
 * window left open while the user reads a book is not an interruption. */
gboolean chronoguard_focus_user_is_active    (void);

/* Combined check used by the plugin's one-second tick. Each flag can be
 * switched off independently from the settings dialog.
 *
 * detect_fullscreen reports busy for any fullscreen foreground window.
 * detect_audio reports busy while any playback stream is running, which is
 * what actually distinguishes a live meeting or video from a static page.
 * detect_apps reports busy for a listed application only while the user is
 * interacting with it - being open is not being busy. */
gboolean chronoguard_focus_is_busy           (const gchar *app_list,
                                               gboolean     detect_fullscreen,
                                               gboolean     detect_apps,
                                               gboolean     detect_screen_lock,
                                               gboolean     detect_audio);

void     chronoguard_focus_shutdown          (void);

G_END_DECLS

#endif /* !__CHRONOGUARD_FOCUS_H__ */
