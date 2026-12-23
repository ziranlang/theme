/* The parts of controls that draw_control paints must be the pictures of GTK's own
 * widgets. Drawing goes to memory only: no window, capture or input. */
#include "../gtk.c"
#include <assert.h>
#include <stdio.h>

static Appearance look;
static int faults;

static cairo_surface_t *canvas(int width, int height) {
  cairo_surface_t *surface =
      cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
  cairo_t *cr = cairo_create(surface);
  gtk_render_background(gtk_widget_get_style_context(look.own.window), cr, 0, 0, width,
                        height);
  cairo_destroy(cr);
  return surface;
}

/* What GTK draws for WIDGET, alone in a window that nobody sees. */
static cairo_surface_t *theirs(GtkWidget *widget, int width, int height) {
  GtkWidget *window = gtk_offscreen_window_new();
  gtk_widget_set_size_request(widget, width, height);
  gtk_container_add(GTK_CONTAINER(window), widget);
  gtk_widget_show_all(window);
  cairo_surface_t *surface = canvas(width, height);
  cairo_t *cr = cairo_create(surface);
  gtk_widget_draw(widget, cr);
  cairo_destroy(cr);
  gtk_widget_destroy(window);
  return surface;
}

static void part_at(cairo_surface_t *surface, unsigned kind, unsigned state, int x,
                    int y, int width, int height) {
  cairo_t *cr = cairo_create(surface);
  cairo_translate(cr, x, y);
  assert(draw_control(&look, cr, width, height, (AppAppearance){kind, state}, NULL));
  cairo_destroy(cr);
}

/* At most ALLOWED thousandths of the pixels may differ by more than a rounding. */
static void compare(cairo_surface_t *a, cairo_surface_t *b, const char *name,
                    const char *theme, int allowed) {
  int width = cairo_image_surface_get_width(a),
      height = cairo_image_surface_get_height(a);
  int stride = cairo_image_surface_get_stride(a), wrong = 0, worst = 0;
  cairo_surface_flush(a);
  cairo_surface_flush(b);
  const unsigned char *p = cairo_image_surface_get_data(a),
                      *q = cairo_image_surface_get_data(b);
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      int most = 0;
      for (int i = 0; i < 4; i++) {
        most = MAX(most, abs(p[y * stride + x * 4 + i] - q[y * stride + x * 4 + i]));
      }
      wrong += most > 8;
      worst = MAX(worst, most);
    }
  }
  int fault = wrong * 1000 > allowed * width * height;
  faults += fault;
  printf("%s%s %s: %d of %d pixels differ, by %d at most\n", fault ? "FAULT " : "",
         theme, name, wrong, width * height, worst);
  if (getenv("SHOTS")) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s-%s-gtk.png", getenv("SHOTS"), theme, name);
    cairo_surface_write_to_png(a, path);
    snprintf(path, sizeof path, "%s/%s-%s-ziran.png", getenv("SHOTS"), theme, name);
    cairo_surface_write_to_png(b, path);
  }
  cairo_surface_destroy(a);
  cairo_surface_destroy(b);
}

static void check_switch(const char *theme, int on, int enabled) {
  GtkRequisition size;
  gtk_widget_get_preferred_size(look.own.toggle, NULL, &size);
  GtkWidget *toggle = gtk_switch_new();
  gtk_switch_set_active(GTK_SWITCH(toggle), on);
  gtk_widget_set_sensitive(toggle, enabled);
  cairo_surface_t *own = theirs(toggle, size.width, size.height),
                  *mine = canvas(size.width, size.height);
  part_at(mine, AppNativeSwitch,
          (on ? CSS_CHECKED : 0) | (enabled ? CSS_ENABLED : CSS_DISABLED), 0, 0,
          size.width, size.height);
  char name[64];
  snprintf(name, sizeof name, "switch-%s%s", on ? "on" : "off",
           enabled ? "" : "-disabled");
  compare(own, mine, name, theme, 0);
}

