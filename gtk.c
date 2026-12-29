#include "services.h"
#include "platform/x11/appearance.h"
#include "ui/css/css.h"
#include <cairo.h>
#include <gdk/gdkx.h>
#include <gtk/gtk.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Embedded UI hosts such as LÖVE paint their own controls. They still read
   GTK settings, but only the X11 view renderer owns these paint hooks. */
__attribute__((weak)) void x11_appearance_host(X11AppearanceDraw draw, void *state);
__attribute__((weak)) void x11_appearance_changed(void);
/* The window enlarges its whole layout by this, the desktop's text scale included. */
__attribute__((weak)) double platform_display_scale(void);

/* The styles of one look: the desktop's own or the opposite of it, light or dark. */
typedef struct {
  GtkWidget *window, *button, *entry, *toggle;
  GtkStyleContext *check, *radio, *knob;
  /* The slider's and the progress bar's track, what fills it, and the slider's knob. */
  GtkStyleContext *range[3], *progress[2];
} Look;

typedef struct {
  Look own, opposite; /* the second one only once a page asks for it */
  GSettings *interface;
  GtkSettings *settings;
  gboolean override, saved_dark;
  unsigned revision;
  /* Delivers the desktop's settings. Its descriptor wakes the window. */
  GMainContext *context;
  gboolean woken;
} Appearance;

static Look *look_for(Appearance *a, unsigned state);
static void dispose_widgets(Look *a);

/* The rules of a look other than the desktop's come before all of the desktop's. */
static void restyle(GtkStyleContext *context, GtkCssProvider *theme) {
  if (theme) {
    gtk_style_context_add_provider(context, GTK_STYLE_PROVIDER(theme),
                                   GTK_STYLE_PROVIDER_PRIORITY_USER + 1);
  }
}

/* The style of the element NAME inside the one that PARENT styles. */
static GtkStyleContext *part(GtkStyleContext *parent, const char *name,
                             GtkCssProvider *theme) {
  GtkWidgetPath *path = gtk_widget_path_copy(gtk_style_context_get_path(parent));
  int index = gtk_widget_path_append_type(path, G_TYPE_NONE);
  gtk_widget_path_iter_set_object_name(path, index, name);
  GtkStyleContext *context = gtk_style_context_new();
  gtk_style_context_set_screen(context, gtk_style_context_get_screen(parent));
  gtk_style_context_set_parent(context, parent);
  gtk_style_context_set_path(context, path);
  gtk_widget_path_unref(path);
  restyle(context, theme);
  return context;
}

static GtkStateFlags control_flags(unsigned state) {
  GtkStateFlags flags = GTK_STATE_FLAG_DIR_LTR;
  if (state & CSS_DISABLED) {
    flags |= GTK_STATE_FLAG_INSENSITIVE;
  } else {
    if (state & CSS_HOVER) {
      flags |= GTK_STATE_FLAG_PRELIGHT;
    }
    if (state & CSS_ACTIVE) {
      flags |= GTK_STATE_FLAG_ACTIVE;
    }
  }
  if (state & CSS_FOCUS) {
    flags |= GTK_STATE_FLAG_FOCUSED;
  }
  if (state & CSS_CHECKED) {
    flags |= GTK_STATE_FLAG_CHECKED;
  }
  if (state & CSS_INDETERMINATE) {
    flags |= GTK_STATE_FLAG_INCONSISTENT;
  }
  return flags;
}

static void paint_indicator(GtkStyleContext *context, cairo_t *cr, int kind, int width,
                            int height) {
  /* GTK renders the indicator mark separately from its CSS node's box. */
  gtk_render_background(context, cr, 0, 0, width, height);
  gtk_render_frame(context, cr, 0, 0, width, height);
  if (kind == AppNativeCheck) {
    gtk_render_check(context, cr, 0, 0, width, height);
  } else {
    gtk_render_option(context, cr, 0, 0, width, height);
  }
}

/* A part and all around it are in the state FLAGS. Parts are only drawn from here, so
 * nothing is saved: a saved style no longer counts as the child of what is around it.
 */
static void part_state(GtkStyleContext *context, GtkStateFlags flags) {
  GtkWidgetPath *path = gtk_widget_path_copy(gtk_style_context_get_path(context));
  for (int i = 0; i < gtk_widget_path_length(path); i++) {
    gtk_widget_path_iter_set_state(path, i, flags);
  }
  gtk_style_context_set_path(context, path);
  gtk_widget_path_unref(path);
  gtk_style_context_set_state(context, flags);
}

