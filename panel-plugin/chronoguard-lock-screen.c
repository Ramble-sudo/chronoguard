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

/* The small break window never covers more than this fraction of the monitor
 * in either dimension, even with a long custom message or a large font. The
 * message scrolls inside the remaining space so the button row stays visible. */
#define TIME_OUT_MAX_SCREEN_PERCENT 45
/* Reading-comfort width cap, kept from earlier releases; the screen-relative
 * cap applies on top of it, so narrow monitors shrink the window further. */
#define TIME_OUT_COMFORT_MAX_WIDTH  720
#define TIME_OUT_BASE_MIN_WIDTH     360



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
static void     time_out_lock_screen_move_anchored (TimeOutLockScreen      *lock_screen);
static void     time_out_lock_screen_place_content_in_monitor (TimeOutLockScreen  *lock_screen,
                                                               const GdkRectangle *monitor);
static void     time_out_lock_screen_reposition_image_content (TimeOutLockScreen     *lock_screen);
static GtkWidget *time_out_lock_screen_layer_new      (void);
static void     time_out_lock_screen_layer_set_css    (GtkWidget             *layer,
                                                       const gchar           *image_css);
static void     time_out_lock_screen_update_base_layers (TimeOutLockScreen  *lock_screen,
                                                       const gchar           *image_css);
static void     time_out_lock_screen_fade_layer_set_image (GtkWidget        *layer,
                                                           const gchar      *image_css);
static void     time_out_lock_screen_fade_layer_set_opacity (GtkWidget      *layer,
                                                             gdouble        opacity);
static void     time_out_lock_screen_update_fade_images (TimeOutLockScreen *lock_screen,
                                                         const gchar       *image_css);
static void     time_out_lock_screen_update_fade_opacity (TimeOutLockScreen *lock_screen,
                                                          gdouble            opacity);
static void     time_out_lock_screen_fade_cancel      (TimeOutLockScreen     *lock_screen);
static void     time_out_lock_screen_fade_commit      (TimeOutLockScreen     *lock_screen);
static void     time_out_lock_screen_fade_start       (TimeOutLockScreen     *lock_screen,
                                                       const gchar           *image_css,
                                                       gint                   duration_ms);
static gboolean time_out_lock_screen_fade_step        (gpointer               user_data);
static void     time_out_lock_screen_set_image_content_style (TimeOutLockScreen *lock_screen,
                                                              gboolean           enable);
