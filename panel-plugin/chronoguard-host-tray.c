/* vi:set expandtab sw=2 sts=2: */
/*-
 * Standalone (system tray) implementation of the ChronoGuard host interface.
 *
 * Where the Xfce build is loaded by the panel and handed an XfcePanelPlugin,
 * this build owns a GtkApplication, creates an AppIndicator and presents the
 * same countdown widget the panel used to host. It emits the same signals with
 * the same signatures as XfcePanelPlugin, so chronoguard.c needs no changes to
 * its signal wiring.
 */

#include <gtk/gtk.h>
#ifdef HAVE_AYATANA_APPINDICATOR
#include <libayatana-appindicator/app-indicator.h>
#else
#include <libappindicator/app-indicator.h>
#endif

#include "chronoguard-host.h"

#define CHRONOGUARD_TYPE_TRAY (chronoguard_tray_get_type ())
typedef struct _ChronoGuardTray      ChronoGuardTray;
typedef struct _ChronoGuardTrayClass ChronoGuardTrayClass;

struct _ChronoGuardTray
{
  GObject       parent;

  AppIndicator *indicator;
  GtkWidget    *menu;
  GtkWidget    *content;        /* the countdown ebox, owned but not shown */
  gchar        *config_dir;      /* XDG config directory, created on demand */
};

struct _ChronoGuardTrayClass
{
  GObjectClass parent_class;
};

GType chronoguard_tray_get_type (void);
G_DEFINE_TYPE (ChronoGuardTray, chronoguard_tray, G_TYPE_OBJECT)

#define CHRONOGUARD_TRAY(obj) \
  (G_TYPE_CHECK_INSTANCE_CAST ((obj), CHRONOGUARD_TYPE_TRAY, ChronoGuardTray))

enum
{
  SIG_FREE_DATA,
  SIG_CONFIGURE,
  SIG_SAVE,
  SIG_ABOUT,
  SIG_SIZE_CHANGED,
  SIG_MODE_CHANGED,
  N_SIGNALS
};

static guint tray_signals[N_SIGNALS];

static void
chronoguard_tray_init (ChronoGuardTray *self)
{
  self->indicator = NULL;
  self->menu = NULL;
  self->content = NULL;
  self->config_dir = NULL;
}

static void
chronoguard_tray_dispose (GObject *object)
{
  ChronoGuardTray *self = CHRONOGUARD_TRAY (object);

  if (self->indicator != NULL)
    {
      app_indicator_set_status (self->indicator, APP_INDICATOR_STATUS_PASSIVE);
      g_object_unref (self->indicator);
      self->indicator = NULL;
    }
  if (self->menu != NULL)
    {
      gtk_widget_destroy (self->menu);
      self->menu = NULL;
    }
  if (self->content != NULL)
    {
      gtk_widget_destroy (self->content);
      self->content = NULL;
    }

  G_OBJECT_CLASS (chronoguard_tray_parent_class)->dispose (object);
}

static void
chronoguard_tray_finalize (GObject *object)
{
  ChronoGuardTray *self = CHRONOGUARD_TRAY (object);

  g_free (self->config_dir);
  G_OBJECT_CLASS (chronoguard_tray_parent_class)->finalize (object);
}

static void
chronoguard_tray_class_init (ChronoGuardTrayClass *klass)
{
  GObjectClass *gobject_class = G_OBJECT_CLASS (klass);

  gobject_class->dispose = chronoguard_tray_dispose;
  gobject_class->finalize = chronoguard_tray_finalize;

  /* Signatures match XfcePanelPlugin's:
   *   free-data / configure-plugin / save / about : no params
   *   size-changed : gint size, returns gboolean
   *   mode-changed : gint mode
   * GLib appends the g_signal_connect user_data (time_out) as the last
   * argument, giving the callbacks the shape they already expect. */
  tray_signals[SIG_FREE_DATA] =
      g_signal_new ("free-data",
                    G_TYPE_FROM_CLASS (gobject_class), G_SIGNAL_RUN_LAST, 0,
                    NULL, NULL, NULL, G_TYPE_NONE, 0);
  tray_signals[SIG_CONFIGURE] =
      g_signal_new ("configure-plugin",
                    G_TYPE_FROM_CLASS (gobject_class), G_SIGNAL_RUN_LAST, 0,
                    NULL, NULL, NULL, G_TYPE_NONE, 0);
  tray_signals[SIG_SAVE] =
      g_signal_new ("save",
                    G_TYPE_FROM_CLASS (gobject_class), G_SIGNAL_RUN_LAST, 0,
                    NULL, NULL, NULL, G_TYPE_NONE, 0);
  tray_signals[SIG_ABOUT] =
      g_signal_new ("about",
                    G_TYPE_FROM_CLASS (gobject_class), G_SIGNAL_RUN_LAST, 0,
                    NULL, NULL, NULL, G_TYPE_NONE, 0);
  tray_signals[SIG_SIZE_CHANGED] =
      g_signal_new ("size-changed",
                    G_TYPE_FROM_CLASS (gobject_class), G_SIGNAL_RUN_LAST, 0,
                    NULL, NULL, NULL, G_TYPE_BOOLEAN, 1, G_TYPE_INT);
  tray_signals[SIG_MODE_CHANGED] =
      g_signal_new ("mode-changed",
                    G_TYPE_FROM_CLASS (gobject_class), G_SIGNAL_RUN_LAST, 0,
                    NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_INT);
}