static GtkBorder edges(GtkStyleContext *context, GtkStateFlags flags) {
  GtkBorder border, padding;
  gtk_style_context_get_border(context, flags, &border);
  gtk_style_context_get_padding(context, flags, &padding);
  return (GtkBorder){border.left + padding.left, border.right + padding.right,
                     border.top + padding.top, border.bottom + padding.bottom};
}

static void paint_box(GtkStyleContext *context, cairo_t *cr, double x, double y,
                      double w, double h) {
  if (w > 0 && h > 0) {
    gtk_render_background(context, cr, x, y, w, h);
    gtk_render_frame(context, cr, x, y, w, h);
  }
}

/* The size of a slider's knob, or the thickness of a track or of what fills it. */
static int thickness(GtkStyleContext *context, GtkStateFlags flags) {
  int least = 0;
  gtk_style_context_get(context, flags, "min-height", &least, NULL);
  GtkBorder edge = edges(context, flags);
  return least + edge.top + edge.bottom;
}

/* The track of a slider or a progress bar in the middle of its box or, with FILL, what
 * fills it. Both are as thick as the theme makes them. A slider's track holds the KNOB,
 * whose negative margin leaves little of its size. */
static void paint_track(GtkStyleContext *track, GtkStyleContext *inner,
                        GtkStyleContext *knob, int fill, GtkStateFlags flags,
                        cairo_t *cr, int width, int height) {
  GtkBorder edge, margin;
  part_state(track, flags);
  edge = edges(track, flags);
  int h = thickness(track, flags);
  if (knob) {
    part_state(knob, flags);
    gtk_style_context_get_margin(knob, flags, &margin);
    h = MAX(h, thickness(knob, flags) + margin.top + margin.bottom + edge.top +
                   edge.bottom);
  }
  if (fill) {
    part_state(inner, flags);
    gtk_style_context_get_margin(inner, flags, &margin);
    int left = edge.left + margin.left;
    h = MIN(MAX(thickness(inner, flags),
                h - edge.top - edge.bottom - margin.top - margin.bottom),
            height);
    paint_box(inner, cr, left, (height - h) / 2, width - left, h);
  } else {
    h = MIN(h, height);
    paint_box(track, cr, 0, (height - h) / 2, width, h);
  }
}

/* The knob of a slider, in the middle of a box with room for its shadow. */
static void paint_range_knob(GtkStyleContext *context, GtkStateFlags flags, cairo_t *cr,
                             int width, int height) {
  part_state(context, flags);
  int size = MIN(thickness(context, flags), MIN(width, height));
  paint_box(context, cr, (width - size) / 2, (height - size) / 2, size, size);
}

/* As GtkSwitch does it: the knob takes half of the space inside, less its margin. */
static void paint_switch_knob(const Look *a, GtkStateFlags flags, cairo_t *cr,
                              int width, int height) {
  GtkBorder edge = edges(gtk_widget_get_style_context(a->toggle), flags), margin;
  int inside = width - edge.left - edge.right, half = inside / 2;
  int left = edge.left + (flags & GTK_STATE_FLAG_CHECKED ? inside - half : 0);
  part_state(a->knob, flags);
  gtk_style_context_get_margin(a->knob, flags, &margin);
  paint_box(a->knob, cr, left + margin.left, edge.top + margin.top,
            half - margin.left - margin.right,
            height - edge.top - edge.bottom - margin.top - margin.bottom);
}