static void     time_out_lock_screen_apply_language (TimeOutLockScreen      *lock_screen);
static void     time_out_lock_screen_apply_message_style (TimeOutLockScreen  *lock_screen);
static void     time_out_lock_screen_update_message_overhang (TimeOutLockScreen *lock_screen);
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

  /* Hide the message/countdown/buttons panel (the "hide break window" option).
   * With a full-screen picture the picture stays; with the plain lock-screen
   * action only the dim full-screen cover is shown. */
  guint           hide_content : 1;
  gchar          *image_css;      /* CSS declarations used to paint the background image */
  /* Cross-fade between rotating images. Each screen has two stacked image
   * layers: the base layer shows the current picture, the fade layer shows the
   * next one and its opacity is raised from 0 to 1. When the fade ends the new
   * CSS is committed to the base layer, so the fully transparent fade layer
   * never has to blend more than one transition. */
  guint           image_fade_source;   /* source id while a cross-fade runs */
  gint64          image_fade_start_time; /* monotonic start of the current fade */
  gint            image_fade_duration_ms;
  gdouble         image_fade_opacity;  /* current opacity of the fade layers */
  gchar          *image_fade_target_css; /* CSS to commit when the fade ends */

  /* Widgets */
  GtkWidget      *window;
  GPtrArray      *image_windows;  /* extra per-monitor full-screen image windows */
  GtkWidget      *image_base_layer; /* main-screen background image layer */
  GtkWidget      *image_fade_layer; /* main-screen incoming image layer */
  GtkWidget      *content_box;    /* inner box, used for CSS fade-in */
  GtkWidget      *button_box;     /* button row, used to compute minimum width */
  GtkCssProvider *opacity_provider;
  GtkCssProvider *image_content_provider; /* opaque, readable panel over dark images */
  GtkWidget      *time_label;
  GtkWidget      *message_label;  /* random break message */
  GtkWidget      *message_scroll; /* scrolled window wrapping message_label */
  gchar          *message_text;   /* stored so it can be re-applied after show */
  gint            message_index;  /* index into break_message_table, -1 = none */
  gchar          *message_font;   /* Pango font description, NULL = built-in style */
  gint            window_x;       /* break-window position, -100..100 percent of
                                   * half a screen from the screen centre */
  gint            window_y;       /* same, but positive = up */
  GtkWidget      *postpone_button;
  GtkWidget      *lock_button;
  GtkWidget      *resume_button;
  GtkWidget      *cancel_button;      /* cancel the current break */
  GtkWidget      *progress;
  GtkWidget      *image;          /* icon or custom break image */

  /* Seat */
  GdkSeat        *seat;
  guint           seat_grabbed : 1;  /* whether this object holds the keyboard grab */

  /* Preview mode. The settings dialog can show the break window exactly as it
   * will appear - position, size, font, message - without starting a break.
   * A preview holds no grab and runs no countdown, so it must be told apart
   * from a real break everywhere that matters. */
  guint           preview : 1;
  /* A preview of the image action is shown the way the break really shows it:
   * full screen, one picture per monitor. The ordinary preview is a small
   * window, because a small window is what the user is positioning; a
   * full-screen action has no position to judge and pretending it does would
   * be the misleading case. */
  guint           preview_fullscreen : 1;
  guint           preview_timeout_id;
  guint           preview_click_handler;  /* id of the click-to-dismiss handler */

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

  /* Register 'preview-ended' signal.
   *
   * A preview can start things the window itself does not own - the image
   * rotation timer and an external video player live in the plugin. When the
   * preview closes (timeout, click, or hide()) it must say so, otherwise those
   * would outlive it: a video player running over the settings dialog with no
   * break to stop it. */
  g_signal_new ("preview-ended",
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
  GtkWidget       *vbox;
  GtkWidget       *button_box;
  GtkWidget       *spacer;
  GtkCssProvider  *provider;

  lock_screen->display_seconds = TRUE;
  /* -1 means "no countdown has been set yet". It must not start at 0:
   * apply_language() refreshes the countdown whenever remaining_seconds >= 0,
   * so a zero initial value makes a language change (e.g. loading the saved
   * break-window language at startup) render "The break is over." in a window
   * that has not even shown a break yet. */
  lock_screen->remaining_seconds = -1;
  lock_screen->allow_postpone = TRUE;
  lock_screen->show_resume = FALSE;
  lock_screen->display_hours = FALSE;
  lock_screen->language = TIME_OUT_LANG_AUTO;
  lock_screen->image_fullscreen = FALSE;
  lock_screen->hide_content = FALSE;
  lock_screen->image_css = NULL;
  lock_screen->image_fade_source = 0;
  lock_screen->image_fade_start_time = 0;
  lock_screen->image_fade_duration_ms = 0;
  lock_screen->image_fade_opacity = 0.0;
  lock_screen->image_fade_target_css = NULL;
  lock_screen->image_content_provider = NULL;
  lock_screen->image_windows = g_ptr_array_new_with_free_func ((GDestroyNotify) gtk_widget_destroy);
  lock_screen->seat = NULL;
  lock_screen->seat_grabbed = FALSE;
  lock_screen->fadeout = NULL;
  lock_screen->preview = FALSE;
  lock_screen->preview_fullscreen = FALSE;
  lock_screen->preview_timeout_id = 0;
  lock_screen->preview_click_handler = 0;
  lock_screen->message_text = NULL;
  lock_screen->message_index = -1;
  lock_screen->message_font = NULL;
  lock_screen->window_x = 0;
  lock_screen->window_y = 0;

  /* Create information window. The width is fixed for a stable reading
   * rhythm; the height is measured from the content in place_window() (icon,
   * countdown, message, progress bar, one button row). A fixed 320px height
   * used to be taller than the content, and the button row absorbed the
   * leftover space, which made a lone button look like a tall blank panel. */
  lock_screen->window = g_object_new (GTK_TYPE_WINDOW, "type", GTK_WINDOW_POPUP, NULL);
  gtk_window_set_default_size (GTK_WINDOW (lock_screen->window), 360, 200);
  gtk_widget_realize (lock_screen->window);

  /* Create the background stack: a base image layer, a fade layer on top of
   * it for cross-fading and the content box at the top. The base layer is the
   * main child so it always stretches to the whole window; the content box is
   * an overlay child, which still honours its margins/alignment in the
   * full-screen image layout. */
  {
    GtkWidget *overlay = gtk_overlay_new ();
    GtkWidget *base_layer;
    GtkWidget *fade_layer;

    gtk_container_add (GTK_CONTAINER (lock_screen->window), overlay);

    base_layer = time_out_lock_screen_layer_new ();
    gtk_container_add (GTK_CONTAINER (overlay), base_layer);
    lock_screen->image_base_layer = base_layer;

    fade_layer = time_out_lock_screen_layer_new ();
    gtk_overlay_add_overlay (GTK_OVERLAY (overlay), fade_layer);
    gtk_overlay_set_overlay_pass_through (GTK_OVERLAY (overlay), fade_layer, TRUE);
    lock_screen->image_fade_layer = fade_layer;

    /* Create layout box */
    vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
    gtk_overlay_add_overlay (GTK_OVERLAY (overlay), vbox);
    gtk_widget_show (overlay);
    gtk_widget_show (base_layer);
    gtk_widget_show (fade_layer);
    gtk_widget_show (vbox);
    lock_screen->content_box = vbox;
  }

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

  /* The break window no longer draws the ChronoGuard alarm icon. The image
   * widget is kept as an empty placeholder because image mode still hides it
   * to let the full-screen background show through; removing the widget would
   * leave those hide/show calls pointing at nothing. It is never shown, so no
   * icon takes up space in the ordinary small break window. */
  lock_screen->image = gtk_image_new ();
  gtk_widget_set_halign (lock_screen->image, GTK_ALIGN_CENTER);
  gtk_widget_set_valign (lock_screen->image, GTK_ALIGN_CENTER);
  gtk_widget_set_no_show_all (lock_screen->image, TRUE);
  gtk_container_add (GTK_CONTAINER (vbox), lock_screen->image);

  /* Create widget for displaying the remaining time */
  lock_screen->time_label = gtk_label_new (NULL);
  gtk_label_set_use_markup (GTK_LABEL (lock_screen->time_label), TRUE);
  gtk_box_pack_start (GTK_BOX (vbox), lock_screen->time_label, FALSE, FALSE, 12);
  gtk_widget_show (lock_screen->time_label);

  /* Create an optional message label (random break message) inside a
   * scrolled window. Normally the scrolled window has zero minimum height and
   * propagates the label's natural width/height, so the window grows to fit the
   * text exactly as before. When the 45%-of-screen height cap bites, the label
   * scrolls inside the remaining space instead of pushing the button row off
   * the window. */
  {
    GtkWidget *message_scroll = gtk_scrolled_window_new (NULL, NULL);

    gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (message_scroll),
                                    GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_height (GTK_SCROLLED_WINDOW (message_scroll), 0);
    gtk_scrolled_window_set_propagate_natural_width (GTK_SCROLLED_WINDOW (message_scroll), TRUE);
    gtk_scrolled_window_set_propagate_natural_height (GTK_SCROLLED_WINDOW (message_scroll), TRUE);
    gtk_widget_set_no_show_all (message_scroll, TRUE);
    gtk_box_pack_start (GTK_BOX (vbox), message_scroll, FALSE, FALSE, 6);

    lock_screen->message_label = gtk_label_new (NULL);
    gtk_label_set_line_wrap (GTK_LABEL (lock_screen->message_label), TRUE);
    gtk_label_set_justify (GTK_LABEL (lock_screen->message_label), GTK_JUSTIFY_CENTER);
    gtk_widget_set_halign (lock_screen->message_label, GTK_ALIGN_CENTER);
    time_out_lock_screen_apply_message_style (lock_screen);
    gtk_container_add (GTK_CONTAINER (message_scroll), lock_screen->message_label);
    gtk_widget_show (lock_screen->message_label);
    /* The scrolled window follows the label's visibility via a "show" binding
     * set below, so hiding the message also hides its scroll container. */
    lock_screen->message_scroll = message_scroll;
    g_object_bind_property (lock_screen->message_label, "visible",
                            message_scroll, "visible",
                            G_BINDING_SYNC_CREATE);
  }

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
  lock_screen->button_box = button_box;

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

  /* Drop a running preview's timeout and click handler before the window goes
   * away, otherwise the timeout would fire on a destroyed widget. */
  time_out_lock_screen_stop_preview (lock_screen);

  /* Stop any image cross-fade */
  time_out_lock_screen_fade_cancel (lock_screen);

  /* Destroy fadeout if necessary */
  if (lock_screen->fadeout)
    time_out_fadeout_destroy (lock_screen->fadeout);

  /* Release CSS providers */
  if (lock_screen->opacity_provider != NULL)
    g_object_unref (lock_screen->opacity_provider);
  if (lock_screen->image_content_provider != NULL)
    g_object_unref (lock_screen->image_content_provider);

  /* Free stored message, font and image CSS */
  g_free (lock_screen->message_text);
  g_free (lock_screen->message_font);
  g_free (lock_screen->image_css);
  g_free (lock_screen->image_fade_target_css);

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
                                                 "_Postpone", "推迟(_P)"));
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



/* Where the content panel goes inside a monitor, given the configured
 * percentages.
 *
 * Shared by both layouts so a percentage means the same thing whether the panel
 * is the whole window (the message action) or sits on top of a full-screen
 * picture (the image action). The maths is the small-window maths: start from
 * the centre of the monitor, shift by a percentage of half the monitor, then
 * clamp so the panel never leaves the screen. */
static void
time_out_lock_screen_content_position (TimeOutLockScreen   *lock_screen,
                                       const GdkRectangle  *monitor,
                                       gint                 box_w,
                                       gint                 box_h,
                                       gint                *x_out,
                                       gint                *y_out)
{
  gint pct_x, pct_y;
  gint x, y;

  pct_x = CLAMP (lock_screen->window_x, -100, 100);
  pct_y = CLAMP (lock_screen->window_y, -100, 100);

  x = monitor->x + (monitor->width  - box_w) / 2
      + (monitor->width  / 2) * pct_x / 100;
  y = monitor->y + (monitor->height - box_h) / 2
      - (monitor->height / 2) * pct_y / 100;

  *x_out = CLAMP (x, monitor->x,
                  MAX (monitor->x, monitor->x + monitor->width - box_w));
  *y_out = CLAMP (y, monitor->y,
                  MAX (monitor->y, monitor->y + monitor->height - box_h));
}

/* Return the monitor whose geometry bounds the break window's size. Prefer the
 * monitor the window is already on; before it is mapped, fall back to the
 * primary monitor and then the first monitor. */
