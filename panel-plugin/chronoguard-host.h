/* vi:set expandtab sw=2 sts=2: */
/*-
 * ChronoGuard host abstraction.
 *
 * The countdown, break actions, reminders and busy-screen detection in
 * chronoguard.c know nothing about *where* they are displayed. That used to be
 * an Xfce panel plugin, and is now also a standalone tray application. Both are
 * modelled as a "host" that owns the little countdown widget and emits the
 * same set of signals. The business code only talks to this interface, so the
 * .so plugin and the standalone executable compile from the exact same source.
 *
 * Every function here is implemented twice:
 *   - chronoguard-host-xfce.c  -> wraps XfcePanelPlugin
 *   - chronoguard-host-tray.c  -> wraps an AppIndicator / status icon
 */

#ifndef __CHRONOGUARD_HOST_H__
#define __CHRONOGUARD_HOST_H__

#include <gtk/gtk.h>

/* Opaque host. In the Xfce build it is an XfcePanelPlugin; in the standalone
 * build it is a ChronoGuardTray object. The business code only ever passes it
 * back to the functions below or uses it as a GObject for signal wiring. */
typedef gpointer ChronoGuardHost;

/* Signals a host must emit, with these exact names and payloads, so that the
 * callbacks in chronoguard.c can be connected unchanged:
 *
 *   "free-data"        (host, time_out)       host is being torn down
 *   "configure-plugin" (host, time_out)       user asked for settings
 *   "save"             (host, time_out)       settings must be flushed
 *   "about"            (host)                 user asked for About
 *   "size-changed"     (host, gint, time_out) panel size changed -> TRUE if handled
 *   "mode-changed"     (host, enum, time_out) panel orientation changed
 *
 * The tray host never emits the last two; it wires configure/about/save/free
 * to its own menu and shutdown path. */

/* The two orientations, kept as plain integers so the host interface has no
 * dependency on libxfce4panel. These values match XFCE's enum by design. */
typedef enum
{
  CHRONOGUARD_HOST_HORIZONTAL = 0,
  CHRONOGUARD_HOST_VERTICAL   = 1
} ChronoGuardHostMode;

/* ---- Configuration -------------------------------------------------- */

/* Path of the rc file that stores all settings. create=TRUE creates the
 * parent directory if needed. Returned string must be freed by the caller. */
gchar       *chronoguard_host_config_path      (ChronoGuardHost host,
                                                gboolean        create);

/* ---- Presentation --------------------------------------------------- */

/* Icon size requested by the host, in pixels. */
gint         chronoguard_host_icon_size        (ChronoGuardHost host);

/* Current layout orientation. */
ChronoGuardHostMode  chronoguard_host_get_mode (ChronoGuardHost host);

/* Attach the countdown widget (ebox) to the host container. */
void         chronoguard_host_attach           (ChronoGuardHost host,
                                                GtkWidget      *widget);

/* Apply a size request to the host's own top-level widget. */
void         chronoguard_host_set_size_request (ChronoGuardHost host,
                                                gint            width,
                                                gint            height);

/* ---- Menus ---------------------------------------------------------- */

/* Add an item to the host's context menu. */
void         chronoguard_host_menu_insert      (ChronoGuardHost host,
                                                GtkWidget      *item);

/* Ask the host to make its built-in "Settings" / "About" entries visible. */
void         chronoguard_host_menu_show_configure (ChronoGuardHost host);
void         chronoguard_host_menu_show_about    (ChronoGuardHost host);

/* Show the About dialog. Implemented once (plain GTK) in the shared code. */
void         chronoguard_show_about            (void);

/* ---- Lifecycle ------------------------------------------------------ */

/* Emit "save" and "free-data" and release the host. Called on exit by the
 * standalone program; a no-op path exists for the plugin (the panel owns it). */
void         chronoguard_host_shutdown         (ChronoGuardHost host,
                                                gpointer        time_out);

/* Install the six standard signal handlers on the host. Implemented in the
 * shared business code; each host only has to emit the signals. */
void         chronoguard_host_connect_signals  (ChronoGuardHost host,
                                                gpointer        time_out);

/* ---- Standalone front-end entry points ------------------------------ */

/* Build the shared TimeOutPlugin against a host and start all timers. The
 * Xfce build calls the same logic from its construct callback. */
gpointer     chronoguard_core_construct        (ChronoGuardHost host);

/* Update the tray label/tooltip with the current countdown text. */
void         chronoguard_tray_set_label        (const gchar    *text);

/* Register the AppIndicator used by the label mirror (standalone build). */
void         chronoguard_tray_register_indicator (gpointer     indicator);

/* Tray host lifecycle and signal emitters (standalone build). The tray object
 * is opaque here; helpers that need it take it as ChronoGuardHost. */
ChronoGuardHost chronoguard_tray_new              (void);
void            chronoguard_tray_set_indicator    (ChronoGuardHost tray,
                                                   gpointer        indicator);
void            chronoguard_tray_emit_configure   (ChronoGuardHost tray);
void            chronoguard_tray_emit_about       (ChronoGuardHost tray);
GtkWidget *      chronoguard_tray_get_menu         (ChronoGuardHost tray);

/* Standalone tray menu actions, backed by the same handlers the panel menu
 * uses. plugin is the pointer returned by chronoguard_core_construct(). */
void         chronoguard_core_action_take_break   (gpointer plugin);
void         chronoguard_core_action_reset_timer  (gpointer plugin);
void         chronoguard_core_action_add_reminder (gpointer plugin);
void         chronoguard_core_action_set_enabled  (gpointer plugin,
                                                   gboolean enabled);
gboolean     chronoguard_core_is_enabled          (gpointer plugin);

/* Set an arbitrary pointer on the host (used by the settings dialog to find
 * widgets later). Both hosts are GObjects, so this is a thin wrapper. */
void         chronoguard_host_set_data         (ChronoGuardHost host,
                                                const gchar    *key,
                                                gpointer        data);
gpointer     chronoguard_host_get_data         (ChronoGuardHost host,
                                                const gchar    *key);

#endif /* !__CHRONOGUARD_HOST_H__ */