static int draw_control(void *state, cairo_t *cr, int width, int height,
                        AppAppearance control, unsigned long *foreground_color) {
  if (!((Appearance *)state)->own.window || width <= 0 || height <= 0) {
    return 0;
  }
  Look *a = look_for(state, control.state);
  AppClip box = {0, 0, width, height};
  GtkStateFlags flags = control_flags(control.state);
  if (control.kind >= AppNativeRangeTrack) {
    if (control.kind == AppNativeRangeKnob) {
      paint_range_knob(a->range[2], flags, cr, width, height);
    } else {
      GtkStyleContext **parts =
          control.kind < AppNativeProgressTrack ? a->range : a->progress;
      int fill =
          control.kind == AppNativeRangeFill || control.kind == AppNativeProgressFill;
      paint_track(parts[0], parts[1], parts == a->range ? a->range[2] : NULL, fill,
                  flags, cr, width, height);
    }
    return cairo_status(cr) == CAIRO_STATUS_SUCCESS;
  }
  GtkStyleContext *context =
      gtk_widget_get_style_context(control.kind == AppNativeEntry    ? a->entry
                                   : control.kind == AppNativeSwitch ? a->toggle
                                                                     : a->button);
  if (control.kind == AppNativeCheck) {
    context = a->check;
  } else if (control.kind == AppNativeRadio) {
    context = a->radio;
  }
  /* GTK's own pictures, such as the tick, come in several sizes. */
  double across = 1, down = 0;
  cairo_user_to_device_distance(cr, &across, &down);
  gtk_style_context_set_scale(context, MAX(1, (int)lround(across)));
  gtk_style_context_save(context);
  gtk_style_context_set_state(context, flags);
  if (control.kind == AppNativePrimaryButton) {
    gtk_style_context_add_class(context, GTK_STYLE_CLASS_SUGGESTED_ACTION);
  } else if (control.kind == AppNativeFlatButton) {
    gtk_style_context_add_class(context, GTK_STYLE_CLASS_FLAT);
  } else if (control.kind == AppNativeDangerButton) {
    gtk_style_context_add_class(context, GTK_STYLE_CLASS_DESTRUCTIVE_ACTION);
  }
  if (control.kind == AppNativeCheck || control.kind == AppNativeRadio) {
    paint_indicator(context, cr, control.kind, box.w, box.h);
  } else {
    gtk_render_background(context, cr, 0, 0, box.w, box.h);
    gtk_render_frame(context, cr, 0, 0, box.w, box.h);
    if (control.kind == AppNativeSelect) {
      gtk_render_arrow(context, cr, G_PI, box.w - 20, (box.h - 10) / 2.0, 10);
    } else if (control.kind == AppNativeSwitch) {
      paint_switch_knob(a, flags, cr, box.w, box.h);
    }
  }
  if (control.state & CSS_FOCUS_VISIBLE) {
    gtk_render_focus(context, cr, 0, 0, box.w, box.h);
  }
  if (foreground_color) {
    GdkRGBA rgba;
    gtk_style_context_get_color(context, flags, &rgba);
    unsigned long red = (unsigned long)lround(255 * rgba.red);
    unsigned long green = (unsigned long)lround(255 * rgba.green);
    unsigned long blue = (unsigned long)lround(255 * rgba.blue);
    *foreground_color = (red << 16) | (green << 8) | blue;
  }
  gtk_style_context_restore(context);
  return cairo_status(cr) == CAIRO_STATUS_SUCCESS;
}

static int text_height(PangoContext *context) {
  PangoFontMetrics *metrics =
      pango_context_get_metrics(context, pango_context_get_font_description(context),
                                pango_context_get_language(context));
  int height = PANGO_PIXELS(pango_font_metrics_get_ascent(metrics) +
                            pango_font_metrics_get_descent(metrics));
  pango_font_metrics_unref(metrics);
  return height;
}

/* How much taller the desktop's text scale makes a control than text of PIXELS does. */
static int text_excess(GtkWidget *control, double pixels) {
  int least = 0;
  gtk_style_context_get(gtk_widget_get_style_context(control), GTK_STATE_FLAG_NORMAL,
                        "min-height", &least, NULL);
  int height = text_height(gtk_widget_get_pango_context(control));
  PangoContext *context = gtk_widget_create_pango_context(control);
  PangoFontDescription *font =
      pango_font_description_copy(pango_context_get_font_description(context));
  pango_font_description_set_absolute_size(font, pixels * PANGO_SCALE);
  pango_context_set_font_description(context, font);
  int unscaled = text_height(context);
  pango_font_description_free(font);
  g_object_unref(context);
  return MAX(height, least) - MAX(unscaled, least);
}

/* LABEL is the text in WIDGET that some themes give a padding too, or NULL. */
static void metrics(GString *out, const char *name, GtkWidget *widget, GtkWidget *label,
                    int excess) {
  GtkStyleContext *context = gtk_widget_get_style_context(widget);
  GtkBorder padding, border;
  int height = 0;
  gtk_widget_get_preferred_height(widget, &height, NULL);
  gtk_style_context_get_padding(context, GTK_STATE_FLAG_NORMAL, &padding);
  gtk_style_context_get_border(context, GTK_STATE_FLAG_NORMAL, &border);
  if (label) {
    GtkBorder inner = edges(gtk_widget_get_style_context(label), GTK_STATE_FLAG_NORMAL);
    padding.left += inner.left;
    padding.right += inner.right;
    padding.top += inner.top;
    padding.bottom += inner.bottom;
  }
  g_string_append_printf(out, "\"%sHeight\":%d,\"%sPaddingX\":%d,\"%sPaddingY\":%d",
                         name, CLAMP(height - excess, 1, 255), name,
                         MAX(padding.left + border.left, padding.right + border.right),
                         name,
                         MAX(padding.top + border.top, padding.bottom + border.bottom));
}

