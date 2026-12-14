/* vim:set et ai sw=2 sts=2: */
/*-
 * Copyright (c) 2007 Jannis Pohlmann <jannis@xfce.org>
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

#include <libxfce4ui/libxfce4ui.h>

#include "chronoguard-lock-screen.h"
#include "chronoguard-countdown.h"
#include "chronoguard-fadeout.h"



static void     time_out_lock_screen_finalize      (GObject                *object);
static void     time_out_lock_screen_postpone      (GtkButton              *button,
                                                    TimeOutLockScreen      *lock_screen);
static void     time_out_lock_screen_lock          (GtkButton              *button,
                                                    TimeOutLockScreen      *lock_screen);
static void     time_out_lock_screen_resume        (GtkButton              *button,
                                                    TimeOutLockScreen      *lock_screen);
static void     time_out_lock_screen_cancel        (GtkButton              *button,
                                                    TimeOutLockScreen      *lock_screen);
static gint     time_out_lock_screen_grab_seat     (GdkSeat                *seat,
                                                    GtkWidget              *window);
static gboolean time_out_lock_screen_can_grab_seat (GdkSeat                *seat);
static void     time_out_lock_screen_place_window  (TimeOutLockScreen      *lock_screen);
static void     time_out_lock_screen_fit_height    (TimeOutLockScreen      *lock_screen);
static void     time_out_lock_screen_apply_image_css (GtkWidget            *window,
                                                      const gchar          *css);
static void     time_out_lock_screen_set_image_content_style (TimeOutLockScreen *lock_screen,
                                                              gboolean           enable);
static void     time_out_lock_screen_apply_language (TimeOutLockScreen      *lock_screen);
static void     time_out_lock_screen_apply_message (TimeOutLockScreen      *lock_screen);
static const gchar *time_out_lock_screen_tr        (TimeOutLockScreen      *lock_screen,
                                                    const gchar            *en,
                                                    const gchar            *zh);
static gchar   *time_out_lock_screen_format_remaining (TimeOutLockScreen  *lock_screen,
                                                       gint                seconds);



struct _TimeOutLockScreen
{
  GObject         __parent__;

  /* Total seconds */
  gint            max_seconds;

  /* Remaining seconds */
  gint            remaining_seconds;

  /* Whether to allow postpone */
  guint           allow_postpone : 1;

  /* Whether to show the resume button */
  guint           show_resume : 1;

  /* Whether to display seconds */
  guint           display_seconds : 1;

  /* Whether to display hours */
  guint           display_hours : 1;

  /* Language used for the strings in this break window */
  TimeOutLang     language;

  /* Whether the background image should cover all screens */
  guint           image_fullscreen : 1;
  gchar          *image_css;      /* CSS declarations used to paint the background image */

  /* Widgets */
  GtkWidget      *window;
  GPtrArray      *image_windows;  /* extra per-monitor full-screen image windows */
  GtkWidget      *content_box;    /* inner box, used for CSS fade-in */
  GtkCssProvider *opacity_provider;
  GtkCssProvider *image_content_provider; /* opaque, readable panel over dark images */
  GtkWidget      *time_label;
  GtkWidget      *message_label;  /* random break message */
  gchar          *message_text;   /* stored so it can be re-applied after show */
  gint            message_index;  /* index into break_message_table, -1 = none */
  GtkWidget      *postpone_button;
  GtkWidget      *lock_button;
  GtkWidget      *resume_button;
  GtkWidget      *cancel_button;      /* cancel the current break */
  GtkWidget      *progress;
  GtkWidget      *image;          /* icon or custom break image */

  /* Seat */
  GdkSeat        *seat;
  guint           seat_grabbed : 1;  /* whether this object holds the keyboard grab */

  /* Fade out */
  TimeOutFadeout *fadeout;
};



G_DEFINE_TYPE (TimeOutLockScreen, time_out_lock_screen, G_TYPE_OBJECT)



static void
time_out_lock_screen_class_init (TimeOutLockScreenClass *klass)
{
  GObjectClass *gobject_class = G_OBJECT_CLASS (klass);

  gobject_class->finalize = time_out_lock_screen_finalize;

  /* Register 'postpone' signal */
  g_signal_new ("postpone",
                G_TYPE_FROM_CLASS (gobject_class),
                G_SIGNAL_RUN_LAST | G_SIGNAL_NO_RECURSE | G_SIGNAL_NO_HOOKS,
                0,
                NULL,
                NULL,
                g_cclosure_marshal_VOID__VOID,
                G_TYPE_NONE,
                0);

  /* Register 'lock' signal */
  g_signal_new ("lock",
                G_TYPE_FROM_CLASS (gobject_class),
                G_SIGNAL_RUN_LAST | G_SIGNAL_NO_RECURSE | G_SIGNAL_NO_HOOKS,
                0,
                NULL,
                NULL,
                g_cclosure_marshal_VOID__VOID,
                G_TYPE_NONE,
                0);

  /* Register 'resume' signal */
  g_signal_new ("resume",
                G_TYPE_FROM_CLASS (gobject_class),
                G_SIGNAL_RUN_LAST | G_SIGNAL_NO_RECURSE | G_SIGNAL_NO_HOOKS,
                0,
                NULL,
                NULL,
                g_cclosure_marshal_VOID__VOID,
                G_TYPE_NONE,
                0);

  /* Register 'cancel' signal */
  g_signal_new ("cancel",
                G_TYPE_FROM_CLASS (gobject_class),
                G_SIGNAL_RUN_LAST | G_SIGNAL_NO_RECURSE | G_SIGNAL_NO_HOOKS,
                0,
                NULL,
                NULL,
                g_cclosure_marshal_VOID__VOID,
                G_TYPE_NONE,
                0);
}



