#include "services.h"
#include "platform/x11/appearance.h"
#include "ui/css/css.h"
#include <cairo-xlib.h>
#include <gtk/gtk.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

enum { RENDERINGS = 64, RENDERING_BYTES = 8 * 1024 * 1024 };

typedef struct {
  AppAppearance control;
  int width, height, x, y;
  unsigned long foreground;
  cairo_surface_t *image;
  size_t bytes;
  guint64 used;
} Rendering;

typedef struct {
  GtkWidget *window, *button, *entry;
  GtkStyleContext *check, *radio;
  GSettings *interface;
  GtkSettings *settings;
  gboolean override, saved_dark;
  Rendering renderings[RENDERINGS];
  int nrenderings;
  size_t rendering_bytes;
  guint64 clock;
} Appearance;

static GtkStyleContext *indicator(GtkWidget *widget, const char *name) {
  GtkStyleContext *parent = gtk_widget_get_style_context(widget);
  GtkWidgetPath *path = gtk_widget_path_copy(gtk_style_context_get_path(parent));
  int index = gtk_widget_path_append_type(path, G_TYPE_NONE);
  gtk_widget_path_iter_set_object_name(path, index, name);
  GtkStyleContext *context = gtk_style_context_new();
  gtk_style_context_set_screen(context, gtk_widget_get_screen(widget));
  gtk_style_context_set_parent(context, parent);
  gtk_style_context_set_path(context, path);
  gtk_widget_path_unref(path);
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

static void forget_renderings(Appearance *a) {
  for (int i = 0; i < a->nrenderings; i++) {
    if (a->renderings[i].image) {
      cairo_surface_destroy(a->renderings[i].image);
    }
  }
  a->nrenderings = 0;
  a->rendering_bytes = 0;
}

static void render_control(Appearance *a, cairo_t *cr, int width, int height,
                           AppAppearance control, unsigned long *foreground) {
  GtkStyleContext *context = gtk_widget_get_style_context(
      control.kind == AppNativeEntry ? a->entry : a->button);
  if (control.kind == AppNativeCheck) {
    context = a->check;
  } else if (control.kind == AppNativeRadio) {
    context = a->radio;
  }
  GtkStateFlags flags = control_flags(control.state);
  gtk_style_context_save(context);
  gtk_style_context_set_state(context, flags);
  if (control.kind == AppNativePrimaryButton) {
    gtk_style_context_add_class(context, GTK_STYLE_CLASS_SUGGESTED_ACTION);
  } else if (control.kind == AppNativeFlatButton) {
    gtk_style_context_add_class(context, GTK_STYLE_CLASS_FLAT);
  }
  if (control.kind == AppNativeCheck) {
    gtk_render_check(context, cr, 0, 0, width, height);
  } else if (control.kind == AppNativeRadio) {
    gtk_render_option(context, cr, 0, 0, width, height);
  } else {
    gtk_render_background(context, cr, 0, 0, width, height);
    gtk_render_frame(context, cr, 0, 0, width, height);
    if (control.kind == AppNativeSelect) {
      gtk_render_arrow(context, cr, G_PI, width - 20, (height - 10) / 2.0, 10);
    }
  }
  if (control.state & CSS_FOCUS_VISIBLE) {
    gtk_render_focus(context, cr, 0, 0, width, height);
  }
  GdkRGBA rgba;
  gtk_style_context_get_color(context, flags, &rgba);
  unsigned long red = (unsigned long)lround(255 * rgba.red);
  unsigned long green = (unsigned long)lround(255 * rgba.green);
  unsigned long blue = (unsigned long)lround(255 * rgba.blue);
  *foreground = (red << 16) | (green << 8) | blue;
  gtk_style_context_restore(context);
}

static Rendering *cached_rendering(Appearance *a, AppAppearance control, int width,
                                   int height) {
  for (int i = 0; i < a->nrenderings; i++) {
    Rendering *cached = &a->renderings[i];
    if (cached->control.kind == control.kind &&
        cached->control.state == control.state && cached->width == width &&
        cached->height == height) {
      cached->used = ++a->clock;
      return cached;
    }
  }
  return NULL;
}

static void evict_oldest(Appearance *a) {
  int oldest = 0;
  for (int i = 1; i < a->nrenderings; i++) {
    if (a->renderings[i].used < a->renderings[oldest].used) {
      oldest = i;
    }
  }
  if (a->renderings[oldest].image) {
    cairo_surface_destroy(a->renderings[oldest].image);
  }
  a->rendering_bytes -= a->renderings[oldest].bytes;
  a->renderings[oldest] = a->renderings[--a->nrenderings];
}

static Rendering *keep_rendering(Appearance *a, AppAppearance control, int width,
                                 int height) {
  unsigned long foreground;
  cairo_surface_t *recording =
      cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA, NULL);
  cairo_t *record = cairo_create(recording);
  render_control(a, record, width, height, control, &foreground);
  cairo_destroy(record);
  double x, y, w, h;
  cairo_recording_surface_ink_extents(recording, &x, &y, &w, &h);
  cairo_surface_destroy(recording);
  double left = floor(x), top = floor(y), right = ceil(x + w), bottom = ceil(y + h);
  double area = (right - left) * (bottom - top) * 4;
  if (!(area >= 0 && area <= RENDERING_BYTES)) {
    return NULL;
  }
  int image_width = (int)(right - left), image_height = (int)(bottom - top);
  size_t bytes = (size_t)area;
  cairo_surface_t *image = NULL;
  if (image_width > 0 && image_height > 0) {
    image = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, image_width, image_height);
    if (cairo_surface_status(image) != CAIRO_STATUS_SUCCESS) {
      cairo_surface_destroy(image);
      return NULL;
    }
    cairo_t *cr = cairo_create(image);
    cairo_translate(cr, -left, -top);
    render_control(a, cr, width, height, control, &foreground);
    cairo_destroy(cr);
    cairo_surface_flush(image);
  } else {
    bytes = 0;
  }
  while (a->nrenderings && (a->nrenderings == RENDERINGS ||
                            a->rendering_bytes + bytes > RENDERING_BYTES)) {
    evict_oldest(a);
  }
  Rendering *kept = &a->renderings[a->nrenderings++];
  *kept = (Rendering){.control = control,
                      .width = width,
                      .height = height,
                      .x = (int)left,
                      .y = (int)top,
                      .foreground = foreground,
                      .image = image,
                      .bytes = bytes,
                      .used = ++a->clock};
  a->rendering_bytes += bytes;
  return kept;
}