static void quote(GString *out, const char *text) {
  g_string_append_c(out, '"');
  for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
    if (*p == '"' || *p == '\\') {
      g_string_append_c(out, '\\');
      g_string_append_c(out, *p);
    } else if (*p < 32) {
      g_string_append_printf(out, "\\u%04x", *p);
    } else {
      g_string_append_c(out, *p);
    }
  }
  g_string_append_c(out, '"');
}

static GdkRGBA sample_color(GtkWidget *widget, GtkStateFlags flags, GdkRGBA base,
                            gboolean frame) {
  GtkStyleContext *context = gtk_widget_get_style_context(widget);
  gtk_style_context_save(context);
  gtk_style_context_set_state(context, flags);
  cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 32, 32);
  cairo_t *cr = cairo_create(surface);
  gdk_cairo_set_source_rgba(cr, &base);
  cairo_paint(cr);
  if (frame) {
    gtk_render_frame(context, cr, 0, 0, 32, 32);
  } else {
    gtk_render_background(context, cr, 0, 0, 32, 32);
  }
  cairo_surface_flush(surface);
  size_t offset = frame ? 0 : 16 * cairo_image_surface_get_stride(surface) / 4;
  uint32_t pixel = ((uint32_t *)cairo_image_surface_get_data(surface))[offset + 16];
  GdkRGBA result = {((pixel >> 16) & 255) / 255.0, ((pixel >> 8) & 255) / 255.0,
                    (pixel & 255) / 255.0, 1};
  cairo_destroy(cr);
  cairo_surface_destroy(surface);
  gtk_style_context_restore(context);
  return result;
}

static GdkRGBA named(GtkWidget *widget, const char *name, GdkRGBA computed) {
  GdkRGBA value;
  if (gtk_style_context_lookup_color(gtk_widget_get_style_context(widget), name,
                                     &value)) {
    return value;
  }
  return computed;
}

static GdkRGBA foreground(GtkWidget *widget, GtkStateFlags flags) {
  GdkRGBA value;
  gtk_style_context_get_color(gtk_widget_get_style_context(widget), flags, &value);
  return value;
}

static void color(GString *out, const char *name, GdkRGBA value, GdkRGBA base,
                  int comma) {
  double a = CLAMP(value.alpha, 0, 1);
  int r = (int)round(255 * CLAMP(value.red * a + base.red * (1 - a), 0, 1));
  int g = (int)round(255 * CLAMP(value.green * a + base.green * (1 - a), 0, 1));
  int b = (int)round(255 * CLAMP(value.blue * a + base.blue * (1 - a), 0, 1));
  g_string_append_printf(out, "%s\"%s\":\"#%02x%02x%02x\"", comma ? "," : "", name, r,
                         g, b);
}

static void settings_changed(GtkSettings *settings, GParamSpec *property,
                             gpointer data) {
  (void)settings;
  (void)property;
  dispose_widgets(&((Appearance *)data)->opposite);
  if (x11_appearance_changed) {
    x11_appearance_changed();
  }
}

/* Every GTK setting counts: theme, fonts, text scale, animations and contrast. */
static void appearance_changed(GObject *settings, GParamSpec *property, gpointer data) {
  (void)settings;
  (void)property;
  ((Appearance *)data)->revision++;
}

static void scheme_changed(GSettings *settings, const char *key, gpointer data) {
  (void)settings;
  (void)key;
  ((Appearance *)data)->revision++;
}

static void deliver(GMainContext *context) {
  for (int i = 0; i < 32 && g_main_context_pending(context); i++) {
    g_main_context_iteration(context, FALSE);
  }
}

/* GLib reports a change only while its main contexts run. */
static void deliver_changes(Appearance *a) {
  deliver(NULL);
  if (a->context) {
    deliver(a->context);
  }
}

/* The X connection brings GTK's settings and the context the desktop's. */
static gboolean wake_on_changes(ZxRuntime *r, Appearance *a) {
  if (a->woken || !a->own.window || !r->wake) {
    return a->woken;
  }
  GdkDisplay *display = gtk_widget_get_display(a->own.window);
  if (!GDK_IS_X11_DISPLAY(display) ||
      r->wake(r, ConnectionNumber(GDK_DISPLAY_XDISPLAY(display)), 1)) {
    return FALSE;
  }
  a->woken = TRUE;
  GPollFD polled[4];
  int priority, timeout, count = 0;
  if (a->context && g_main_context_acquire(a->context)) {
    g_main_context_prepare(a->context, &priority);
    count = g_main_context_query(a->context, priority, &timeout, polled, 4);
    g_main_context_release(a->context);
  }
  for (int i = 0; i < MIN(count, 4); i++) {
    a->woken = r->wake(r, polled[i].fd, 1) == 0 && a->woken;
  }
  return a->woken;
}