static void
time_out_lock_screen_init (TimeOutLockScreen *lock_screen)
{
  GdkPixbuf       *pixbuf;
  GtkWidget       *vbox;
  GtkWidget       *button_box;
  GtkWidget       *spacer;
  GtkCssProvider  *provider;
  cairo_surface_t *surface;
  gint             scale_factor, size;

  lock_screen->display_seconds = TRUE;
  lock_screen->allow_postpone = TRUE;
  lock_screen->show_resume = FALSE;
  lock_screen->display_hours = FALSE;
  lock_screen->language = TIME_OUT_LANG_AUTO;
  lock_screen->image_fullscreen = FALSE;
  lock_screen->image_css = NULL;
  lock_screen->image_content_provider = NULL;
  lock_screen->image_windows = g_ptr_array_new_with_free_func ((GDestroyNotify) gtk_widget_destroy);
  lock_screen->seat = NULL;
  lock_screen->seat_grabbed = FALSE;
  lock_screen->fadeout = NULL;
  lock_screen->message_text = NULL;
  lock_screen->message_index = -1;

  /* Create information window. The width is fixed for a stable reading
   * rhythm; the height is measured from the content in place_window() (icon,
   * countdown, message, progress bar, one button row). A fixed 320px height
   * used to be taller than the content, and the button row absorbed the
   * leftover space, which made a lone button look like a tall blank panel. */
  lock_screen->window = g_object_new (GTK_TYPE_WINDOW, "type", GTK_WINDOW_POPUP, NULL);
  gtk_window_set_default_size (GTK_WINDOW (lock_screen->window), 360, 200);
  gtk_widget_realize (lock_screen->window);

  /* Create layout box */
  vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_container_add (GTK_CONTAINER (lock_screen->window), vbox);
  gtk_widget_show (vbox);
  lock_screen->content_box = vbox;

  /* CSS opacity provider for the fade-in effect. Applying opacity to the
   * inner box (not the popup window itself) works even without a compositor,
   * since it is rendered by GTK rather than the window manager. */
  lock_screen->opacity_provider = gtk_css_provider_new ();
  gtk_style_context_add_provider (gtk_widget_get_style_context (vbox),
                                  GTK_STYLE_PROVIDER (lock_screen->opacity_provider),
                                  GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

  /* Draw border around the layout box */
  provider = gtk_css_provider_new ();
  gtk_css_provider_load_from_data (provider,
                                   "box { \
                                      border: 6px solid @theme_selected_bg_color; \
                                      padding: 6px;}",
                                    -1, NULL);
  gtk_style_context_add_provider (gtk_widget_get_style_context (GTK_WIDGET (vbox)),
                                  GTK_STYLE_PROVIDER (provider),
                                  GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref (provider);

  /* Create image */
  scale_factor = gtk_widget_get_scale_factor (GTK_WIDGET (lock_screen->window));
  size = 128 * scale_factor;
  pixbuf = gdk_pixbuf_new_from_file_at_size (DATADIR "/icons/hicolor/scalable/apps/chronoguard.svg", size, size, NULL);
  lock_screen->image = gtk_image_new ();
  if (G_LIKELY (pixbuf != NULL))
    {
      surface = gdk_cairo_surface_create_from_pixbuf (pixbuf, scale_factor, NULL);
      gtk_image_set_from_surface (GTK_IMAGE (lock_screen->image), surface);
      g_object_unref (G_OBJECT (pixbuf));
      cairo_surface_destroy (surface);
    }
  gtk_widget_set_halign (lock_screen->image, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (lock_screen->image, GTK_ALIGN_CENTER);
  gtk_container_add (GTK_CONTAINER (vbox), lock_screen->image);
  gtk_widget_show (lock_screen->image);

  /* Create widget for displaying the remaining time */
  lock_screen->time_label = gtk_label_new (NULL);
  gtk_label_set_use_markup (GTK_LABEL (lock_screen->time_label), TRUE);
  gtk_box_pack_start (GTK_BOX (vbox), lock_screen->time_label, FALSE, FALSE, 12);
  gtk_widget_show (lock_screen->time_label);

  /* Create an optional message label (random break message) */
  lock_screen->message_label = gtk_label_new (NULL);
  gtk_label_set_line_wrap (GTK_LABEL (lock_screen->message_label), TRUE);
  gtk_label_set_justify (GTK_LABEL (lock_screen->message_label), GTK_JUSTIFY_CENTER);
  gtk_widget_set_halign (lock_screen->message_label, GTK_ALIGN_CENTER);
  {
    PangoAttrList *attrs = pango_attr_list_new ();
    pango_attr_list_insert (attrs, pango_attr_weight_new (PANGO_WEIGHT_BOLD));
    pango_attr_list_insert (attrs, pango_attr_size_new (12 * PANGO_SCALE));
    gtk_label_set_attributes (GTK_LABEL (lock_screen->message_label), attrs);
    pango_attr_list_unref (attrs);
  }
  gtk_box_pack_start (GTK_BOX (vbox), lock_screen->message_label, FALSE, FALSE, 6);

  /* Create a progress bar to visually display the remaining tme */
  lock_screen->progress = gtk_progress_bar_new ();
  gtk_orientable_set_orientation(GTK_ORIENTABLE(lock_screen->progress),GTK_ORIENTATION_HORIZONTAL);
  gtk_box_pack_start (GTK_BOX (vbox), lock_screen->progress, FALSE, FALSE, 0);
  gtk_widget_show (lock_screen->progress);

  /* Button row. Two things used to go wrong here: the row itself was packed
   * with expand=TRUE, so it swallowed every pixel of free space below the
   * progress bar, and each button was packed with expand+fill in both
   * directions, so a lone visible button became a tall blank block with its
   * label floating in the middle.
   *
   * Now a spacer absorbs the slack, the row keeps its natural height and is
   * pinned to the bottom, and the buttons size themselves from their labels
   * (no fixed width, so four short labels still fit inside a 360px window).
   * The row is centred and inset so the buttons never touch the frame. */
  spacer = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  gtk_box_pack_start (GTK_BOX (vbox), spacer, TRUE, TRUE, 0);
  gtk_widget_show (spacer);

  button_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_box_set_homogeneous (GTK_BOX (button_box), FALSE);
  gtk_widget_set_margin_start (button_box, 8);
  gtk_widget_set_margin_end (button_box, 8);
  gtk_widget_set_margin_top (button_box, 4);
  gtk_widget_set_margin_bottom (button_box, 2);
  gtk_box_pack_end (GTK_BOX (vbox), button_box, FALSE, FALSE, 0);
  gtk_widget_set_halign (button_box, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (button_box, GTK_ALIGN_END);
  gtk_widget_show (button_box);

  /* Create postpone button (label set by apply_language) */
  lock_screen->postpone_button = gtk_button_new ();
  gtk_box_pack_start (GTK_BOX (button_box), lock_screen->postpone_button, FALSE, FALSE, 0);
  gtk_widget_set_valign (lock_screen->postpone_button, GTK_ALIGN_CENTER);
  g_signal_connect (G_OBJECT (lock_screen->postpone_button), "clicked", G_CALLBACK (time_out_lock_screen_postpone), lock_screen);
  gtk_widget_show (lock_screen->postpone_button);

  /* Create lock button */
  lock_screen->lock_button = gtk_button_new ();
  gtk_box_pack_end (GTK_BOX (button_box), lock_screen->lock_button, FALSE, FALSE, 0);
  gtk_widget_set_valign (lock_screen->lock_button, GTK_ALIGN_CENTER);
  g_signal_connect (G_OBJECT (lock_screen->lock_button), "clicked", G_CALLBACK (time_out_lock_screen_lock), lock_screen);
  gtk_widget_show (lock_screen->lock_button);

  /* Create resume button */
  lock_screen->resume_button = gtk_button_new ();
  gtk_box_pack_start (GTK_BOX (button_box), lock_screen->resume_button, FALSE, FALSE, 0);
  gtk_widget_set_valign (lock_screen->resume_button, GTK_ALIGN_CENTER);
  g_signal_connect (G_OBJECT (lock_screen->resume_button), "clicked", G_CALLBACK (time_out_lock_screen_resume), lock_screen);

  /* Create cancel button (only visible during the cancel window) */
  lock_screen->cancel_button = gtk_button_new ();
  gtk_box_pack_start (GTK_BOX (button_box), lock_screen->cancel_button, FALSE, FALSE, 0);
  gtk_widget_set_valign (lock_screen->cancel_button, GTK_ALIGN_CENTER);
  g_signal_connect (G_OBJECT (lock_screen->cancel_button), "clicked", G_CALLBACK (time_out_lock_screen_cancel), lock_screen);
  gtk_widget_hide (lock_screen->cancel_button);

  /* Apply the initial (auto) labels */
  time_out_lock_screen_apply_language (lock_screen);
}



static void
time_out_lock_screen_finalize (GObject *object)
{
  TimeOutLockScreen *lock_screen = TIME_OUT_LOCK_SCREEN (object);

  /* Destroy fadeout if necessary */
  if (lock_screen->fadeout)
    time_out_fadeout_destroy (lock_screen->fadeout);

  /* Release CSS providers */
  if (lock_screen->opacity_provider != NULL)
    g_object_unref (lock_screen->opacity_provider);
  if (lock_screen->image_content_provider != NULL)
    g_object_unref (lock_screen->image_content_provider);

  /* Free stored message and image CSS */
  g_free (lock_screen->message_text);
  g_free (lock_screen->image_css);

  /* Release keyboard only if we hold the grab */
  if (lock_screen->seat_grabbed && lock_screen->seat != NULL)
    {
      gdk_seat_ungrab (lock_screen->seat);
      lock_screen->seat_grabbed = FALSE;
    }

  /* Destroy extra per-monitor image windows */
  if (lock_screen->image_windows != NULL)
    g_ptr_array_unref (lock_screen->image_windows);

  /* Destroy information window */
  gtk_widget_destroy (lock_screen->window);

  G_OBJECT_CLASS (time_out_lock_screen_parent_class)->finalize (object);
}



TimeOutLockScreen*
time_out_lock_screen_new (void)
{
  return g_object_new (TIME_OUT_TYPE_LOCK_SCREEN, NULL);
}



/* Pick a string for the given language. AUTO defers to gettext, so the break
 * window follows the system locale exactly like the rest of the plugin. */
static const gchar *
time_out_lock_screen_tr (TimeOutLockScreen *lock_screen,
                         const gchar       *en,
                         const gchar       *zh)
{
  switch (lock_screen->language)
    {
    case TIME_OUT_LANG_EN:
      return en;
    case TIME_OUT_LANG_ZH:
      return zh;
    case TIME_OUT_LANG_AUTO:
    default:
      return _(en);
    }
}



/* Format the remaining time using the window's own language. AUTO defers to
 * gettext (same output as time_out_countdown_seconds_to_string); EN/ZH use
 * built-in strings so the break window can differ from the system locale. */
static gchar *
time_out_lock_screen_format_remaining (TimeOutLockScreen *lock_screen,
                                       gint               seconds)
{
  gint     hours, minutes;
  gchar   *h, *m, *s;

  if (seconds <= 0)
    return g_strdup (time_out_lock_screen_tr (lock_screen,
                                              "The break is over.",
                                              "休息时间已结束。"));

  hours = seconds / 3600;
  minutes = (seconds - hours * 3600) / 60;
  seconds = seconds - hours * 3600 - minutes * 60;

  if (lock_screen->language == TIME_OUT_LANG_AUTO)
    {
      /* Fall back to the shared formatter so AUTO matches the panel exactly */
      GString *tmp = time_out_countdown_seconds_to_string (
          hours * 3600 + minutes * 60 + seconds,
          lock_screen->display_seconds, lock_screen->display_hours, FALSE);
      return g_string_free (tmp, FALSE);
    }

  if (lock_screen->language == TIME_OUT_LANG_ZH)
    {
      h = g_strdup_printf ("%d 小时", hours);
      m = g_strdup_printf ("%d 分", minutes);
      s = g_strdup_printf ("%d 秒", seconds);
    }
  else
    {
      h = g_strdup_printf ("%d hour%s", hours, hours == 1 ? "" : "s");
      m = g_strdup_printf ("%d minute%s", minutes, minutes == 1 ? "" : "s");
      s = g_strdup_printf ("%d second%s", seconds, seconds == 1 ? "" : "s");
    }

  {
    const gchar *prefix = time_out_lock_screen_tr (lock_screen,
                                                   "Time left: ", "剩余时间：");
    gboolean     use_hours = lock_screen->display_hours;
    gboolean     use_seconds = lock_screen->display_seconds;
    GString     *str = g_string_new (prefix);

    if (use_hours && hours > 0)
      {
        g_string_append (str, h);
        if (minutes > 0)
          g_string_append_printf (str, " %s", m);
        if (use_seconds && seconds > 0)
          g_string_append_printf (str, " %s", s);
      }
    else
      {
        gint   total_minutes = hours * 60 + minutes;
        gchar *tm;

        if (lock_screen->language == TIME_OUT_LANG_ZH)
          tm = g_strdup_printf ("%d 分", total_minutes);
        else
          tm = g_strdup_printf ("%d minute%s", total_minutes,
                                total_minutes == 1 ? "" : "s");

        if (use_seconds && seconds > 0)
          g_string_append_printf (str, "%s %s", tm, s);
        else
          g_string_append (str, tm);

        g_free (tm);
      }

    g_free (h);
    g_free (m);
    g_free (s);
    return g_string_free (str, FALSE);
  }
}



/* Rebuild the static labels of the break window in the selected language */
static void
time_out_lock_screen_apply_language (TimeOutLockScreen *lock_screen)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  gtk_button_set_label (GTK_BUTTON (lock_screen->postpone_button),
                        time_out_lock_screen_tr (lock_screen,
                                                 "_Postpone", "延迟(_P)"));
  gtk_button_set_label (GTK_BUTTON (lock_screen->lock_button),
                        time_out_lock_screen_tr (lock_screen,
                                                 "_Lock", "锁定(_L)"));
  gtk_button_set_label (GTK_BUTTON (lock_screen->resume_button),
                        time_out_lock_screen_tr (lock_screen,
                                                 "_Resume", "恢复(_R)"));
  gtk_button_set_label (GTK_BUTTON (lock_screen->cancel_button),
                        time_out_lock_screen_tr (lock_screen,
                                                 "Cancel break", "取消休息"));
  gtk_button_set_use_underline (GTK_BUTTON (lock_screen->postpone_button), TRUE);
  gtk_button_set_use_underline (GTK_BUTTON (lock_screen->lock_button), TRUE);
  gtk_button_set_use_underline (GTK_BUTTON (lock_screen->resume_button), TRUE);

  /* Refresh the countdown text in the new language */
  if (lock_screen->remaining_seconds >= 0)
    time_out_lock_screen_set_remaining (lock_screen,
                                        lock_screen->remaining_seconds);
}



void
time_out_lock_screen_set_language (TimeOutLockScreen *lock_screen,
                                   TimeOutLang        lang)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  if (lock_screen->language == lang)
    return;

  lock_screen->language = lang;
  time_out_lock_screen_apply_language (lock_screen);
  time_out_lock_screen_apply_message (lock_screen);
}



/* Size the small window from its content.
 *
 * Height is fully content-driven. Width starts at 360 and grows when the
 * message needs it: a user-defined message can be a whole sentence, and
 * wrapping it into a narrow column made the window tall and awkward. Width is
 * capped so a very long paragraph still wraps instead of turning the window
 * into a full-screen bar, and the cap also keeps the layout sane on a small
 * monitor.
 *
 * Called both before centering and again after the message label is
 * (re)applied on show, so late text is never clipped. */
static void
time_out_lock_screen_fit_height (TimeOutLockScreen *lock_screen)
{
  const gint    min_width = 360;
  const gint    max_width = 720;
  gint          width;
  gint          height;
  GtkRequisition minimum;
  GtkRequisition natural;

  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  gtk_widget_get_preferred_size (lock_screen->content_box, &minimum, &natural);

  /* Prefer the natural width so a long message shows on fewer lines, but do
   * not go below the original size or above the cap. */
  width = CLAMP (natural.width, min_width, max_width);

  /* gtk_window_resize() asserts on a non-positive height, so clamp. */
  height = MAX (minimum.height, 1);

  gtk_window_set_default_size (GTK_WINDOW (lock_screen->window), width, height);
  gtk_window_resize (GTK_WINDOW (lock_screen->window), width, height);
}

/* Position the break window.
 * - Normal mode: center the small window on the active monitor (upstream behavior).
 * - Image mode: the main window (time + buttons) fills the primary monitor with
 *   a complete copy of the image, and every other monitor gets its own
 *   full-screen image-only window. That way each screen shows the whole image
 *   instead of one image stretched across the combined desktop rectangle. */
static void
time_out_lock_screen_place_window (TimeOutLockScreen *lock_screen)
{
  GdkDisplay    *display;
  GdkRectangle   geometry;
  GdkMonitor    *primary = NULL;
  gint           i, n_monitors;

  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Always rebuild the per-monitor windows from scratch */
  if (lock_screen->image_windows != NULL)
    g_ptr_array_set_size (lock_screen->image_windows, 0);

  if (!lock_screen->image_fullscreen)
    {
      /* Restore the normal small-window layout (a previous break may have
       * been full-screen in image mode), then center it. */
      gtk_widget_set_halign (lock_screen->content_box, GTK_ALIGN_FILL);
      gtk_widget_set_valign (lock_screen->content_box, GTK_ALIGN_FILL);
      time_out_lock_screen_fit_height (lock_screen);
      xfce_gtk_window_center_on_active_screen (GTK_WINDOW (lock_screen->window));
      return;
    }

  display = gdk_display_get_default ();
  n_monitors = display != NULL ? gdk_display_get_n_monitors (display) : 0;
  if (display != NULL)
    primary = gdk_display_get_primary_monitor (display);

  /* Fall back to centering if we cannot query monitor geometry */
  if (display == NULL || n_monitors < 1 || primary == NULL)
    {
      xfce_gtk_window_center_on_active_screen (GTK_WINDOW (lock_screen->window));
      return;
    }

  /* Main window covers the primary monitor, with content centered on it. */
  gdk_monitor_get_geometry (primary, &geometry);
  gtk_window_move (GTK_WINDOW (lock_screen->window), geometry.x, geometry.y);
  gtk_window_resize (GTK_WINDOW (lock_screen->window),
                     geometry.width, geometry.height);
  gtk_widget_set_halign (lock_screen->content_box, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (lock_screen->content_box, GTK_ALIGN_CENTER);

  /* One extra image-only window for every other monitor. Each is sized to
   * that monitor so the same image fills each screen completely. */
  for (i = 0; i < n_monitors; i++)
    {
      GdkMonitor   *monitor;
      GdkRectangle  monitor_geometry, primary_geometry;
      GtkWidget    *win;

      monitor = gdk_display_get_monitor (display, i);
      if (monitor == NULL || lock_screen->image_css == NULL)
        continue;

      gdk_monitor_get_geometry (monitor, &monitor_geometry);
      gdk_monitor_get_geometry (primary, &primary_geometry);

      /* Skip the primary monitor: the main window already covers it.
       * Compare geometry too, in case GDK hands out distinct GdkMonitor
       * objects for the same physical screen. */
      if (monitor == primary ||
          (monitor_geometry.x == primary_geometry.x &&
           monitor_geometry.y == primary_geometry.y &&
           monitor_geometry.width == primary_geometry.width &&
           monitor_geometry.height == primary_geometry.height))
        continue;

      win = gtk_window_new (GTK_WINDOW_POPUP);
      gtk_window_set_decorated (GTK_WINDOW (win), FALSE);
      gtk_window_set_skip_taskbar_hint (GTK_WINDOW (win), TRUE);
      gtk_window_set_skip_pager_hint (GTK_WINDOW (win), TRUE);
      gtk_widget_set_app_paintable (win, TRUE);

      /* An empty GTK popup does not reliably render a CSS background. Put a
       * child box in it that expands to fill the whole window and apply the
       * background image CSS to that box instead. */
      {
        GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
        gchar     *css;

        gtk_widget_set_hexpand (box, TRUE);
        gtk_widget_set_vexpand (box, TRUE);
        gtk_container_add (GTK_CONTAINER (win), box);
        gtk_widget_show (box);

        css = g_strdup_printf ("box { %s }", lock_screen->image_css);
        time_out_lock_screen_apply_image_css (box, css);
        g_free (css);
      }

      gtk_widget_realize (win);
      gtk_window_move (GTK_WINDOW (win), monitor_geometry.x, monitor_geometry.y);
      gtk_window_resize (GTK_WINDOW (win),
                         monitor_geometry.width, monitor_geometry.height);
      gtk_widget_show_now (win);

      /* The fadeout overlay is mapped before these windows, so raise them
       * explicitly to make sure the images are not covered by it. */
      {
        GdkWindow *gdkwin = gtk_widget_get_window (win);
        if (gdkwin != NULL)
          gdk_window_raise (gdkwin);
      }

      g_ptr_array_add (lock_screen->image_windows, win);
    }
}



gboolean
time_out_lock_screen_show (TimeOutLockScreen *lock_screen, gint max_sec)
{
  GdkDisplay    *display;
  GdkGrabStatus  grab_status;

  g_return_val_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen), FALSE);

  /* Handle pending events before locking the screen */
  while (gtk_events_pending())
    gtk_main_iteration ();

  display = gdk_display_get_default ();
  gdk_display_flush (display);
  lock_screen->seat = gdk_display_get_default_seat (display);

  /* If the keyboard is already grabbed by another program (a screen saver or
   * screen locker is active), we must NOT show the break window or create the
   * full-screen fadeout overlay. Doing so used to leave a modal dialog and an
   * overlay behind that kept grabbing input even after the screen was
   * unlocked, making the desktop unusable. Just report failure and let the
   * caller skip this break instead. */
  if (!time_out_lock_screen_can_grab_seat (lock_screen->seat))
    {
      g_debug ("ChronoGuard: keyboard is grabbed by another program "
               "(screensaver/lock screen); skipping break");
      return FALSE;
    }

  /* Create fadeout */
  lock_screen->fadeout = time_out_fadeout_new (display);

  /* Push out changes */
  gdk_display_flush (display);

  /* Center on the active monitor, or span all screens in image mode */
  time_out_lock_screen_place_window (lock_screen);

  lock_screen->max_seconds = max_sec;

  gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR (lock_screen->progress), 1.0);

  /* Display information window */
  gtk_widget_show_now (lock_screen->window);
  gtk_widget_grab_focus (lock_screen->window);

  /* Re-apply the break message after the window is mapped. Setting label
   * text/visibility before show() can be lost during initial realization. */
  if (lock_screen->message_text != NULL)
    {
      gtk_label_set_text (GTK_LABEL (lock_screen->message_label), lock_screen->message_text);
      gtk_widget_show (lock_screen->message_label);
    }
  else
    {
      gtk_label_set_text (GTK_LABEL (lock_screen->message_label), "");
      gtk_widget_hide (lock_screen->message_label);
    }

  /* If the message label only became visible now, the window was sized
   * without it. Grow the window so the text is never clipped. */
  if (!lock_screen->image_fullscreen)
    time_out_lock_screen_fit_height (lock_screen);

  /* Grab keyboard. Remember whether we actually hold it so hide()/finalize()
   * never release a grab that belongs to another program. */
  grab_status = time_out_lock_screen_grab_seat (lock_screen->seat, lock_screen->window);
  lock_screen->seat_grabbed = (grab_status == GDK_GRAB_SUCCESS);

  return TRUE;
}