static void check_scale(const char *theme, int enabled) {
  enum { WIDTH = 224, HEIGHT = 48, KNOB = 24 };

  GtkWidget *scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1);
  gtk_scale_set_draw_value(GTK_SCALE(scale), FALSE);
  gtk_range_set_value(GTK_RANGE(scale), 40);
  gtk_widget_set_sensitive(scale, enabled);
  g_object_ref_sink(scale);
  cairo_surface_t *own = theirs(scale, WIDTH, HEIGHT), *mine = canvas(WIDTH, HEIGHT);
  int from, to;
  GdkRectangle box;
  gtk_range_get_slider_range(GTK_RANGE(scale), &from, &to);
  gtk_range_get_range_rect(GTK_RANGE(scale), &box);
  g_object_unref(scale);
  const unsigned state = enabled ? CSS_ENABLED : CSS_DISABLED;
  /* A knob of odd size lies half a pixel to the left in its box. */
  int middle = (from + to) / 2, top = box.y + (box.height - KNOB) / 2;
  int knob = from - (KNOB - (to - from)) / 2;
  part_at(mine, AppNativeRangeTrack, state, box.x, top, box.width, KNOB);
  part_at(mine, AppNativeRangeFill, state, box.x, top, middle - box.x, KNOB);
  part_at(mine, AppNativeRangeKnob, state, knob, top, KNOB, KNOB);
  /* The end of the fill lies under the knob, so only its shape can differ a little. */
  compare(own, mine, enabled ? "slider" : "slider-disabled", theme, 2);
}

static void check_progress(const char *theme) {
  enum { WIDTH = 200, HEIGHT = 12 };

  GtkWidget *bar = gtk_progress_bar_new(),
            *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(bar), 0.4);
  gtk_widget_set_valign(bar, GTK_ALIGN_CENTER);
  gtk_box_pack_start(GTK_BOX(box), bar, TRUE, TRUE, 0);
  cairo_surface_t *own = theirs(box, WIDTH, HEIGHT), *mine = canvas(WIDTH, HEIGHT);
  part_at(mine, AppNativeProgressTrack, CSS_ENABLED, 0, 0, WIDTH, HEIGHT);
  part_at(mine, AppNativeProgressFill, CSS_ENABLED, 0, 0, WIDTH * 2 / 5, HEIGHT);
  /* GTK rounds the end of the fill in its own way: two columns of pixels. */
  compare(own, mine, "progress", theme, 1000 * 2 / WIDTH);
}

static void check_button(const char *theme, unsigned kind, const char *class,
                         int enabled) {
  enum { WIDTH = 90, HEIGHT = 34 };

  GtkWidget *button = gtk_button_new();
  gtk_style_context_add_class(gtk_widget_get_style_context(button), class);
  gtk_widget_set_sensitive(button, enabled);
  cairo_surface_t *own = theirs(button, WIDTH, HEIGHT), *mine = canvas(WIDTH, HEIGHT);
  part_at(mine, kind, enabled ? CSS_ENABLED : CSS_DISABLED, 0, 0, WIDTH, HEIGHT);
  char name[64];
  snprintf(name, sizeof name, "%s%s", class, enabled ? "" : "-disabled");
  compare(own, mine, name, theme, 0);
}