static ZxValue read_wakes(ZxRuntime *r, Appearance *a) {
  return zx_utf8(r, wake_on_changes(r, a) ? "1" : "0");
}

static ZxValue read_revision(ZxRuntime *r, Appearance *a) {
  deliver_changes(a);
  char text[16];
  snprintf(text, sizeof text, "%u", a->revision);
  return zx_utf8(r, text);
}

static void restyle_widget(GtkWidget *widget, gpointer theme) {
  restyle(gtk_widget_get_style_context(widget), theme);
  if (GTK_IS_CONTAINER(widget)) {
    gtk_container_forall(GTK_CONTAINER(widget), restyle_widget, theme);
  }
}

/* The widgets whose styles are read. Their window is never shown. */
static void create_widgets(Look *a, GtkCssProvider *theme) {
  a->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  /* Themes give a button with a text more room at its sides. */
  a->button = gtk_button_new_with_label("M");
  a->entry = gtk_entry_new();
  a->toggle = gtk_switch_new();
  GtkWidget *scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 1, 0.1);
  GtkWidget *bar = gtk_progress_bar_new();
  GtkWidget *check = gtk_check_button_new();
  GtkWidget *radio = gtk_radio_button_new(NULL);
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_container_add(GTK_CONTAINER(a->window), box);
  gtk_container_add(GTK_CONTAINER(box), a->button);
  gtk_container_add(GTK_CONTAINER(box), a->entry);
  gtk_container_add(GTK_CONTAINER(box), check);
  gtk_container_add(GTK_CONTAINER(box), radio);
  gtk_container_add(GTK_CONTAINER(box), a->toggle);
  gtk_container_add(GTK_CONTAINER(box), scale);
  gtk_container_add(GTK_CONTAINER(box), bar);
  gtk_widget_show_all(box);
  restyle_widget(a->window, theme);
  a->check = part(gtk_widget_get_style_context(check), "check", theme);
  a->radio = part(gtk_widget_get_style_context(radio), "radio", theme);
  a->knob = part(gtk_widget_get_style_context(a->toggle), "slider", theme);
  GtkStyleContext *contents =
      part(gtk_widget_get_style_context(scale), "contents", theme);
  a->range[0] = part(contents, "trough", theme);
  a->range[1] = part(a->range[0], "highlight", theme);
  a->range[2] = part(a->range[0], "slider", theme);
  g_object_unref(contents);
  a->progress[0] = part(gtk_widget_get_style_context(bar), "trough", theme);
  a->progress[1] = part(a->progress[0], "progress", theme);
}

static GdkRGBA window_color(GtkWidget *window) {
  return named(window, "theme_bg_color",
               sample_color(window, GTK_STATE_FLAG_NORMAL, (GdkRGBA){0}, FALSE));
}

static GdkRGBA text_color(GtkWidget *window) {
  return named(window, "theme_fg_color", foreground(window, GTK_STATE_FLAG_NORMAL));
}

static gboolean is_dark(GtkWidget *window) {
  GdkRGBA back = window_color(window), text = text_color(window);
  return back.red * .2126 + back.green * .7152 + back.blue * .0722 <
         text.red * .2126 + text.green * .7152 + text.blue * .0722;
}

/* THEME, or NULL if it isn't DARK, or isn't light. GTK answers with another theme where
 * it doesn't find the one that it's asked for. */
static GtkCssProvider *fitting(GtkCssProvider *theme, gboolean dark) {
  GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  restyle(gtk_widget_get_style_context(window), theme);
  gboolean fits = is_dark(window) == dark;
  gtk_widget_destroy(window);
  return fits ? theme : NULL;
}

/* The light or dark look of the desktop's theme. A theme has the dark one in itself or
 * in a second theme with a longer name. Adwaita, which is part of GTK, has both. */