void
time_out_lock_screen_hide (TimeOutLockScreen *lock_screen)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Destroy fadeout */
  g_clear_pointer (&lock_screen->fadeout, time_out_fadeout_destroy);

  /* Release keyboard only if WE grabbed it. Releasing a grab owned by the
   * screensaver/lock screen would break the session's input handling. */
  if (lock_screen->seat_grabbed && lock_screen->seat != NULL)
    {
      gdk_seat_ungrab (lock_screen->seat);
      lock_screen->seat_grabbed = FALSE;
    }

  /* Push out changes */
  gdk_display_flush (gdk_display_get_default ());

  /* Remove any custom background so the next break starts clean */
  time_out_lock_screen_clear_background (lock_screen);

  /* Reset opacity so the next break starts from a clean state */
  time_out_lock_screen_set_opacity (lock_screen, 1.0);

  /* Hide information window */
  gtk_widget_hide (lock_screen->window);
}



void 
time_out_lock_screen_set_remaining (TimeOutLockScreen *lock_screen,
                                    gint               seconds)
{
  gchar *time_text;
  gchar *markup;

  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Set remaining seconds attribute */
  lock_screen->remaining_seconds = seconds;

  /* Build the text in the break window's own language */
  time_text = time_out_lock_screen_format_remaining (lock_screen, seconds);

  /* Add markup */
  markup = g_strdup_printf ("<span size=\"x-large\">%s</span>", time_text);

  /* Update widgets */
  gtk_label_set_markup (GTK_LABEL (lock_screen->time_label), markup);

  if ((0 < lock_screen->max_seconds) && (0 <= seconds) && (seconds <= lock_screen->max_seconds))
  {
    gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR (lock_screen->progress),
                                 ((gdouble)seconds) / ((gdouble)lock_screen->max_seconds));
  }

  g_free (markup);
  g_free (time_text);
}