static gboolean
time_out_lock_screen_measure_monitor (TimeOutLockScreen *lock_screen,
                                      GdkRectangle      *geometry_out)
{
  GdkDisplay *display;
  GdkMonitor *monitor = NULL;

  display = gdk_display_get_default ();
  if (display == NULL)
    return FALSE;

  if (lock_screen->window != NULL &&
      gtk_widget_get_window (lock_screen->window) != NULL)
    monitor = gdk_display_get_monitor_at_window (
        display, gtk_widget_get_window (lock_screen->window));

  if (monitor == NULL)
    monitor = gdk_display_get_primary_monitor (display);
  if (monitor == NULL)
    monitor = gdk_display_get_monitor (display, 0);
  if (monitor == NULL)
    return FALSE;

  gdk_monitor_get_geometry (monitor, geometry_out);
  return geometry_out->width > 0 && geometry_out->height > 0;
}

/* Reserve the room Pango needs for glyphs that reach outside the logical line
 * box.
 *
 * Pango's logical extents do not include ink that hangs above or below them,
 * and some scripts stack marks there: Tibetan vowel signs above a consonant
 * cluster (and subjoined letters below) are the common case. A plain GtkLabel
 * draws those glyphs fine, but inside a GtkScrolledWindow the viewport clips at
 * the label's allocation, which sliced the tops of the first line whenever a
 * Tibetan message was shown.
 *
 * Measure the current layout and turn the positive overhang into top/bottom
 * margins, so the viewport's clip box includes the full glyphs. Ordinary text
 * has no overhang and keeps zero margins, and the margin is recomputed for
 * every message/font so larger type gets the reserve it actually needs. */
static void
time_out_lock_screen_update_message_overhang (TimeOutLockScreen *lock_screen)
{
  PangoLayout  *layout;
  PangoRectangle ink;
  PangoRectangle logical;
  gint          top = 0;
  gint          bottom = 0;

  if (lock_screen->message_label == NULL)
    return;

  layout = gtk_label_get_layout (GTK_LABEL (lock_screen->message_label));
  if (layout != NULL)
    {
      pango_layout_get_pixel_extents (layout, &ink, &logical);

      if (ink.y < logical.y)
        top = logical.y - ink.y;
      if (ink.y + ink.height > logical.y + logical.height)
        bottom = (ink.y + ink.height) - (logical.y + logical.height);
    }

  gtk_widget_set_margin_top (lock_screen->message_label, top);
  gtk_widget_set_margin_bottom (lock_screen->message_label, bottom);
}

/* Choose the content size from the message, and pin it to the box.
 *
 * Split out of time_out_lock_screen_fit_height() because the full-screen image
 * layout needs the *size* of the panel without resizing the window: there the
 * window is the whole monitor and it is the panel that moves.
 *
 * Both dimensions are capped at TIME_OUT_MAX_SCREEN_PERCENT of the monitor,
 * even for a very long custom message or a huge font. Width never exceeds the
 * smaller of the reading-comfort cap and the screen cap; the minimum width is
 * derived from the visible button row so all buttons stay readable at the
 * narrowest size. When the content would be taller than the screen cap, the
 * message area is given a max_content_height and scrolls inside the remaining
 * space, keeping the countdown, progress bar and button row on screen. */
static void
time_out_lock_screen_measure_content (TimeOutLockScreen *lock_screen,
                                      gint              *width_out,
                                      gint              *height_out)
{
  GdkRectangle   monitor;
  gint           max_width;
  gint           max_height;
  gint           min_width;
  gint           width;
  gint           min_height;
  gint           natural_height;
  GtkRequisition minimum;
  GtkRequisition natural;

  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Give the label the margins its glyphs need before anything is measured;
   * the reserve is part of the height the window has to fit. */
  time_out_lock_screen_update_message_overhang (lock_screen);

  /* Screen-relative caps; keep the old fixed width cap when monitor geometry
   * cannot be queried. */
  if (time_out_lock_screen_measure_monitor (lock_screen, &monitor))
    {
      max_width = MIN (TIME_OUT_COMFORT_MAX_WIDTH,
                       monitor.width * TIME_OUT_MAX_SCREEN_PERCENT / 100);
      max_height = monitor.height * TIME_OUT_MAX_SCREEN_PERCENT / 100;
    }
  else
    {
      max_width = TIME_OUT_COMFORT_MAX_WIDTH;
      max_height = G_MAXINT;
    }
  max_width = MAX (max_width, 1);
  max_height = MAX (max_height, 1);

  /* Measure against a neutral layout.
   *
   * The box is height-for-width: how tall it wants to be depends on how wide it
   * is allowed to be. A previous placement in the full-screen layout left
   * START alignment and margins behind, which shrink the width available to the
   * box, so measuring without clearing them reported a panel many times its
   * real height (646px instead of 212px) - and that wrong height was then used
   * to compute the vertical position, putting the panel in the wrong place.
   * The caller sets alignment and margins again after measuring. */
  gtk_widget_set_margin_start (lock_screen->content_box, 0);
  gtk_widget_set_margin_end (lock_screen->content_box, 0);
  gtk_widget_set_margin_top (lock_screen->content_box, 0);
  gtk_widget_set_margin_bottom (lock_screen->content_box, 0);
  gtk_widget_set_halign (lock_screen->content_box, GTK_ALIGN_FILL);
  gtk_widget_set_valign (lock_screen->content_box, GTK_ALIGN_FILL);

  /* Drop the minimum width pinned by a previous call, otherwise it would keep
   * reporting the old width and a long message could never shrink back after
   * the user switches to a short one. Also lift any message-height cap from a
   * previous measurement before computing the natural width/height. */
  gtk_widget_set_size_request (lock_screen->content_box, -1, -1);
  if (lock_screen->message_scroll != NULL)
    gtk_scrolled_window_set_max_content_height (
        GTK_SCROLLED_WINDOW (lock_screen->message_scroll), -1);

  gtk_widget_get_preferred_size (lock_screen->content_box, &minimum, &natural);

  /* Minimum width: at least the original 360px and the box's own minimum
   * requisition (frame border/padding plus the button row's minimum width), and
   * additionally wide enough for the buttons' natural widths so no label is
   * squeezed at the narrowest size. The screen cap always wins. */
  min_width = MAX (TIME_OUT_BASE_MIN_WIDTH, minimum.width);
  if (lock_screen->button_box != NULL)
    {
      GtkRequisition button_minimum;
      GtkRequisition button_natural;

      gtk_widget_get_preferred_size (lock_screen->button_box,
                                     &button_minimum, &button_natural);
      min_width = MAX (min_width,
                       minimum.width + MAX (0, button_natural.width -
                                               button_minimum.width));
    }
  min_width = MIN (min_width, max_width);

  /* Prefer the natural width so a long message shows on fewer lines, but stay
   * within [min_width, max_width]. */
  width = CLAMP (natural.width, min_width, max_width);

  /* Pin the box's minimum width to the width we chose.
   *
   * Without this the box still advertises a narrower minimum (the message
   * label can wrap down to ~287px), and GTK then reserves the height that the
   * box would need *at that narrower width* -- four lines of message instead
   * of two. A GtkWindow will not shrink below its child's minimum request, so
   * the window came out ~66px taller than its content and the expanding spacer
   * above the button row swallowed the surplus: the big blank band between the
   * progress bar and the buttons. Pinning the minimum width makes the minimum
   * and natural heights agree at the real width. */
  gtk_widget_set_size_request (lock_screen->content_box, width, -1);

  /* Re-measure the height at the width we are actually going to use. The
   * natural height keeps a long message from being clipped; the minimum is a
   * floor in case the row of buttons is the tallest thing in the box. */
  gtk_widget_get_preferred_height_for_width (lock_screen->content_box, width,
                                             &min_height, &natural_height);

  /* If the content is taller than the screen cap, let the message scroll in
   * the space that remains after the fixed parts (countdown, progress bar,
   * button row and frame) so those never get pushed off the window. */
  if (lock_screen->message_scroll != NULL &&
      gtk_widget_get_visible (lock_screen->message_scroll) &&
      MAX (natural_height, min_height) > max_height)
    {
      gint fixed_min_height;
      gint fixed_height;
      gint message_budget;

      /* Cap the message to 1px and measure: the difference is everything the
       * layout needs apart from the message, including box spacing. */
      gtk_scrolled_window_set_max_content_height (
          GTK_SCROLLED_WINDOW (lock_screen->message_scroll), 1);
      gtk_widget_get_preferred_height_for_width (lock_screen->content_box,
                                                 width, &fixed_min_height,
                                                 &fixed_height);
      fixed_height = MAX (fixed_height - 1, 0);

      message_budget = max_height - fixed_height;
      gtk_scrolled_window_set_max_content_height (
          GTK_SCROLLED_WINDOW (lock_screen->message_scroll),
          MAX (message_budget, 1));

      gtk_widget_get_preferred_height_for_width (lock_screen->content_box,
                                                 width,
                                                 &min_height,
                                                 &natural_height);
    }

  /* gtk_window_resize() asserts on a non-positive height, so never report 0,
   * and never exceed the screen cap. */
  *width_out = width;
  *height_out = CLAMP (MAX (MAX (natural_height, min_height), 1),
                       1, max_height);
}

