/* vi:set expandtab sw=2 sts=2: */
/*-
 * Xfce panel implementation of the ChronoGuard host interface.
 *
 * Every function here is a thin wrapper around the corresponding
 * xfce_panel_plugin_* call. Keeping the panel API in this one file is what
 * lets chronoguard.c compile unchanged into the standalone executable.
 */

#include <gtk/gtk.h>
#include <libxfce4panel/libxfce4panel.h>

#include "chronoguard-host.h"

gchar *
chronoguard_host_config_path (ChronoGuardHost host,
                              gboolean        create)
{
  return xfce_panel_plugin_save_location (XFCE_PANEL_PLUGIN (host), create);
}

gint
chronoguard_host_icon_size (ChronoGuardHost host)
{
  return xfce_panel_plugin_get_icon_size (XFCE_PANEL_PLUGIN (host));
}

ChronoGuardHostMode
chronoguard_host_get_mode (ChronoGuardHost host)
{
  if (xfce_panel_plugin_get_mode (XFCE_PANEL_PLUGIN (host)) ==
      XFCE_PANEL_PLUGIN_MODE_HORIZONTAL)
    return CHRONOGUARD_HOST_HORIZONTAL;
  return CHRONOGUARD_HOST_VERTICAL;
}

void
chronoguard_host_attach (ChronoGuardHost host,
                         GtkWidget      *widget)
{
  gtk_container_add (GTK_CONTAINER (host), widget);
}

void
chronoguard_host_set_size_request (ChronoGuardHost host,
                                   gint            width,
                                   gint            height)
{
  gtk_widget_set_size_request (GTK_WIDGET (host), width, height);
}

void
chronoguard_host_menu_insert (ChronoGuardHost host,
                              GtkWidget      *item)
{
  xfce_panel_plugin_menu_insert_item (XFCE_PANEL_PLUGIN (host),
                                      GTK_MENU_ITEM (item));
}

void
chronoguard_host_menu_show_configure (ChronoGuardHost host)
{
  xfce_panel_plugin_menu_show_configure (XFCE_PANEL_PLUGIN (host));
}

void
chronoguard_host_menu_show_about (ChronoGuardHost host)
{
  xfce_panel_plugin_menu_show_about (XFCE_PANEL_PLUGIN (host));
}

void
chronoguard_host_shutdown (ChronoGuardHost host,
                           gpointer        time_out)
{
  /* The panel owns the plugin lifetime and emits free-data itself on unload.
   * Nothing to do here for the plugin build. */
  (void) host;
  (void) time_out;
}

void
chronoguard_host_set_data (ChronoGuardHost host,
                           const gchar    *key,
                           gpointer        data)
{
  g_object_set_data (G_OBJECT (host), key, data);
}

gpointer
chronoguard_host_get_data (ChronoGuardHost host,
                           const gchar    *key)
{
  return g_object_get_data (G_OBJECT (host), key);
}

/* The Xfce panel already shows the countdown in its own label; no tray to
 * mirror it onto. */
void
chronoguard_tray_set_label (const gchar *text)
{
  (void) text;
}