void
time_out_lock_screen_set_allow_postpone (TimeOutLockScreen *lock_screen,
                                         gboolean           allow_postpone)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Set allow postpone attribute */
  lock_screen->allow_postpone = allow_postpone;

  /* Enable/disable postpone button */
  if (G_LIKELY (allow_postpone))
    gtk_widget_show (lock_screen->postpone_button);
  else
    gtk_widget_hide (lock_screen->postpone_button);
}



void
time_out_lock_screen_set_allow_cancel (TimeOutLockScreen *lock_screen,
                                       gboolean           allow_cancel)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  if (allow_cancel)
    gtk_widget_show (lock_screen->cancel_button);
  else
    gtk_widget_hide (lock_screen->cancel_button);
}



void
time_out_lock_screen_set_allow_lock (TimeOutLockScreen *lock_screen,
                                     gboolean           allow_lock)
{
  if (G_LIKELY (allow_lock))
    gtk_widget_show (lock_screen->lock_button);
  else
    gtk_widget_hide (lock_screen->lock_button);
}



void
time_out_lock_screen_show_resume (TimeOutLockScreen *lock_screen,
                                  gboolean           show)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Set auto resume attribute */
  lock_screen->show_resume = show;

  /* Enable/disable resume button */
  if (show)
    gtk_widget_show (lock_screen->resume_button);
  else
    gtk_widget_hide (lock_screen->resume_button);
}