/* Put the content panel at the configured position inside a monitor-sized
 * window, i.e. when a full-screen picture is the background.
 *
 * The window cannot be moved here - covering the monitor is the point - so the
 * panel moves instead. START alignment plus margins gives it an exact top-left
 * corner: with CENTER alignment the resulting shift would be half the
 * difference between the two margins, which is harder to reason about and would
 * have needed doubled values. */
static void
time_out_lock_screen_place_content_in_monitor (TimeOutLockScreen  *lock_screen,
                                               const GdkRectangle *monitor)
{
  gint width, height;
  gint x, y;

  time_out_lock_screen_measure_content (lock_screen, &width, &height);
  time_out_lock_screen_content_position (lock_screen, monitor, width, height,
                                         &x, &y);

  gtk_widget_set_halign (lock_screen->content_box, GTK_ALIGN_START);
  gtk_widget_set_valign (lock_screen->content_box, GTK_ALIGN_START);
  gtk_widget_set_margin_start (lock_screen->content_box, x - monitor->x);
  gtk_widget_set_margin_top (lock_screen->content_box, y - monitor->y);
  gtk_widget_set_margin_end (lock_screen->content_box, 0);
  gtk_widget_set_margin_bottom (lock_screen->content_box, 0);
}

/* Re-position the panel over the full-screen picture. Called again after the
 * message text is applied on show: the text changes the measured size, and the
 * position is expressed through the panel's centre, so a stale placement would
 * be off by half the difference. */
static void
time_out_lock_screen_reposition_image_content (TimeOutLockScreen *lock_screen)
{
  GdkDisplay  *display;
  GdkMonitor  *primary;
  GdkRectangle geometry;

  display = gdk_display_get_default ();
  if (display == NULL)
    return;

  primary = gdk_display_get_primary_monitor (display);
  if (primary == NULL)
    return;

  gdk_monitor_get_geometry (primary, &geometry);
  time_out_lock_screen_place_content_in_monitor (lock_screen, &geometry);
}

/* Size the small window from its content, capped at 45% of the monitor in both
 * dimensions.
 *
 * Width starts at 360 (or whatever the visible buttons need) and grows when the
 * message needs it: a user-defined message can be a whole sentence, and
 * wrapping it into a narrow column made the window tall and awkward. Width is
 * capped by the reading-comfort limit and the screen-relative limit so a very
 * long paragraph still wraps instead of turning the window into a full-screen
 * bar. Height is content-driven up to the screen-relative cap; beyond that the
 * message scrolls so the button row stays visible.
 *
 * Height must be measured *at the chosen width*, not taken from the plain
 * minimum requisition. The message label wraps, so the box is height-for-width:
 * measured at its narrowest width it wants more height than it does once it is
 * as wide as the window really is. Asking for the minimum height therefore
 * over-sized the window, and the expanding spacer above the button row quietly
 * swallowed the difference -- that was the large blank band between the
 * progress bar and the buttons.
 *
 * Called both before centering and again after the message label is
 * (re)applied on show, so late text is never clipped. */
static void
time_out_lock_screen_fit_height (TimeOutLockScreen *lock_screen)
{
  gint width, height;

  time_out_lock_screen_measure_content (lock_screen, &width, &height);

  gtk_window_set_default_size (GTK_WINDOW (lock_screen->window), width, height);
  gtk_window_resize (GTK_WINDOW (lock_screen->window), width, height);
}

/* Move the small window to a position given as a percentage of the monitor.
 *
 * Percentages, not pixels, because a percentage reads the same on every screen:
 * X = 50 means "the middle of the right half" whether the monitor is 1920 or
 * 3840 wide, while the equivalent pixel count has to be recomputed by hand.
 *
 * Both axes are measured from the *centre* of the screen and say where the
 * *centre* of the window goes. The scale is half a screen per 100%, which makes
 * the round numbers land where they are expected to:
 *
 *   X: -100 = left edge, -50 = middle of the left half, 0 = centre,
 *      +50 = middle of the right half, +100 = right edge.
 *   Y: +100 = top edge, +50 = middle of the top half, 0 = centre,
 *      -50 = middle of the bottom half, -100 = bottom edge.
 *
 * So 50% is exactly a quarter of the way in from the centre, i.e. the middle of
 * a half - the number matches what the eye expects rather than depending on how
 * wide the window happens to be.
 *
 * Positive Y is *up*, which is how people describe a position ("upper right")
 * and the opposite of GTK's own y axis; the flip happens below.
 *
 * The result is clamped so the whole window stays on the monitor. That only
 * ever bites at the extremes: -100 puts the window's *centre* on the left edge,
 * which would leave half of it off-screen, so the clamp parks it flush against
 * the edge instead. In other words +-100 means "as far as it goes", and every
 * value in between keeps its literal meaning. The clamp is also what stops a
 * hand-edited rc file from stranding the window off-screen. */
