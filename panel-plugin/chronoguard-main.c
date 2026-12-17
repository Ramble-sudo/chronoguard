/* vi:set expandtab sw=2 sts=2: */
/*-
 * Standalone ChronoGuard executable.
 *
 * This is the "no panel" front-end. It creates a system-tray indicator and
 * then hands control to the shared business core (chronoguard.c). Everything
 * about timing, breaks, images, video and busy-screen detection is identical
 * to the panel build; only the host around it differs.
 *
 * The core inserts its four standard menu items (Enabled / Take a break /
 * Add reminder / Reset timer) into the tray host. This file only adds the
 * entries that used to come from the panel itself: Settings, About and Quit.
 */

#include <gtk/gtk.h>
#include <libxfce4util/libxfce4util.h>   /* gettext _() macro */
#ifdef HAVE_AYATANA_APPINDICATOR
#include <libayatana-appindicator/app-indicator.h>
#else
#include <libappindicator/app-indicator.h>
#endif

#include "chronoguard.h"
#include "chronoguard-host.h"

static ChronoGuardHost tray = NULL;

/* ---- Menu callbacks for the host-level entries ----------------------- */

static void
on_settings (GtkMenuItem *item, gpointer data)
{
  (void) item;
  (void) data;
  chronoguard_tray_emit_configure (tray);
}

static void
on_about (GtkMenuItem *item, gpointer data)
{
  (void) item;
  (void) data;
  chronoguard_tray_emit_about (tray);
}

static void
on_quit (GtkMenuItem *item, gpointer data)
{
  (void) item;
  (void) data;
  gtk_main_quit ();
}

/* Append the panel-equivalent entries to the menu the core already built. */
static void
complete_menu (void)
{
  GtkWidget *menu;
  GtkWidget *item;

  menu = chronoguard_tray_get_menu (tray);
  if (menu == NULL)
    return;

  gtk_menu_shell_append (GTK_MENU_SHELL (menu),
                         gtk_separator_menu_item_new ());

  item = gtk_menu_item_new_with_label (_("Settings"));
  g_signal_connect (item, "activate", G_CALLBACK (on_settings), NULL);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  item = gtk_menu_item_new_with_label (_("About"));
  g_signal_connect (item, "activate", G_CALLBACK (on_about), NULL);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  gtk_menu_shell_append (GTK_MENU_SHELL (menu),
                         gtk_separator_menu_item_new ());

  item = gtk_menu_item_new_with_label (_("Quit"));
  g_signal_connect (item, "activate", G_CALLBACK (on_quit), NULL);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  gtk_widget_show_all (menu);
}

/* ---- Theme-aware tray icon ------------------------------------------- */

static AppIndicator *the_indicator = NULL;

static void
tray_refresh_icon (void)
{
  if (the_indicator != NULL)
    app_indicator_set_icon (the_indicator, chronoguard_break_icon_name ());
}

static void
tray_theme_changed (GObject    *settings,
                    GParamSpec *pspec,
                    gpointer    user_data)
{
  (void) settings;
  (void) pspec;
  (void) user_data;
  tray_refresh_icon ();
}

/* ---- Main ------------------------------------------------------------ */

int
main (int argc, char **argv)
{
  AppIndicator *indicator;
  GtkSettings  *settings;

  gtk_init (&argc, &argv);

  /* The business code needs a host before it can attach its widget or resolve
   * the config path. Create it first, then construct the core - this also
   * populates the tray menu with the four standard action items. */
  tray = chronoguard_tray_new ();
  chronoguard_core_construct (tray);
  complete_menu ();

  indicator = app_indicator_new ("chronoguard",
                                 chronoguard_break_icon_name (),
                                 APP_INDICATOR_CATEGORY_APPLICATION_STATUS);
  the_indicator = indicator;
  app_indicator_set_status (indicator, APP_INDICATOR_STATUS_ACTIVE);
  app_indicator_set_title (indicator, "ChronoGuard");
  app_indicator_set_icon (indicator, chronoguard_break_icon_name ());
  app_indicator_set_label (indicator, "0:00:00", "00:00:00");
  app_indicator_set_menu (indicator,
                          GTK_MENU (chronoguard_tray_get_menu (tray)));

  /* Follow light/dark theme changes while running. */
  settings = gtk_settings_get_default ();
  if (settings != NULL)
    {
      g_signal_connect (settings, "notify::gtk-theme-name",
                        G_CALLBACK (tray_theme_changed), NULL);
      g_signal_connect (settings, "notify::gtk-application-prefer-dark-theme",
                        G_CALLBACK (tray_theme_changed), NULL);
    }

  chronoguard_tray_set_indicator (tray, indicator);
  chronoguard_tray_register_indicator (indicator);

  gtk_main ();

  /* Flush settings and tear the core down cleanly. */
  chronoguard_host_shutdown (tray,
                             chronoguard_host_get_data (tray,
                                                        "chronoguard-time-out"));
  g_object_unref (G_OBJECT (tray));

  return 0;
}