/* Random break messages, kept bilingual so the break window can honour its
 * own language setting regardless of the system locale. */
static const struct { const gchar *en; const gchar *zh; } break_message_table[] = {
  { N_("Stand up and stretch your back and shoulders."),
    "站起来伸展一下背部和肩膀。" },
  { N_("Look away from the screen at something far away for a while."),
    "把视线从屏幕移开，看看远处的景物。" },
  { N_("Take a few slow, deep breaths and relax your eyes."),
    "做几次缓慢深呼吸，放松眼睛。" },
  { N_("Drink some water and rest your hands."),
    "喝点水，让双手休息一下。" },
  { N_("Walk around a bit to get your blood moving."),
    "走动一下，促进血液循环。" },
  { N_("Roll your shoulders and gently turn your neck."),
    "转动肩膀，轻轻活动颈部。" },
};



static void
time_out_lock_screen_apply_message (TimeOutLockScreen *lock_screen)
{
  const gchar *text = NULL;

  if (lock_screen->message_index >= 0 &&
      lock_screen->message_index < (gint) G_N_ELEMENTS (break_message_table))
    {
      const gchar *en = break_message_table[lock_screen->message_index].en;
      const gchar *zh = break_message_table[lock_screen->message_index].zh;

      switch (lock_screen->language)
        {
        case TIME_OUT_LANG_ZH: text = zh;         break;
        case TIME_OUT_LANG_EN: text = en;         break;
        case TIME_OUT_LANG_AUTO:
        default:               text = _(en);      break;
        }
    }

  g_free (lock_screen->message_text);
  lock_screen->message_text = text != NULL ? g_strdup (text) : NULL;

  if (lock_screen->message_text != NULL)
    {
      gtk_label_set_text (GTK_LABEL (lock_screen->message_label),
                          lock_screen->message_text);
      gtk_widget_show (lock_screen->message_label);
    }
  else
    {
      gtk_label_set_text (GTK_LABEL (lock_screen->message_label), "");
      gtk_widget_hide (lock_screen->message_label);
    }
}