static void
time_out_lock_screen_move_anchored (TimeOutLockScreen *lock_screen)
{
  GdkDisplay  *display;
  GdkMonitor  *monitor;
  GdkRectangle geometry;
  gint         win_w, win_h;
  gint         pct_x, pct_y;
  gint         x, y;

  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  display = gdk_display_get_default ();
  monitor = (display != NULL)
              ? gdk_display_get_monitor_at_window (
                    display, gtk_widget_get_window (lock_screen->window))
              : NULL;

  if (monitor == NULL && display != NULL)
    monitor = gdk_display_get_primary_monitor (display);

  if (monitor == NULL)
    {
      /* No monitor information (or the window is not realized yet): fall back
       * to the historical centering, which is also (0,0). */
      xfce_gtk_window_center_on_active_screen (
          GTK_WINDOW (lock_screen->window));
      return;
    }

  gdk_monitor_get_geometry (monitor, &geometry);

  win_w = gtk_widget_get_allocated_width (lock_screen->window);
  win_h = gtk_widget_get_allocated_height (lock_screen->window);

  /* window_x/window_y are percentages: 100% = half a monitor, so the shift is
   * (percentage / 100) * (monitor / 2). GTK's y axis grows downwards while the
   * setting grows upwards, hence the minus sign on Y. */
  pct_x = CLAMP (lock_screen->window_x, -100, 100);
  pct_y = CLAMP (lock_screen->window_y, -100, 100);

  x = geometry.x + (geometry.width  - win_w) / 2
      + (geometry.width  / 2) * pct_x / 100;
  y = geometry.y + (geometry.height - win_h) / 2
      - (geometry.height / 2) * pct_y / 100;

  /* Keep every pixel on the monitor. The upper bound can fall below the lower
   * one when the window is larger than the screen; MAX() then keeps it pinned
   * to the monitor origin rather than flying off to the negative side. */
  x = CLAMP (x, geometry.x,
             MAX (geometry.x, geometry.x + geometry.width - win_w));
  y = CLAMP (y, geometry.y,
             MAX (geometry.y, geometry.y + geometry.height - win_h));

  gtk_window_move (GTK_WINDOW (lock_screen->window), x, y);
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

  /* A preview is normally the small window, even when the configured action is
   * image mode: full-screen images have no position and no size to judge, and
   * a preview that covered the whole screen would hide the settings dialog the
   * user is adjusting.
   *
   * The exception is a preview that is explicitly full screen (the image and
   * video actions). There the whole point is to see the picture filling the
   * monitor, and the window is dismissed by the same click/timeout as before,
   * so it cannot trap anyone. */
  if (!lock_screen->image_fullscreen ||
      (lock_screen->preview && !lock_screen->preview_fullscreen))
    {
      /* Restore the normal small-window layout (a previous break may have
       * been full-screen in image mode), then place it by the centre offset
       * the settings dialog configures. The margins belong to the full-screen
       * layout, where they *are* the position; leaving them set here would
       * inset the panel inside a window that was already sized to it. */
      gtk_widget_set_margin_start (lock_screen->content_box, 0);
      gtk_widget_set_margin_top (lock_screen->content_box, 0);
      gtk_widget_set_halign (lock_screen->content_box, GTK_ALIGN_FILL);
      gtk_widget_set_valign (lock_screen->content_box, GTK_ALIGN_FILL);
      time_out_lock_screen_fit_height (lock_screen);
      time_out_lock_screen_move_anchored (lock_screen);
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

  /* Main window covers the primary monitor, with the content panel placed by
   * the configured position. The window itself cannot move - covering the whole
   * monitor is the point of the image action - so the percentage moves the
   * panel inside it instead. */
  gdk_monitor_get_geometry (primary, &geometry);
  gtk_window_move (GTK_WINDOW (lock_screen->window), geometry.x, geometry.y);
  gtk_window_resize (GTK_WINDOW (lock_screen->window),
                     geometry.width, geometry.height);
  time_out_lock_screen_place_content_in_monitor (lock_screen, &geometry);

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
       * stacked pair of child boxes in it that expand to fill the whole window
       * and apply the background image CSS to those boxes instead: the base
       * layer shows the current picture, the fade layer takes the incoming one
       * during a rotation cross-fade, exactly like on the main screen. */
      {
        GtkWidget *overlay = gtk_overlay_new ();
        GtkWidget *base_layer;
        GtkWidget *fade_layer;

        gtk_container_add (GTK_CONTAINER (win), overlay);

        base_layer = time_out_lock_screen_layer_new ();
        gtk_container_add (GTK_CONTAINER (overlay), base_layer);
        time_out_lock_screen_layer_set_css (base_layer, lock_screen->image_css);

        fade_layer = time_out_lock_screen_layer_new ();
        gtk_overlay_add_overlay (GTK_OVERLAY (overlay), fade_layer);
        gtk_overlay_set_overlay_pass_through (GTK_OVERLAY (overlay), fade_layer, TRUE);
        if (lock_screen->image_fade_source != 0 &&
            lock_screen->image_fade_target_css != NULL)
          {
            time_out_lock_screen_fade_layer_set_image (
                fade_layer, lock_screen->image_fade_target_css);
            time_out_lock_screen_fade_layer_set_opacity (
                fade_layer, lock_screen->image_fade_opacity);
          }
        else
          time_out_lock_screen_fade_layer_set_opacity (fade_layer, 0.0);

        g_object_set_data (G_OBJECT (win), "cg-base-layer", base_layer);
        g_object_set_data (G_OBJECT (win), "cg-fade-layer", fade_layer);

        gtk_widget_show (overlay);
        gtk_widget_show (base_layer);
        gtk_widget_show (fade_layer);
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

  /* With the break window hidden and no full-screen picture, the lock-screen
   * action shows only its dim full-screen cover: no panel, no window to grab
   * the keyboard with. The caller ends the break when its time is up. */
  if (lock_screen->hide_content && !lock_screen->image_fullscreen)
    {
      g_clear_pointer (&lock_screen->fadeout, time_out_fadeout_destroy);
      lock_screen->fadeout = time_out_fadeout_new (display);
      gdk_display_flush (display);
      return TRUE;
    }

  /* Create fadeout */
  g_clear_pointer (&lock_screen->fadeout, time_out_fadeout_destroy);
  lock_screen->fadeout = time_out_fadeout_new (display);

  /* Push out changes */
  gdk_display_flush (display);

  lock_screen->max_seconds = max_sec;

  /* Apply the panel visibility for this break (a full-screen picture may show
   * with the panel hidden when the "hide break window" option is on). */
  if (lock_screen->hide_content)
    gtk_widget_hide (lock_screen->content_box);
  else
    gtk_widget_show (lock_screen->content_box);

  /* Set the countdown to the real starting value before placing and showing
   * the window, so both the measured size and the visible text use it.
   * Otherwise the label still carries whatever text a previous break or a
   * language change left behind - including "The break is over." - until the
   * first countdown tick arrives. */
  time_out_lock_screen_set_remaining (lock_screen, max_sec);

  /* Center on the active monitor, or span all screens in image mode */
  time_out_lock_screen_place_window (lock_screen);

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
   * without it. Grow the window so the text is never clipped, then re-apply
   * the position: the target is the window's centre, so a height change without
   * a re-place would shift where the window actually sits.
   *
   * The same applies to the image layout, where the window is the monitor and
   * the panel inside it is what moved: a taller panel changes where its centre
   * lands, so the panel has to be placed again. */
  if (!lock_screen->image_fullscreen)
    {
      time_out_lock_screen_fit_height (lock_screen);
      time_out_lock_screen_move_anchored (lock_screen);
    }
  else
    time_out_lock_screen_reposition_image_content (lock_screen);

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

  /* Close a preview if one is running. Its buttons were left sensitive on
   * purpose (see show_preview); a real break resets them from scratch in
   * time_out_start_lock_countdown(), so nothing has to be undone here beyond
   * dropping the timeout and the click handler. Clearing preview_fullscreen
   * here as well keeps the next break from inheriting a full-screen layout. */
  lock_screen->preview_fullscreen = FALSE;
  if (lock_screen->preview)
    time_out_lock_screen_stop_preview (lock_screen);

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

  /* Restore the panel for the next ordinary break window. */
  lock_screen->hide_content = FALSE;
  gtk_widget_show (lock_screen->content_box);

  /* Hide information window */
  gtk_widget_hide (lock_screen->window);
}



/* ------------------------------------------------------------------------- *
 * Preview mode
 *
 * The settings dialog needs to answer "what will this look like?" for the
 * break window position, its size, the message font and the message itself.
 * Reading numbers out of spin buttons cannot answer that, so a preview shows
 * the real window with the settings as they are right now.
 *
 * A preview reuses the same TimeOutLockScreen object and the same widgets as a
 * real break: the point is that what you see is what you get, and a second
 * hand-built window would drift from the real one the first time either
 * changes. What it does NOT do is start a break - no countdown, no keyboard
 * grab (a preview that swallows all input would trap the user in the settings
 * dialog), no screensaver, no command, no fade-in.
 * ------------------------------------------------------------------------- */

#define TIME_OUT_PREVIEW_SECONDS 5

static void
time_out_lock_screen_preview_dismiss (TimeOutLockScreen *lock_screen)
{
  time_out_lock_screen_stop_preview (lock_screen);
  g_clear_pointer (&lock_screen->fadeout, time_out_fadeout_destroy);
  gtk_widget_show (lock_screen->content_box);
  gtk_widget_hide (lock_screen->window);
}

static gboolean
time_out_lock_screen_preview_timeout (gpointer data)
{
  TimeOutLockScreen *lock_screen = TIME_OUT_LOCK_SCREEN (data);

  lock_screen->preview_timeout_id = 0;
  time_out_lock_screen_preview_dismiss (lock_screen);

  /* Returning FALSE removes the source; the id is already cleared above so
   * stop_preview() does not try to remove it a second time. */
  return G_SOURCE_REMOVE;
}

/* Any click (or key press) on the preview window closes it: a preview that
 * insists on its full five seconds is an annoyance, not a feature.
 *
 * The event is stopped here rather than allowed to propagate. It arrives at the
 * toplevel before it reaches a button, so stopping it is what keeps a click on
 * "Postpone" from postponing the *next* real break - and it means the buttons
 * can stay sensitive, so the preview shows them exactly as a break would
 * instead of as a row of greyed-out placeholders. */
static gboolean
time_out_lock_screen_preview_clicked (GtkWidget *widget,
                                      GdkEvent  *event,
                                      gpointer   data)
{
  TimeOutLockScreen *lock_screen = TIME_OUT_LOCK_SCREEN (data);

  time_out_lock_screen_preview_dismiss (lock_screen);
  return GDK_EVENT_STOP;
}


gboolean
time_out_lock_screen_preview_active (TimeOutLockScreen *lock_screen)
{
  g_return_val_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen), FALSE);
  return lock_screen->preview;
}