static GtkCssProvider *variant(GtkSettings *settings, gboolean dark) {
  static const char *const endings[] = {"-dark", "-Dark", "Inverse"};
  const char *forced = g_getenv("GTK_THEME");
  char *name = NULL;
  if (forced && *forced) {
    name = g_strndup(forced, strcspn(forced, ":"));
  } else {
    g_object_get(settings, "gtk-theme-name", &name, NULL);
  }
  const char *kind = dark ? "dark" : NULL;
  GtkCssProvider *theme =
      name ? fitting(gtk_css_provider_get_named(name, kind), dark) : NULL;
  for (size_t i = 0; name && !theme && i < G_N_ELEMENTS(endings); i++) {
    char *other = dark ? g_strconcat(name, endings[i], NULL)
                  : g_str_has_suffix(name, endings[i])
                      ? g_strndup(name, strlen(name) - strlen(endings[i]))
                      : NULL;
    if (other) {
      theme = fitting(gtk_css_provider_get_named(other, NULL), dark);
    }
    g_free(other);
  }
  g_free(name);
  return theme ? theme : gtk_css_provider_get_named("Adwaita", kind);
}

/* A page may be dark on a light desktop, or light on a dark one. */
static Look *look_for(Appearance *a, unsigned state) {
  const gboolean dark = (state & APP_SCHEME_DARK) != 0;
  if (!(state & (APP_SCHEME_DARK | APP_SCHEME_LIGHT)) ||
      is_dark(a->own.window) == dark) {
    return &a->own;
  }
  if (!a->opposite.window) {
    create_widgets(&a->opposite, variant(gtk_settings_get_default(), dark));
  }
  return &a->opposite;
}