void
time_out_lock_screen_set_message_index (TimeOutLockScreen *lock_screen,
                                        gint               index)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  lock_screen->message_index = index;
  time_out_lock_screen_apply_message (lock_screen);
}

/* Show a caller-supplied text. A user-defined message is not translated and
 * not looked up: it is exactly the string the user typed. */
void
time_out_lock_screen_set_message_text (TimeOutLockScreen *lock_screen,
                                       const gchar       *text)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Drop any index-based message so a later re-apply does not bring the old
   * one back. */
  lock_screen->message_index = -1;

  g_free (lock_screen->message_text);
  lock_screen->message_text = (text != NULL && *text != '\0')
                                ? g_strdup (text)
                                : NULL;

  if (lock_screen->message_text != NULL)
    {
      gtk_label_set_text (GTK_LABEL (lock_screen->message_label),
                          lock_screen->message_text);
      gtk_widget_show (lock_screen->message_label);
    }
  else
    {
      gtk_label_set_text (GTK_LABEL (lock_screen->message_label), "");
      gtk_widget_hide (lock_screen->message_label);
    }

  /* The label may have grown or shrunk; let the window fit its content. */
  if (gtk_widget_get_realized (lock_screen->window))
    gtk_window_resize (GTK_WINDOW (lock_screen->window), 1, 1);
}