void
time_out_lock_screen_stop_preview (TimeOutLockScreen *lock_screen)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  if (lock_screen->preview_timeout_id != 0)
    {
      g_source_remove (lock_screen->preview_timeout_id);
      lock_screen->preview_timeout_id = 0;
    }

  if (lock_screen->preview_click_handler != 0)
    {
      g_signal_handler_disconnect (lock_screen->window,
                                   lock_screen->preview_click_handler);
      lock_screen->preview_click_handler = 0;
    }

  if (lock_screen->preview)
    {
      lock_screen->preview = FALSE;
      /* Restore the small-window layout promise: the next break must not
       * inherit the full-screen preview's geometry. */
      lock_screen->preview_fullscreen = FALSE;

      /* Tell the plugin to stop whatever the preview started outside this
       * object (image rotation, an external video player). Emitted only on a
       * real change, not on every call, so show_preview()'s deliberate
       * "stop then restart" refresh does not kill its own rotation. */
      g_signal_emit_by_name (lock_screen, "preview-ended");
    }
}



gboolean
time_out_lock_screen_show_preview (TimeOutLockScreen *lock_screen,
                                   gint               max_sec,
                                   gboolean           fullscreen)
{
  g_return_val_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen), FALSE);

  /* A real break owns the window and the whole screen; previewing on top of
   * it would be confusing and would have to fight it for the grab. A cover-
   * only break has no visible window but does own the fadeout layer. */
  if (!lock_screen->preview &&
      (gtk_widget_get_visible (lock_screen->window) ||
       lock_screen->fadeout != NULL))
    return FALSE;

  /* Re-running a preview while one is up is a no-op refresh rather than an
   * error: the settings dialog may want to re-preview after every change. If
   * it is already showing, just restart the dismissal timer. */
  if (lock_screen->preview)
    {
      if (lock_screen->preview_timeout_id != 0)
        g_source_remove (lock_screen->preview_timeout_id);
      lock_screen->preview_timeout_id = 0;
    }

  lock_screen->preview = TRUE;
  lock_screen->preview_fullscreen = fullscreen;
  lock_screen->max_seconds = max_sec;

  /* Cover-only preview (hidden break window with the lock-screen or
   * screensaver action): just the dim full-screen layer for the usual few
   * seconds. There is no visible window to click, so dismissal is by timeout.
   * If a panel preview was running (toggling the option mid-preview), hide
   * its window so the two states never show at once. */
  if (lock_screen->hide_content && !fullscreen)
    {
      GdkDisplay *display = gdk_display_get_default ();
      gtk_widget_hide (lock_screen->window);
      if (display != NULL)
        {
          if (lock_screen->fadeout == NULL)
            lock_screen->fadeout = time_out_fadeout_new (display);
          gdk_display_flush (display);
        }
      lock_screen->preview_timeout_id = g_timeout_add_seconds (
          TIME_OUT_PREVIEW_SECONDS,
          time_out_lock_screen_preview_timeout, lock_screen);
      return TRUE;
    }

  /* Going the other way (cover preview -> panel preview): drop the cover so
   * the dim layer does not sit behind the window. Apply the panel visibility
   * too, so toggling the option updates the preview immediately. */
  g_clear_pointer (&lock_screen->fadeout, time_out_fadeout_destroy);
  if (lock_screen->hide_content)
    gtk_widget_hide (lock_screen->content_box);
  else
    gtk_widget_show (lock_screen->content_box);

  /* Progress bar and countdown reflect the configured break length, so the
   * size and text of the window are previewed together with everything else.
   * A preview runs no countdown, so set_remaining() must be called explicitly
   * here - otherwise the label would keep a stale "The break is over." from a
   * previous break or from loading the break-window language. */
  time_out_lock_screen_set_remaining (lock_screen, max_sec);
  gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR (lock_screen->progress), 1.0);

  /* Place it with the configured position, then size it from the content.
   * This is the same pair of calls a real break makes, so the geometry the
   * user judges is the geometry they will get. */
  time_out_lock_screen_place_window (lock_screen);

  /* A preview never needs the escape hatches to work: they exist to leave a
   * break, and there is no break to leave. They stay *sensitive* so the
   * preview shows them the way a break would - a greyed-out row would make the
   * preview lie about the one thing it is for. The click handler below stops
   * the press before it reaches them, so nothing can be postponed or
   * cancelled. */
  gtk_widget_set_sensitive (lock_screen->postpone_button, TRUE);
  gtk_widget_set_sensitive (lock_screen->lock_button, TRUE);
  gtk_widget_set_sensitive (lock_screen->cancel_button, TRUE);

  gtk_widget_show_now (lock_screen->window);

  /* Re-apply the message after the window is mapped, exactly like show():
   * setting label text before mapping can be lost during realization, and the
   * message is one of the things being previewed. */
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

  /* The label may only have got its text now, so the height measured in
   * place_window() can be short. Re-measure with the text in place. A small
   * preview is measured too even when the configured action is image mode; a
   * full-screen preview is sized by its monitor and must not be shrunk back. */
  if (!lock_screen->image_fullscreen ||
      (lock_screen->preview && !lock_screen->preview_fullscreen))
    {
      time_out_lock_screen_fit_height (lock_screen);

      /* The window just changed height, and the target position is expressed
       * through the window's *centre*, so a stale placement is off by half the
       * difference. Re-apply it now instead of leaving the bottom edge a few
       * pixels below where it was asked to be. */
      time_out_lock_screen_move_anchored (lock_screen);
    }
  else
    {
      /* Full-screen preview: the window is the monitor, so it is the panel
       * inside it that has to be placed again after the text arrived. */
      time_out_lock_screen_reposition_image_content (lock_screen);
    }

  /* Click or key press anywhere on the preview dismisses it. */
  lock_screen->preview_click_handler = g_signal_connect (
      lock_screen->window, "button-press-event",
      G_CALLBACK (time_out_lock_screen_preview_clicked), lock_screen);

  lock_screen->preview_timeout_id = g_timeout_add_seconds (
      TIME_OUT_PREVIEW_SECONDS,
      time_out_lock_screen_preview_timeout, lock_screen);

  return TRUE;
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