static void draw_control(void *state, Display *display, Drawable target, int width,
                         int height, AppClip box, AppClip clip, AppAppearance control,
                         unsigned long *foreground_color) {
  Appearance *a = state;
  if (!a->window || box.w <= 0 || box.h <= 0) {
    return;
  }
  unsigned long foreground = 0;
  Rendering *cached = cached_rendering(a, control, box.w, box.h);
  if (!cached) {
    cached = keep_rendering(a, control, box.w, box.h);
  }
  cairo_surface_t *surface = cairo_xlib_surface_create(
      display, target, DefaultVisual(display, DefaultScreen(display)), width, height);
  cairo_t *cr = cairo_create(surface);
  cairo_rectangle(cr, clip.x, clip.y, clip.w, clip.h);
  cairo_clip(cr);
  if (cached && cached->image) {
    cairo_set_source_surface(cr, cached->image, box.x + cached->x, box.y + cached->y);
    cairo_paint(cr);
  } else if (!cached) {
    cairo_translate(cr, box.x, box.y);
    render_control(a, cr, box.w, box.h, control, &foreground);
  }
  if (foreground_color) {
    *foreground_color = cached ? cached->foreground : foreground;
  }
  cairo_destroy(cr);
  cairo_surface_destroy(surface);
}

static void metrics(GString *out, const char *name, GtkWidget *widget) {
  GtkStyleContext *context = gtk_widget_get_style_context(widget);
  GtkBorder padding, border;
  int height = 0;
  gtk_widget_get_preferred_height(widget, &height, NULL);
  gtk_style_context_get_padding(context, GTK_STATE_FLAG_NORMAL, &padding);
  gtk_style_context_get_border(context, GTK_STATE_FLAG_NORMAL, &border);
  g_string_append_printf(out, "\"%sHeight\":%d,\"%sPaddingX\":%d,\"%sPaddingY\":%d",
                         name, CLAMP(height, 1, 255), name,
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
  forget_renderings(data);
  x11_appearance_changed();
}

static void style_changed(GtkStyleContext *context, gpointer data) {
  (void)context;
  forget_renderings(data);
}

static ZxValue read_theme(ZxRuntime *r, Appearance *a) {
  forget_renderings(a);
  if (!a->window) {
    gtk_disable_setlocale();
    if (!gtk_init_check(NULL, NULL)) {
      return zx_utf8(r, "{\"state\":\"error\",\"error\":\"unavailable\"}");
    }
    a->settings = gtk_settings_get_default();
    g_signal_connect(a->settings, "notify::gtk-theme-name",
                     G_CALLBACK(settings_changed), a);
    g_signal_connect(a->settings, "notify::gtk-application-prefer-dark-theme",
                     G_CALLBACK(settings_changed), a);
    a->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    a->button = gtk_button_new();
    a->entry = gtk_entry_new();
    GtkWidget *check = gtk_check_button_new();
    GtkWidget *radio = gtk_radio_button_new(NULL);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(a->window), box);
    gtk_container_add(GTK_CONTAINER(box), a->button);
    gtk_container_add(GTK_CONTAINER(box), a->entry);
    gtk_container_add(GTK_CONTAINER(box), check);
    gtk_container_add(GTK_CONTAINER(box), radio);
    gtk_widget_show_all(box);
    a->check = indicator(check, "check");
    a->radio = indicator(radio, "radio");
    GtkStyleContext *contexts[] = {gtk_widget_get_style_context(a->button),
                                   gtk_widget_get_style_context(a->entry), a->check,
                                   a->radio};
    for (size_t i = 0; i < G_N_ELEMENTS(contexts); i++) {
      g_signal_connect(contexts[i], "changed", G_CALLBACK(style_changed), a);
    }
    GSettingsSchemaSource *source = g_settings_schema_source_get_default();
    GSettingsSchema *schema = source ? g_settings_schema_source_lookup(
                                           source, "org.gnome.desktop.interface", TRUE)
                                     : NULL;
    if (schema) {
      if (g_settings_schema_has_key(schema, "color-scheme")) {
        a->interface = g_settings_new_full(schema, NULL, NULL);
      }
      g_settings_schema_unref(schema);
    }
  }
  for (int i = 0; i < 32 && g_main_context_pending(NULL); i++) {
    g_main_context_iteration(NULL, FALSE);
  }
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
  GdkRGBA clear = {0, 0, 0, 0};
  GdkRGBA window = named(a->window, "theme_bg_color",
                         sample_color(a->window, GTK_STATE_FLAG_NORMAL, clear, FALSE));
  GdkRGBA text =
      named(a->window, "theme_fg_color", foreground(a->window, GTK_STATE_FLAG_NORMAL));
  GdkRGBA surface = sample_color(a->button, GTK_STATE_FLAG_NORMAL, window, FALSE);
  GdkRGBA field = named(a->entry, "theme_base_color",
                        sample_color(a->entry, GTK_STATE_FLAG_NORMAL, window, FALSE));
  GdkRGBA selected =
      named(a->entry, "theme_selected_bg_color",
            sample_color(a->entry, GTK_STATE_FLAG_SELECTED, field, FALSE));
  GdkRGBA selected_text = named(a->entry, "theme_selected_fg_color",
                                foreground(a->entry, GTK_STATE_FLAG_SELECTED));
  GdkRGBA border = named(a->entry, "borders",
                         sample_color(a->entry, GTK_STATE_FLAG_NORMAL, field, TRUE));
  PangoFontDescription *description = pango_font_description_from_string(font);
  double size = pango_font_description_get_size(description) / (double)PANGO_SCALE;
  if (!pango_font_description_get_size_is_absolute(description)) {
    double dpi = gdk_screen_get_resolution(gtk_widget_get_screen(a->window));
    if (dpi <= 0) {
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
  gboolean dark = (window.red * .2126 + window.green * .7152 + window.blue * .0722) <
                  (text.red * .2126 + text.green * .7152 + text.blue * .0722);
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
  color(out, "surfaceText", foreground(a->button, GTK_STATE_FLAG_NORMAL), surface, 1);
  color(out, "field", field, window, 1);
  color(
      out, "fieldText",
      named(a->entry, "theme_text_color", foreground(a->entry, GTK_STATE_FLAG_NORMAL)),
      field, 1);
  color(out, "border", border, window, 1);
  color(out, "accent", selected, window, 1);
  color(out, "accentText", selected_text, selected, 1);
  color(out, "selection", selected, window, 1);
  color(out, "selectionText", selected_text, selected, 1);
  color(out, "disabledText", foreground(a->button, GTK_STATE_FLAG_INSENSITIVE), window,
        1);
  g_string_append(out, "},\"metrics\":{");
  metrics(out, "button", a->button);
  g_string_append_c(out, ',');
  metrics(out, "field", a->entry);
  g_string_append(out, "}}}");
  ZxValue value = zx_utf8(r, out->str);
  g_string_free(out, TRUE);
  pango_font_description_free(description);
  g_free(name);
  g_free(font);
  return value;
}

static ZxValue call(ZxRuntime *r, void *state, ZxValue request) {
  char *text = zx_to_utf8(r, request);
  gboolean valid = text && !strcmp(text, "{\"op\":\"read\"}");
  g_free(text);
  return valid ? read_theme(r, state)
               : zx_utf8(r, "{\"state\":\"error\",\"error\":\"protocol\"}");
}

static void dispose(void *state) {
  Appearance *a = state;
  x11_appearance_host(NULL, NULL);
  forget_renderings(a);
  if (a->settings) {
    g_signal_handlers_disconnect_by_data(a->settings, a);
  }
  g_clear_object(&a->check);
  g_clear_object(&a->radio);
  if (a->window) {
    gtk_widget_destroy(a->window);
  }
  g_clear_object(&a->interface);
  g_free(a);
}

void zx_theme_prepare(ZxRuntime *r, void *platform) {
  (void)platform;
  Appearance *a = g_new0(Appearance, 1);
  x11_appearance_host(draw_control, a);
  zx_register_service(r, "theme", call, a, dispose);
}