/* An app makes a button as large as its text and the metrics that it's told. */
static void check_button_size(const char *theme, const char *text, const char *class) {
  GString *told = g_string_new(NULL);
  metrics(told, "button", look.own.button, gtk_bin_get_child(GTK_BIN(look.own.button)),
          0);
  int least, side, end, text_width, width, height;
  assert(sscanf(told->str,
                "\"buttonHeight\":%d,\"buttonPaddingX\":%d,\"buttonPaddingY\":%d",
                &least, &side, &end) == 3);
  g_string_free(told, TRUE);
  GtkWidget *window = gtk_offscreen_window_new();
  GtkWidget *button = gtk_button_new_with_label(text);
  if (class) {
    gtk_style_context_add_class(gtk_widget_get_style_context(button), class);
  }
  gtk_container_add(GTK_CONTAINER(window), button);
  gtk_widget_show_all(window);
  gtk_widget_get_preferred_width(button, NULL, &width);
  gtk_widget_get_preferred_height(button, NULL, &height);
  GtkLabel *label = GTK_LABEL(gtk_bin_get_child(GTK_BIN(button)));
  pango_layout_get_pixel_size(gtk_label_get_layout(label), &text_width, NULL);
  int fault = width != text_width + 2 * side || height != least;
  faults += fault;
  printf("%s%s \"%s\": %d by %d in GTK, %d by %d in an app\n", fault ? "FAULT " : "",
         theme, text, width, height, text_width + 2 * side, least);
  gtk_widget_destroy(window);
}

static cairo_surface_t *control(unsigned kind, unsigned state) {
  enum { WIDTH = 50, HEIGHT = 26 };

  cairo_surface_t *surface =
      cairo_image_surface_create(CAIRO_FORMAT_ARGB32, WIDTH, HEIGHT);
  part_at(surface, kind, state, 0, 0, WIDTH, HEIGHT);
  return surface;
}

/* A dark page on a light desktop shows what a dark desktop does, and the reverse. */
static void check_schemes(const char *theme) {
  if (strcmp(theme, "Adwaita")) {
    return;
  }
  g_unsetenv("GTK_THEME");
  const unsigned states[] = {CSS_ENABLED, CSS_ENABLED | CSS_CHECKED, CSS_DISABLED,
                             CSS_ENABLED | CSS_HOVER, CSS_ENABLED | CSS_FOCUS};
  cairo_surface_t *asked[2][AppNativeProgressFill + 1][5];
  for (int pass = 0; pass < 4; pass++) {
    int dark = pass & 1;
    g_object_set(gtk_settings_get_default(), "gtk-theme-name", "Adwaita",
                 "gtk-application-prefer-dark-theme", dark, NULL);
    settings_changed(NULL, NULL, &look);
    assert(is_dark(look.own.window) == dark);
    for (unsigned kind = AppNativeButton; kind <= AppNativeProgressFill; kind++) {
      for (int i = 0; i < 5; i++) {
        if (pass < 2) {
          asked[!dark][kind][i] =
              control(kind, states[i] | (dark ? APP_SCHEME_LIGHT : APP_SCHEME_DARK));
          continue;
        }
        char name[64];
        snprintf(name, sizeof name, "%s-page-%u-%d", dark ? "dark" : "light", kind, i);
        compare(control(kind, states[i]), asked[dark][kind][i], name, theme, 0);
      }
    }
  }
}

int main(int argc, char **argv) {
  assert(argc == 2 && gtk_init_check(NULL, NULL));
  setvbuf(stdout, NULL, _IOLBF, 0);
  create_widgets(&look.own, NULL);
  for (int enabled = 0; enabled < 2; enabled++) {
    check_switch(argv[1], 0, enabled);
    check_switch(argv[1], 1, enabled);
    check_scale(argv[1], enabled);
    check_button(argv[1], AppNativeDangerButton, GTK_STYLE_CLASS_DESTRUCTIVE_ACTION,
                 enabled);
    check_button(argv[1], AppNativePrimaryButton, GTK_STYLE_CLASS_SUGGESTED_ACTION,
                 enabled);
  }
  check_progress(argv[1]);
  check_button_size(argv[1], "Button", NULL);
  check_button_size(argv[1], "Suggested", GTK_STYLE_CLASS_SUGGESTED_ACTION);
  check_button_size(argv[1], "Flat text", GTK_STYLE_CLASS_FLAT);
  check_schemes(argv[1]);
  dispose_widgets(&look.own);
  dispose_widgets(&look.opposite);
  assert(!faults);
  puts("PASS controls look like GTK's own");
  return 0;
}