/* Apply the configured font to the message label. A Pango font description
 * carries family, style and size together, so one string covers both the
 * "font" and "size" settings. NULL keeps the original bold 12pt look. */
static void
time_out_lock_screen_apply_message_style (TimeOutLockScreen *lock_screen)
{
  PangoAttrList *attrs;

  if (lock_screen->message_label == NULL)
    return;

  attrs = pango_attr_list_new ();

  if (lock_screen->message_font != NULL && *lock_screen->message_font != '\0')
    {
      PangoFontDescription *desc =
          pango_font_description_from_string (lock_screen->message_font);

      pango_attr_list_insert (attrs, pango_attr_font_desc_new (desc));
      pango_font_description_free (desc);
    }
  else
    {
      pango_attr_list_insert (attrs, pango_attr_weight_new (PANGO_WEIGHT_BOLD));
      pango_attr_list_insert (attrs, pango_attr_size_new (12 * PANGO_SCALE));
    }

  gtk_label_set_attributes (GTK_LABEL (lock_screen->message_label), attrs);
  pango_attr_list_unref (attrs);
}

void
time_out_lock_screen_set_message_font (TimeOutLockScreen *lock_screen,
                                       const gchar       *font_name)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  if (g_strcmp0 (lock_screen->message_font, font_name) == 0)
    return;

  g_free (lock_screen->message_font);
  lock_screen->message_font = (font_name != NULL && *font_name != '\0')
                                ? g_strdup (font_name)
                                : NULL;

  time_out_lock_screen_apply_message_style (lock_screen);
  if (gtk_widget_get_realized (lock_screen->window))
    {
      if (!lock_screen->image_fullscreen)
        time_out_lock_screen_fit_height (lock_screen);
      else
        time_out_lock_screen_reposition_image_content (lock_screen);
    }
}

void
time_out_lock_screen_set_window_position (TimeOutLockScreen *lock_screen,
                                          gint               x,
                                          gint               y)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  if (lock_screen->window_x == x && lock_screen->window_y == y)
    return;

  lock_screen->window_x = x;
  lock_screen->window_y = y;

  /* If a break is already on screen, move it at once. The common path applies
   * the position before show(), so this is only for real-time configuration:
   * dragging the position spin buttons while the full-screen preview is up
   * should move the panel, not wait for the next preview. */
  if (gtk_widget_get_visible (lock_screen->window))
    {
      if (lock_screen->image_fullscreen)
        time_out_lock_screen_reposition_image_content (lock_screen);
      else
        time_out_lock_screen_move_anchored (lock_screen);
    }
}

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

  /* The label may have grown or shrunk; let the window fit its content with
   * the same 45%-of-screen sizing used everywhere else. */
  if (gtk_widget_get_realized (lock_screen->window))
    {
      if (!lock_screen->image_fullscreen)
        time_out_lock_screen_fit_height (lock_screen);
      else
        time_out_lock_screen_reposition_image_content (lock_screen);
    }
}

void
time_out_lock_screen_set_hide_content (TimeOutLockScreen *lock_screen,
                                       gboolean           hide)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  lock_screen->hide_content = hide;

  if (lock_screen->content_box == NULL)
    return;

  if (hide)
    gtk_widget_hide (lock_screen->content_box);
  else
    gtk_widget_show (lock_screen->content_box);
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

  /* Disable the escape hatches (postpone, cancel and lock) for the configured
   * period after a break starts, so a stray click cannot dismiss the break.
   * Hidden state is restored by the set_allow_* callbacks afterwards. */
  gtk_widget_set_sensitive (lock_screen->postpone_button, enabled);
  gtk_widget_set_sensitive (lock_screen->cancel_button, enabled);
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



/* A background image layer: an expanding box that paints nothing unless a
 * background-image CSS snippet is loaded into it. Every screen has two of
 * them stacked in a GtkOverlay (base + fade) below the content box, so a
 * change of picture can cross-fade instead of swapping in one frame. */
static GtkWidget *
time_out_lock_screen_layer_new (void)
{
  GtkWidget *layer = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);

  gtk_widget_set_hexpand (layer, TRUE);
  gtk_widget_set_vexpand (layer, TRUE);
  return layer;
}

/* Attach the per-layer provider the first time and reuse it afterwards, so
 * changing the picture never piles up CSS providers on the style context. */