void
time_out_lock_screen_set_countdown_visible (TimeOutLockScreen *lock_screen,
                                            gboolean           visible)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  if (lock_screen->time_label == NULL)
    return;

  gtk_widget_set_no_show_all (lock_screen->time_label, !visible);

  if (visible)
    gtk_widget_show (lock_screen->time_label);
  else
    gtk_widget_hide (lock_screen->time_label);
}



void
time_out_lock_screen_set_opacity (TimeOutLockScreen *lock_screen,
                                  gdouble            opacity)
{
  gchar *css;

  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Set opacity via CSS on the inner box. gtk_widget_set_opacity() does not
   * work on GTK_WINDOW_POPUP (override-redirect) with most compositors. */
  css = g_strdup_printf ("box { opacity: %.3f; }", CLAMP (opacity, 0.0, 1.0));
  gtk_css_provider_load_from_data (lock_screen->opacity_provider, css, -1, NULL);
  g_free (css);
}



void
time_out_lock_screen_set_buttons_enabled (TimeOutLockScreen *lock_screen,
                                          gboolean           enabled)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Disable the escape hatches for the configured period after a break
   * starts. Hidden state is restored by set_allow_* callbacks afterwards. */
  gtk_widget_set_sensitive (lock_screen->postpone_button, enabled);
  gtk_widget_set_sensitive (lock_screen->lock_button, enabled);
}



void
time_out_lock_screen_set_display_seconds (TimeOutLockScreen *lock_screen,
                                          gboolean           display_seconds)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Set display seconds attribute */
  lock_screen->display_seconds = display_seconds;
}



void
time_out_lock_screen_set_display_hours (TimeOutLockScreen *lock_screen,
                                        gboolean           display_hours)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Set display hours attribute */
  lock_screen->display_hours = display_hours;
}



/* Apply a background-image CSS snippet to a window, keeping the provider
 * alive for as long as the window exists. */
static void
time_out_lock_screen_apply_image_css (GtkWidget   *window,
                                      const gchar *css)
{
  GtkCssProvider *provider;
  GError         *error = NULL;

  provider = gtk_css_provider_new ();
  gtk_css_provider_load_from_data (provider, css, -1, &error);
  if (error != NULL)
    {
      g_warning ("Failed to apply break image style: %s", error->message);
      g_clear_error (&error);
      g_object_unref (provider);
      return;
    }

  gtk_style_context_add_provider (gtk_widget_get_style_context (window),
                                  GTK_STYLE_PROVIDER (provider),
                                  GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  /* Keep a reference on the window so the provider lives as long as it does */
  g_object_set_data_full (G_OBJECT (window), "break-image-css",
                          provider, g_object_unref);
}


/* In image mode the countdown/buttons box sits on top of the full-screen
 * image. Without its own background a dark image makes the dark theme text
 * unreadable, so give that box an opaque theme-matched surface in image mode
 * and remove it again when switching back to the plain window. */
static void
time_out_lock_screen_set_image_content_style (TimeOutLockScreen *lock_screen,
                                              gboolean           enable)
{
  GtkStyleContext *context;

  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  context = gtk_widget_get_style_context (lock_screen->content_box);

  if (enable)
    {
      if (lock_screen->image_content_provider == NULL)
        lock_screen->image_content_provider = gtk_css_provider_new ();

      gtk_css_provider_load_from_data (
          lock_screen->image_content_provider,
          "box { background-color: @theme_bg_color; "
          "color: @theme_fg_color; "
          "border-radius: 6px; }",
          -1, NULL);

      /* Remove first so repeated breaks never stack duplicate providers */
      gtk_style_context_remove_provider (
          context,
          GTK_STYLE_PROVIDER (lock_screen->image_content_provider));
      gtk_style_context_add_provider (
          context,
          GTK_STYLE_PROVIDER (lock_screen->image_content_provider),
          GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
  else if (lock_screen->image_content_provider != NULL)
    {
      gtk_style_context_remove_provider (
          context,
          GTK_STYLE_PROVIDER (lock_screen->image_content_provider));
    }
}



void
time_out_lock_screen_set_background_image (TimeOutLockScreen *lock_screen,
                                           const gchar       *path)
{
  GError     *error = NULL;
  GdkPixbuf  *pixbuf;
  gchar      *uri;

  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));
  g_return_if_fail (path != NULL);

  /* Validate the image up front; fall back to the default icon on failure */
  pixbuf = gdk_pixbuf_new_from_file (path, &error);
  if (pixbuf == NULL)
    {
      g_warning ("Failed to load break image '%s': %s", path,
                 error != NULL ? error->message : "unknown error");
      g_clear_error (&error);
      time_out_lock_screen_clear_background (lock_screen);
      return;
    }
  g_object_unref (pixbuf);

  uri = g_filename_to_uri (path, NULL, &error);
  if (uri == NULL)
    {
      g_warning ("Failed to resolve break image path: %s",
                 error != NULL ? error->message : "unknown error");
      g_clear_error (&error);
      time_out_lock_screen_clear_background (lock_screen);
      return;
    }

  /* Store just the CSS declarations so they can be wrapped in the right
   * selector for each target: "window" for the main break window and "box"
   * for the full-screen child boxes on the other monitors. Every monitor
   * gets its own window so each screen shows a complete copy of the image. */
  g_free (lock_screen->image_css);
  lock_screen->image_css = g_strdup_printf (
      "background-image: url(\"%s\"); "
      "background-size: cover; background-position: center;",
      uri);

  {
    gchar *css = g_strdup_printf ("window { %s }", lock_screen->image_css);
    time_out_lock_screen_apply_image_css (lock_screen->window, css);
    g_free (css);
  }

  /* Hide the default icon so the user's image shows through */
  gtk_widget_hide (lock_screen->image);
  lock_screen->image_fullscreen = TRUE;

  /* Make the countdown/buttons panel readable over any (even dark) image */
  time_out_lock_screen_set_image_content_style (lock_screen, TRUE);

  g_free (uri);
}


void
time_out_lock_screen_clear_background (TimeOutLockScreen *lock_screen)
{
  GtkStyleContext *context;
  GtkCssProvider  *provider;

  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Remove the image style from the main window */
  context = gtk_widget_get_style_context (lock_screen->window);
  provider = GTK_CSS_PROVIDER (g_object_get_data (G_OBJECT (lock_screen->window),
                                                  "break-image-css"));
  if (provider != NULL)
    gtk_style_context_remove_provider (context, GTK_STYLE_PROVIDER (provider));
  g_object_set_data (G_OBJECT (lock_screen->window), "break-image-css", NULL);

  /* Destroy the extra per-monitor image windows */
  if (lock_screen->image_windows != NULL)
    g_ptr_array_set_size (lock_screen->image_windows, 0);

  g_free (lock_screen->image_css);
  lock_screen->image_css = NULL;

  /* Drop the opaque panel style so the plain window returns to normal */
  time_out_lock_screen_set_image_content_style (lock_screen, FALSE);

  gtk_widget_show (lock_screen->image);
  lock_screen->image_fullscreen = FALSE;
}


void
time_out_lock_screen_grab (TimeOutLockScreen *lock_screen)
{
  GdkGrabStatus status;

  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  if (lock_screen->seat == NULL)
    return;

  status = time_out_lock_screen_grab_seat (lock_screen->seat, lock_screen->window);
  lock_screen->seat_grabbed = (status == GDK_GRAB_SUCCESS);
}



void
time_out_lock_screen_ungrab (TimeOutLockScreen *lock_screen)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  if (lock_screen->seat_grabbed && lock_screen->seat != NULL)
    {
      gdk_seat_ungrab (lock_screen->seat);
      lock_screen->seat_grabbed = FALSE;
    }
}