/* ---- Host interface -------------------------------------------------- */

gchar *
chronoguard_host_config_path (ChronoGuardHost host,
                              gboolean        create)
{
  ChronoGuardTray *self = CHRONOGUARD_TRAY (host);

  if (self->config_dir == NULL)
    self->config_dir = g_build_filename (g_get_user_config_dir (),
                                         "chronoguard", NULL);

  if (create && g_mkdir_with_parents (self->config_dir, 0700) != 0)
    {
      g_warning ("Cannot create config directory %s", self->config_dir);
      return NULL;
    }

  return g_build_filename (self->config_dir, "chronoguard.rc", NULL);
}

gint
chronoguard_host_icon_size (ChronoGuardHost host)
{
  (void) host;
  return 22;
}

ChronoGuardHostMode
chronoguard_host_get_mode (ChronoGuardHost host)
{
  (void) host;
  return CHRONOGUARD_HOST_HORIZONTAL;
}

void
chronoguard_host_attach (ChronoGuardHost host,
                         GtkWidget      *widget)
{
  ChronoGuardTray *self = CHRONOGUARD_TRAY (host);

  /* The panel used to own this widget. In standalone mode nothing displays it
   * directly - the AppIndicator label carries the countdown instead - but GTK
   * still needs an owner so the widget is not finalized immediately. */
  self->content = g_object_ref_sink (widget);
}

void
chronoguard_host_set_size_request (ChronoGuardHost host,
                                   gint            width,
                                   gint            height)
{
  ChronoGuardTray *self = CHRONOGUARD_TRAY (host);

  if (self->content != NULL)
    gtk_widget_set_size_request (self->content, width, height);
}

void
chronoguard_host_menu_insert (ChronoGuardHost host,
                              GtkWidget      *item)
{
  ChronoGuardTray *self = CHRONOGUARD_TRAY (host);

  if (self->menu == NULL)
    self->menu = gtk_menu_new ();

  gtk_menu_shell_append (GTK_MENU_SHELL (self->menu), item);
  gtk_widget_show (item);
}

void
chronoguard_host_menu_show_configure (ChronoGuardHost host)
{
  (void) host;
  /* The tray front-end inserts its own Settings item, which emits
   * "configure-plugin" directly. */
}

void
chronoguard_host_menu_show_about (ChronoGuardHost host)
{
  (void) host;
  /* Likewise for About. */
}

void
chronoguard_host_shutdown (ChronoGuardHost host,
                           gpointer        time_out)
{
  g_signal_emit_by_name (G_OBJECT (host), "save", time_out);
  g_signal_emit_by_name (G_OBJECT (host), "free-data", time_out);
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

/* ---- Tray-specific helpers (used by chronoguard-main.c) -------------- */

void
chronoguard_tray_set_indicator (ChronoGuardHost host,
                                gpointer        indicator)
{
  CHRONOGUARD_TRAY (host)->indicator = (AppIndicator *) indicator;
}

void
chronoguard_tray_emit_configure (ChronoGuardHost host)
{
  g_signal_emit (G_OBJECT (host), tray_signals[SIG_CONFIGURE], 0);
}

void
chronoguard_tray_emit_about (ChronoGuardHost host)
{
  g_signal_emit (G_OBJECT (host), tray_signals[SIG_ABOUT], 0);
}

ChronoGuardHost
chronoguard_tray_new (void)
{
  return (ChronoGuardHost) g_object_new (CHRONOGUARD_TYPE_TRAY, NULL);
}

/* The AppIndicator the countdown label is mirrored onto. The main front-end
 * registers it once at startup. */
static AppIndicator *the_indicator = NULL;

void
chronoguard_tray_register_indicator (gpointer indicator)
{
  the_indicator = (AppIndicator *) indicator;
}

void
chronoguard_tray_set_label (const gchar *text)
{
  if (the_indicator != NULL && text != NULL)
    app_indicator_set_label (the_indicator, text, "00:00:00");
}

GtkWidget *
chronoguard_tray_get_menu (ChronoGuardHost host)
{
  return CHRONOGUARD_TRAY (host)->menu;
}