static ZxValue read_theme(ZxRuntime *r, Appearance *a) {
  Look *own = &a->own;
  if (!own->window) {
    gtk_disable_setlocale();
    if (!gtk_init_check(NULL, NULL)) {
      return zx_utf8(r, "{\"state\":\"error\",\"error\":\"unavailable\"}");
    }
    a->settings = gtk_settings_get_default();
    g_signal_connect(a->settings, "notify::gtk-theme-name",
                     G_CALLBACK(settings_changed), a);
    g_signal_connect(a->settings, "notify::gtk-application-prefer-dark-theme",
                     G_CALLBACK(settings_changed), a);
    g_signal_connect(a->settings, "notify", G_CALLBACK(appearance_changed), a);
    create_widgets(own, NULL);
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    GSettingsSchema *schema = source ? g_settings_schema_source_lookup(
                                           source, "org.gnome.desktop.interface", TRUE)
                                     : NULL;
    if (schema) {
      if (g_settings_schema_has_key(schema, "color-scheme")) {
        a->context =
            g_main_context_new_with_flags(G_MAIN_CONTEXT_FLAGS_OWNERLESS_POLLING);
        g_main_context_push_thread_default(a->context);
        a->interface = g_settings_new_full(schema, NULL, NULL);
        g_main_context_pop_thread_default(a->context);
        g_signal_connect(a->interface, "changed::color-scheme",
                         G_CALLBACK(scheme_changed), a);
      }
      g_settings_schema_unref(schema);
    }
  }
  deliver_changes(a);
  GtkSettings *settings = a->settings;
  // GTK_THEME is the user's explicit toolkit override. Otherwise honor GNOME's
  // appearance preference, including on desktops that also publish XSettings.
  if (a->interface && !g_getenv("GTK_THEME")) {
    char *scheme = g_settings_get_string(a->interface, "color-scheme");
    gboolean prefer = FALSE;
    g_object_get(settings, "gtk-application-prefer-dark-theme", &prefer, NULL);
    gboolean explicit_scheme =
        !strcmp(scheme, "prefer-dark") || !strcmp(scheme, "prefer-light");
    if (explicit_scheme) {
      if (!a->override) {
        a->saved_dark = prefer;
        a->override = TRUE;
      }
      gboolean wanted = !strcmp(scheme, "prefer-dark");
      if (prefer != wanted) {
        g_object_set(settings, "gtk-application-prefer-dark-theme", wanted, NULL);
      }
    } else if (a->override) {
      g_object_set(settings, "gtk-application-prefer-dark-theme", a->saved_dark, NULL);
      a->override = FALSE;
    }
    g_free(scheme);
  }
  char *name = NULL, *font = NULL;
  gboolean animations = TRUE;
  g_object_get(settings, "gtk-theme-name", &name, "gtk-font-name", &font,
               "gtk-enable-animations", &animations, NULL);
  if (!name || !font) {
    g_free(name);
    g_free(font);
    return zx_utf8(r, "{\"state\":\"error\",\"error\":\"unavailable\"}");
  }
  GdkRGBA window = window_color(own->window), text = text_color(own->window);
  GdkRGBA surface = sample_color(own->button, GTK_STATE_FLAG_NORMAL, window, FALSE);
  GdkRGBA field = named(own->entry, "theme_base_color",
                        sample_color(own->entry, GTK_STATE_FLAG_NORMAL, window, FALSE));
  GdkRGBA selected =
      named(own->entry, "theme_selected_bg_color",
            sample_color(own->entry, GTK_STATE_FLAG_SELECTED, field, FALSE));
  GdkRGBA selected_text = named(own->entry, "theme_selected_fg_color",
                                foreground(own->entry, GTK_STATE_FLAG_SELECTED));
  // GTK draws link text in its own color; the selection fill is too dim for text.
  GdkRGBA link = foreground(own->window, GTK_STATE_FLAG_LINK);
  GdkRGBA border = named(own->entry, "borders",
                         sample_color(own->entry, GTK_STATE_FLAG_NORMAL, field, TRUE));
  PangoFontDescription *description = pango_font_description_from_string(font);
  double size = pango_font_description_get_size(description) / (double)PANGO_SCALE;
  /* An enlarged window needs the sizes that GTK has at 96 DPI. */
  gboolean enlarged = platform_display_scale && platform_display_scale() != 1;
  if (!pango_font_description_get_size_is_absolute(description)) {
    double dpi = gdk_screen_get_resolution(gtk_widget_get_screen(own->window));
    if (enlarged || dpi <= 0) {
      dpi = 96;
    }
    size *= dpi / 72;
  }
  const char *family = pango_font_description_get_family(description);
  if (!family || size < 1 || size > 255) {
    pango_font_description_free(description);
    g_free(name);
    g_free(font);
    return zx_utf8(r, "{\"state\":\"error\",\"error\":\"unavailable\"}");
  }
  gboolean dark = is_dark(own->window);
  char *lower = g_ascii_strdown(name, -1);
  gboolean contrast = strstr(lower, "highcontrast") || strstr(lower, "high-contrast");
  g_free(lower);
  GString *out =
      g_string_new("{\"state\":\"ready\",\"theme\":{\"source\":\"gtk\",\"name\":");
  quote(out, name);
  g_string_append_printf(
      out, ",\"mode\":\"%s\",\"highContrast\":%s,\"reducedMotion\":%s,\"fontFamily\":",
      dark ? "dark" : "light", contrast ? "true" : "false",
      animations ? "false" : "true");
  char number[G_ASCII_DTOSTR_BUF_SIZE];
  g_ascii_dtostr(number, sizeof number, size);
  quote(out, family);
  g_string_append_printf(out, ",\"fontSize\":%s,\"fontWeight\":%d,\"colors\":{", number,
                         pango_font_description_get_weight(description));
  color(out, "window", window, window, 0);
  color(out, "text", text, window, 1);
  color(out, "surface", surface, window, 1);
  color(out, "surfaceContainer", surface, window, 1);
  color(out, "surfaceRaised", window, window, 1);
  color(out, "surfaceText", foreground(own->button, GTK_STATE_FLAG_NORMAL), surface, 1);
  color(out, "field", field, window, 1);
  color(out, "fieldText",
        named(own->entry, "theme_text_color",
              foreground(own->entry, GTK_STATE_FLAG_NORMAL)),
        field, 1);
  color(out, "border", border, window, 1);
  color(out, "accent", selected, window, 1);
  color(out, "accentText", selected_text, selected, 1);
  color(out, "accentInk", link, window, 1);
  color(out, "selection", selected, window, 1);
  color(out, "selectionText", selected_text, selected, 1);
  color(out, "disabledText", foreground(own->button, GTK_STATE_FLAG_INSENSITIVE),
        window, 1);
  /* The gray that GtkEntry itself takes where a theme names none. */
  color(out, "placeholder",
        named(own->entry, "placeholder_text_color", (GdkRGBA){0.5, 0.5, 0.5, 1}), field,
        1);
  g_string_append(out, "},\"metrics\":{");
  metrics(out, "button", own->button, gtk_bin_get_child(GTK_BIN(own->button)),
          enlarged ? text_excess(own->button, size) : 0);
  g_string_append_c(out, ',');
  metrics(out, "field", own->entry, NULL, enlarged ? text_excess(own->entry, size) : 0);
  GtkRequisition toggle;
  gtk_widget_get_preferred_size(own->toggle, NULL, &toggle);
  g_string_append_printf(out, ",\"switchWidth\":%d,\"switchHeight\":%d",
                         CLAMP(toggle.width, 1, 255), CLAMP(toggle.height, 1, 255));
  g_string_append(out, "}}}");
  ZxValue value = zx_utf8(r, out->str);
  g_string_free(out, TRUE);
  pango_font_description_free(description);
  g_free(name);
  g_free(font);
  return value;
}

