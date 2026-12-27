/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2006 Jannis Pohlmann <jannis@xfce.org>
 * Copyright (c) 2010 Florian Rivoal <frivoal@xfce.org>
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

#ifndef __TIME_OUT_LOCK_SCREEN_H__
#define __TIME_OUT_LOCK_SCREEN_H__

#include <glib-object.h>

G_BEGIN_DECLS

#define TIME_OUT_TYPE_LOCK_SCREEN (time_out_lock_screen_get_type())
G_DECLARE_FINAL_TYPE (TimeOutLockScreen, time_out_lock_screen, TIME_OUT, LOCK_SCREEN, GObject)

/* Display language for the break window only. AUTO follows the system locale
 * via gettext; EN / ZH force a built-in translation so the break window can
 * differ from the rest of the desktop. */
typedef enum
{
  TIME_OUT_LANG_AUTO = 0,
  TIME_OUT_LANG_EN   = 1,
  TIME_OUT_LANG_ZH   = 2
} TimeOutLang;

TimeOutLockScreen *time_out_lock_screen_new                 (void) G_GNUC_MALLOC;
void               time_out_lock_screen_set_language         (TimeOutLockScreen *lock_screen,
                                                             TimeOutLang        lang);
gboolean           time_out_lock_screen_show                (TimeOutLockScreen *lock_screen,
                                                             gint               max_sec);
void               time_out_lock_screen_hide                (TimeOutLockScreen *lock_screen);
void               time_out_lock_screen_set_remaining       (TimeOutLockScreen *lock_screen,
                                                             gint               seconds);
void               time_out_lock_screen_set_display_seconds (TimeOutLockScreen *lock_screen,
                                                             gboolean           display_seconds);
void               time_out_lock_screen_set_display_hours   (TimeOutLockScreen *lock_screen,
                                                             gboolean           display_hours);
void               time_out_lock_screen_set_allow_postpone  (TimeOutLockScreen *lock_screen,
                                                             gboolean           allow_postpone);
void               time_out_lock_screen_set_allow_cancel    (TimeOutLockScreen *lock_screen,
                                                             gboolean           allow_cancel);
void               time_out_lock_screen_set_allow_lock      (TimeOutLockScreen *lock_screen,
                                                             gboolean           allow_lock);
void               time_out_lock_screen_show_resume         (TimeOutLockScreen *lock_screen,
                                                             gboolean           auto_resume);
void               time_out_lock_screen_set_message_index   (TimeOutLockScreen *lock_screen,
                                                             gint               index);
/* Show an arbitrary text instead of a built-in message. Passing NULL clears
 * the message. Takes precedence over set_message_index, so the caller does
 * not have to know which source it used. */
void               time_out_lock_screen_set_message_text    (TimeOutLockScreen *lock_screen,
                                                             const gchar       *text);
/* Font (family, style and size in Pango form, e.g. "Sans Bold 16") used for
 * the break message. NULL restores the built-in bold 12pt style. Works for
 * both built-in and user-supplied messages, including multi-line ones. */
void               time_out_lock_screen_set_message_font    (TimeOutLockScreen *lock_screen,
                                                             const gchar       *font_name);
/* Place the break window - or, in full-screen image mode, the message panel
 * inside it - by a percentage of the active monitor. The values are
 * percentages, not pixels, so the same setting means the same place on any
 * screen size. Both axes are measured from the *centre* of the screen and
 * describe where the *centre* of the window goes; 100% is half a screen:
 *
 *   X:  -100 = left edge,   -50 = middle of the left half,   0 = centre,
 *        +50 = middle of the right half, +100 = right edge
 *   Y:  +100 = top edge,    +50 = middle of the top half,    0 = centre,
 *        -50 = middle of the bottom half, -100 = bottom edge
 *
 * So 50% is a quarter of the screen either way from the centre, which is the
 * middle of that half. Positive Y is *up*, matching how a position is spoken
 * ("upper right") and the opposite of GTK's own y axis. The result is clamped
 * so the window never leaves the monitor: at +-100 the window sits flush
 * against the edge rather than hanging half off it.
 *
 * The meaning does not change with the break action. When the action paints a
 * full-screen picture the window has to cover the monitor and cannot move, so
 * the same percentages move the message panel over the picture instead: +50,+50
 * puts it in the middle of the upper right in both layouts. */
void               time_out_lock_screen_set_window_position (TimeOutLockScreen *lock_screen,
                                                             gint               x,
                                                             gint               y);
/* Hide or show the countdown text. The window stays, the numbers go: useful
 * when the point of the break is to look away from the screen. */
void               time_out_lock_screen_set_countdown_visible (TimeOutLockScreen *lock_screen,
                                                             gboolean           visible);
/* Hide the message/countdown/buttons panel while keeping the screen cover:
 * in image mode the full-screen picture stays and only the panel goes; in the
 * plain lock-screen action only the dim full-screen cover is shown. There are
 * no buttons left, so the caller has to end the break by itself when its time
 * is up. Resets to visible when the break window is hidden. */
void               time_out_lock_screen_set_hide_content    (TimeOutLockScreen *lock_screen,
                                                             gboolean           hide);
void               time_out_lock_screen_set_opacity         (TimeOutLockScreen *lock_screen,
                                                             gdouble            opacity);
void               time_out_lock_screen_set_buttons_enabled  (TimeOutLockScreen *lock_screen,
                                                             gboolean           enabled);
/* Show `path` as the full-screen break background. `fade_ms` cross-fades from
 * the image currently on screen when it is positive; 0 swaps immediately (used
 * for the first image of a break and for previews). Every monitor switches at
 * the same time. */
void               time_out_lock_screen_set_background_image (TimeOutLockScreen *lock_screen,
                                                             const gchar       *path,
                                                             gint               fade_ms);
void               time_out_lock_screen_clear_background    (TimeOutLockScreen *lock_screen);
void               time_out_lock_screen_grab                (TimeOutLockScreen *lock_screen);
void               time_out_lock_screen_ungrab              (TimeOutLockScreen *lock_screen);

/* Show the break window with the current position, size, font and message
 * settings, without starting a break: no countdown, no keyboard grab, no
 * screen saver round trip, and the buttons are insensitive so a stray click
 * cannot cancel or postpone anything. Returns FALSE when a real break is
 * already on screen (preview would fight it) or the window cannot be shown.
 *
 * `fullscreen` previews an action that covers the screen (a break image): the
 * window is laid out over the whole monitor exactly as the break does, instead
 * of as a small positioned window. False gives the small-window preview.
 *
 * The preview closes itself after a few seconds, and any click on it closes it
 * at once. Both happen through time_out_lock_screen_stop_preview(), which is
 * safe to call when no preview is running, and which emits "preview-ended" so
 * the caller can stop anything the preview started outside this window. */
gboolean           time_out_lock_screen_show_preview        (TimeOutLockScreen *lock_screen,
                                                             gint               max_sec,
                                                             gboolean           fullscreen);
gboolean           time_out_lock_screen_preview_active      (TimeOutLockScreen *lock_screen);
void               time_out_lock_screen_stop_preview        (TimeOutLockScreen *lock_screen);

G_END_DECLS

#endif /* !__TIME_OUT_LOCK_SCREEN_H__ */