static void
time_out_lock_screen_postpone (GtkButton         *button,
                               TimeOutLockScreen *lock_screen)
{
  g_return_if_fail (GTK_IS_BUTTON (button));
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Emit postpone signal */
  g_signal_emit_by_name (lock_screen, "postpone", NULL);
}



static void
time_out_lock_screen_lock (GtkButton         *button,
                           TimeOutLockScreen *lock_screen)
{
  g_return_if_fail (GTK_IS_BUTTON (button));
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Emit postpone signal */
  g_signal_emit_by_name (lock_screen, "lock", NULL);
}



static void
time_out_lock_screen_resume (GtkButton         *button,
                             TimeOutLockScreen *lock_screen)
{
  g_return_if_fail (GTK_IS_BUTTON (button));
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Emit resume signal */
  g_signal_emit_by_name (lock_screen, "resume", NULL);
}



static void
time_out_lock_screen_cancel (GtkButton         *button,
                             TimeOutLockScreen *lock_screen)
{
  g_return_if_fail (GTK_IS_BUTTON (button));
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Emit cancel signal */
  g_signal_emit_by_name (lock_screen, "cancel", NULL);
}



static gint
time_out_lock_screen_grab_seat (GdkSeat   *seat,
                                GtkWidget *window)
{
  GdkGrabStatus status;
  gint attempts = 0;

  while (TRUE)
  {
    status = gdk_seat_grab (seat, gtk_widget_get_window (window),
                            GDK_SEAT_CAPABILITY_KEYBOARD, FALSE, NULL, NULL,
                            NULL, NULL);

    if (++attempts > 5 || status == GDK_GRAB_SUCCESS)
      break;

    /* Wait 100ms before trying again */
    g_usleep (100000);
  }

  if (status != GDK_GRAB_SUCCESS)
    g_warning ("Failed to grab seat");

  return status;
}



static gboolean
time_out_lock_screen_can_grab_seat (GdkSeat *seat)
{
  GdkDisplay    *display;
  GtkWidget     *hidden;
  GdkGrabStatus  grab_status;

  g_return_val_if_fail (GDK_IS_SEAT (seat), FALSE);

  /* Create and show temporary hidden widget to use for the probe */
  display = gdk_seat_get_display (seat);
  hidden = gtk_invisible_new_for_screen (gdk_display_get_default_screen (display));
  gtk_widget_show (hidden);

  /* Attempt to grab keyboard. Only ONE try: a screensaver/lock screen holds
   * the grab and repeated failing attempts only waste time. */
  grab_status = gdk_seat_grab (seat, gtk_widget_get_window (hidden),
                               GDK_SEAT_CAPABILITY_KEYBOARD, FALSE, NULL, NULL,
                               NULL, NULL);

  /* Only release a grab that we actually acquired. Calling ungrab after a
   * failed probe releases the grab owned by the screensaver/lock screen,
   * which is what left the session input broken after unlocking. */
  if (grab_status == GDK_GRAB_SUCCESS)
    gdk_seat_ungrab (seat);

  gtk_widget_destroy (hidden);

  return (grab_status == GDK_GRAB_SUCCESS);
}