/* Xfce keeps this font in its own settings daemon, other desktops in GSettings. */
static char *monospace_name(void) {
  char *name = NULL;
  GDBusConnection *bus = g_getenv("DBUS_SESSION_BUS_ADDRESS")
                             ? g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL)
                             : NULL;
  if (bus) {
    GVariant *reply = g_dbus_connection_call_sync(
        bus, "org.xfce.Xfconf", "/org/xfce/Xfconf", "org.xfce.Xfconf", "GetProperty",
        g_variant_new("(ss)", "xsettings", "/Gtk/MonospaceFontName"),
        G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NO_AUTO_START, 500, NULL, NULL);
    if (reply) {
      GVariant *value = NULL;
      g_variant_get(reply, "(v)", &value);
      if (g_variant_is_of_type(value, G_VARIANT_TYPE_STRING)) {
        name = g_variant_dup_string(value, NULL);
      }
      g_variant_unref(value);
      g_variant_unref(reply);
    }
    g_object_unref(bus);
  }
  if (!name || !*name) {
    g_clear_pointer(&name, g_free);
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    GSettingsSchema *schema = source ? g_settings_schema_source_lookup(
                                           source, "org.gnome.desktop.interface", TRUE)
                                     : NULL;
    if (schema && g_settings_schema_has_key(schema, "monospace-font-name")) {
      GSettings *settings = g_settings_new_full(schema, NULL, NULL);
      name = g_settings_get_string(settings, "monospace-font-name");
      g_object_unref(settings);
    }
    g_clear_pointer(&schema, g_settings_schema_unref);
  }
  return name;
}

/* The size is in pixels at 96 DPI, for a window that enlarges its own layout. */
static ZxValue read_monospace(ZxRuntime *r) {
  char *name = monospace_name();
  PangoFontDescription *font =
      name && *name ? pango_font_description_from_string(name) : NULL;
  GString *out = g_string_new(NULL);
  const char *family = font ? pango_font_description_get_family(font) : NULL;
  if (family) {
    double size = pango_font_description_get_size(font) / (double)PANGO_SCALE;
    char number[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_dtostr(number, sizeof number,
                   pango_font_description_get_size_is_absolute(font) ? size
                                                                     : size * 96 / 72);
    g_string_append(out, "{\"family\":");
    quote(out, family);
    g_string_append_printf(out, ",\"size\":%s}", number);
  }
  ZxValue value = zx_utf8(r, out->str);
  g_string_free(out, TRUE);
  g_clear_pointer(&font, pango_font_description_free);
  g_free(name);
  return value;
}

static ZxValue call(ZxRuntime *r, void *state, ZxValue request) {
  char *text = zx_to_utf8(r, request);
  gboolean read = text && !strcmp(text, "{\"op\":\"read\"}");
  gboolean revision = text && !strcmp(text, "{\"op\":\"revision\"}");
  gboolean wakes = text && !strcmp(text, "{\"op\":\"wakes\"}");
  gboolean monospace = text && !strcmp(text, "{\"op\":\"monospace\"}");
  g_free(text);
  return read        ? read_theme(r, state)
         : monospace ? read_monospace(r)
         : revision  ? read_revision(r, state)
         : wakes     ? read_wakes(r, state)
                     : zx_utf8(r, "{\"state\":\"error\",\"error\":\"protocol\"}");
}

static void dispose_widgets(Look *a) {
  g_clear_object(&a->check);
  g_clear_object(&a->radio);
  g_clear_object(&a->knob);
  for (int i = 0; i < 3; i++) {
    g_clear_object(&a->range[i]);
  }
  g_clear_object(&a->progress[0]);
  g_clear_object(&a->progress[1]);
  if (a->window) {
    gtk_widget_destroy(a->window);
  }
  *a = (Look){0};
}

static void dispose(void *state) {
  Appearance *a = state;
  if (x11_appearance_host) {
    x11_appearance_host(NULL, NULL);
  }
  if (a->settings) {
    g_signal_handlers_disconnect_by_data(a->settings, a);
  }
  dispose_widgets(&a->own);
  dispose_widgets(&a->opposite);
  if (a->interface) {
    g_signal_handlers_disconnect_by_data(a->interface, a);
  }
  g_clear_object(&a->interface);
  g_clear_pointer(&a->context, g_main_context_unref);
  g_free(a);
}

void zx_theme_prepare(ZxRuntime *r, void *platform) {
  (void)platform;
  Appearance *a = g_new0(Appearance, 1);
  if (x11_appearance_host) {
    x11_appearance_host(draw_control, a);
  }
  zx_register_service(r, "theme", call, a, dispose);
}