static GtkCssProvider *
time_out_lock_screen_layer_provider (GtkWidget   *layer,
                                     const gchar *key)
{
  GtkCssProvider *provider;

  provider = g_object_get_data (G_OBJECT (layer), key);
  if (provider == NULL)
    {
      provider = gtk_css_provider_new ();
      gtk_style_context_add_provider (gtk_widget_get_style_context (layer),
                                      GTK_STYLE_PROVIDER (provider),
                                      GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
      g_object_set_data_full (G_OBJECT (layer), key, provider, g_object_unref);
    }
  return provider;
}

static void
time_out_lock_screen_layer_set_css (GtkWidget   *layer,
                                    const gchar *image_css)
{
  GtkCssProvider *provider;
  GError         *error = NULL;
  gchar          *css;

  if (layer == NULL)
    return;

  provider = time_out_lock_screen_layer_provider (layer, "cg-image-provider");
  if (image_css != NULL && *image_css != '\0')
    css = g_strdup_printf ("box { %s }", image_css);
  else
    css = g_strdup ("box { background-image: none; }");
  gtk_css_provider_load_from_data (provider, css, -1, &error);
  if (error != NULL)
    {
      g_warning ("Failed to apply break image style: %s", error->message);
      g_clear_error (&error);
    }
  g_free (css);
}

/* Paint the committed image on every screen's base layer. */
static void
time_out_lock_screen_update_base_layers (TimeOutLockScreen *lock_screen,
                                         const gchar       *image_css)
{
  guint i;

  time_out_lock_screen_layer_set_css (lock_screen->image_base_layer, image_css);

  if (lock_screen->image_windows == NULL)
    return;
  for (i = 0; i < lock_screen->image_windows->len; i++)
    {
      GtkWidget *win = g_ptr_array_index (lock_screen->image_windows, i);
      GtkWidget *base = g_object_get_data (G_OBJECT (win), "cg-base-layer");
      time_out_lock_screen_layer_set_css (base, image_css);
    }
}

/* Give every fade layer the incoming picture once. Called when a cross-fade
 * starts; the animation below then only changes opacity, which is cheap. */
static void
time_out_lock_screen_fade_layer_set_image (GtkWidget   *layer,
                                           const gchar *image_css)
{
  if (layer == NULL)
    return;
  time_out_lock_screen_layer_set_css (layer, image_css);
}

static void
time_out_lock_screen_fade_layer_set_opacity (GtkWidget *layer,
                                             gdouble    opacity)
{
  GtkCssProvider *provider;
  gchar          *css;

  if (layer == NULL)
    return;

  provider = time_out_lock_screen_layer_provider (layer, "cg-opacity-provider");
  css = g_strdup_printf ("box { opacity: %.3f; }", CLAMP (opacity, 0.0, 1.0));
  gtk_css_provider_load_from_data (provider, css, -1, NULL);
  g_free (css);
}

/* Set the fade layer picture on the main screen and every extra monitor. */
static void
time_out_lock_screen_update_fade_images (TimeOutLockScreen *lock_screen,
                                         const gchar       *image_css)
{
  guint i;

  time_out_lock_screen_fade_layer_set_image (lock_screen->image_fade_layer,
                                             image_css);
  if (lock_screen->image_windows == NULL)
    return;
  for (i = 0; i < lock_screen->image_windows->len; i++)
    {
      GtkWidget *win = g_ptr_array_index (lock_screen->image_windows, i);
      GtkWidget *fade = g_object_get_data (G_OBJECT (win), "cg-fade-layer");
      time_out_lock_screen_fade_layer_set_image (fade, image_css);
    }
}

/* Set the fade opacity on the main screen and every extra monitor. */
static void
time_out_lock_screen_update_fade_opacity (TimeOutLockScreen *lock_screen,
                                          gdouble            opacity)
{
  guint i;

  time_out_lock_screen_fade_layer_set_opacity (lock_screen->image_fade_layer,
                                               opacity);
  if (lock_screen->image_windows == NULL)
    return;
  for (i = 0; i < lock_screen->image_windows->len; i++)
    {
      GtkWidget *win = g_ptr_array_index (lock_screen->image_windows, i);
      GtkWidget *fade = g_object_get_data (G_OBJECT (win), "cg-fade-layer");
      time_out_lock_screen_fade_layer_set_opacity (fade, opacity);
    }
}

/* Stop a running cross-fade and drop its pending picture. The base layers
 * keep whatever was already committed. */
static void
time_out_lock_screen_fade_cancel (TimeOutLockScreen *lock_screen)
{
  if (lock_screen->image_fade_source != 0)
    {
      g_source_remove (lock_screen->image_fade_source);
      lock_screen->image_fade_source = 0;
    }
  lock_screen->image_fade_start_time = 0;
  lock_screen->image_fade_duration_ms = 0;
  lock_screen->image_fade_opacity = 0.0;

  g_clear_pointer (&lock_screen->image_fade_target_css, g_free);

  time_out_lock_screen_update_fade_images (lock_screen, NULL);
  time_out_lock_screen_update_fade_opacity (lock_screen, 0.0);
}

/* Finish the cross-fade: the incoming picture becomes the committed one and
 * the fade layer goes back to transparent. */
static void
time_out_lock_screen_fade_commit (TimeOutLockScreen *lock_screen)
{
  if (lock_screen->image_fade_source != 0)
    {
      g_source_remove (lock_screen->image_fade_source);
      lock_screen->image_fade_source = 0;
    }

  if (lock_screen->image_fade_target_css != NULL)
    {
      g_free (lock_screen->image_css);
      lock_screen->image_css = lock_screen->image_fade_target_css;
      lock_screen->image_fade_target_css = NULL;
    }

  lock_screen->image_fade_start_time = 0;
  lock_screen->image_fade_duration_ms = 0;
  lock_screen->image_fade_opacity = 0.0;

  time_out_lock_screen_update_base_layers (lock_screen, lock_screen->image_css);
  time_out_lock_screen_update_fade_images (lock_screen, NULL);
  time_out_lock_screen_update_fade_opacity (lock_screen, 0.0);
}

static gboolean
time_out_lock_screen_fade_step (gpointer user_data)
{
  TimeOutLockScreen *lock_screen = TIME_OUT_LOCK_SCREEN (user_data);
  gint64             elapsed_ms;
  gdouble            opacity;

  if (lock_screen->image_fade_source == 0)
    return G_SOURCE_REMOVE;

  /* Measure real elapsed time rather than counting ticks: the loop can be
   * delayed by other work and the fade should still take the configured
   * duration. */
  elapsed_ms = (g_get_monotonic_time () - lock_screen->image_fade_start_time) / 1000;
  opacity = (gdouble) elapsed_ms /
            (gdouble) MAX (lock_screen->image_fade_duration_ms, 1);

  if (opacity >= 1.0)
    {
      lock_screen->image_fade_source = 0; /* the source returns REMOVE */
      time_out_lock_screen_fade_commit (lock_screen);
      return G_SOURCE_REMOVE;
    }

  lock_screen->image_fade_opacity = opacity;
  time_out_lock_screen_update_fade_opacity (lock_screen, opacity);
  return G_SOURCE_CONTINUE;
}

/* Start cross-fading from the committed picture to `image_css` over
 * `duration_ms`. A fade already in progress is committed first, so a
 * duration longer than the rotation interval can never stack fades. */
static void
time_out_lock_screen_fade_start (TimeOutLockScreen *lock_screen,
                                 const gchar       *image_css,
                                 gint               duration_ms)
{
  if (lock_screen->image_fade_source != 0)
    time_out_lock_screen_fade_commit (lock_screen);

  if (duration_ms <= 0 || lock_screen->image_css == NULL)
    {
      /* Nothing to fade from (first picture) or fading disabled: swap at once */
      g_free (lock_screen->image_css);
      lock_screen->image_css = g_strdup (image_css);
      time_out_lock_screen_update_base_layers (lock_screen,
                                               lock_screen->image_css);
      time_out_lock_screen_update_fade_images (lock_screen, NULL);
      time_out_lock_screen_update_fade_opacity (lock_screen, 0.0);
      return;
    }

  lock_screen->image_fade_target_css = g_strdup (image_css);
  lock_screen->image_fade_start_time = g_get_monotonic_time ();
  lock_screen->image_fade_duration_ms = duration_ms;
  lock_screen->image_fade_opacity = 0.0;

  /* Prime the fade layer with the incoming picture at opacity 0 so the first
   * animation step only has to raise the opacity. */
  time_out_lock_screen_update_fade_images (lock_screen,
                                           lock_screen->image_fade_target_css);
  time_out_lock_screen_update_fade_opacity (lock_screen, 0.0);

  lock_screen->image_fade_source =
      g_timeout_add (30, time_out_lock_screen_fade_step, lock_screen);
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
                                           const gchar       *path,
                                           gint               fade_ms)
{
  GError     *error = NULL;
  GdkPixbuf  *pixbuf;
  gchar      *uri;
  gchar      *css;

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

  /* Store just the CSS declarations; the layer helpers wrap them in the
   * "box { ... }" selector. Every monitor gets its own window so each screen
   * shows a complete copy of the image. */
  css = g_strdup_printf (
      "background-image: url(\"%s\"); "
      "background-size: cover; background-position: center;",
      uri);
  g_free (uri);

  if (fade_ms > 0 && lock_screen->image_css != NULL)
    {
      /* Cross-fade from whatever is currently on screen to the new picture */
      time_out_lock_screen_fade_start (lock_screen, css, fade_ms);
    }
  else
    {
      /* First picture of a break, or fading disabled: commit immediately */
      time_out_lock_screen_fade_cancel (lock_screen);
      g_free (lock_screen->image_css);
      lock_screen->image_css = g_strdup (css);
      time_out_lock_screen_update_base_layers (lock_screen,
                                               lock_screen->image_css);
    }
  g_free (css);

  /* Hide the default icon so the user's image shows through */
  gtk_widget_hide (lock_screen->image);
  lock_screen->image_fullscreen = TRUE;

  /* Make the countdown/buttons panel readable over any (even dark) image */
  time_out_lock_screen_set_image_content_style (lock_screen, TRUE);
}


void
time_out_lock_screen_clear_background (TimeOutLockScreen *lock_screen)
{
  g_return_if_fail (TIME_OUT_IS_LOCK_SCREEN (lock_screen));

  /* Drop any in-flight cross-fade and its incoming picture */
  time_out_lock_screen_fade_cancel (lock_screen);

  /* Clear the base layers, then destroy the extra per-monitor image windows */
  time_out_lock_screen_update_base_layers (lock_screen, NULL);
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
