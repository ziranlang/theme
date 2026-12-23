/* Offscreen toolkit drawing only: no window capture or input injection. */
#include "../gtk.c"
#include <assert.h>
#include <stdio.h>

static void check(GtkStyleContext *context, int kind, unsigned state) {
  cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 20, 20);
  cairo_t *cr = cairo_create(surface);
  gtk_style_context_set_state(context, control_flags(state));
  paint_indicator(context, cr, kind, 20, 20);
  cairo_surface_flush(surface);
  unsigned char *bytes = cairo_image_surface_get_data(surface);
  int stride = cairo_image_surface_get_stride(surface), painted = 0, opaque = 0;
  unsigned long colors[400];
  int unique = 0;
  for (int y = 0; y < 20; y++) {
    for (int x = 0; x < 20; x++) {
      uint32_t pixel;
      memcpy(&pixel, bytes + y * stride + x * 4, sizeof pixel);
      if (pixel >> 24) {
        painted++;
      }
      if ((pixel >> 24) == 255) {
        opaque++;
        unsigned long color = pixel & 0xffffff;
        int found = 0;
        for (int i = 0; i < unique; i++) {
          found |= colors[i] == color;
        }
        if (!found) {
          colors[unique++] = color;
        }
      }
    }
  }
  printf("indicator kind=%d state=%u painted=%d opaque=%d colors=%d\n", kind, state,
         painted, opaque, unique);
  fflush(stdout);
  /* Background/frame must remain visible without a mark, in every state. */
  assert(painted > 220 && opaque > 180);
  if (state & (CSS_CHECKED | CSS_INDETERMINATE)) {
    assert(unique > 1);
  }
  cairo_destroy(cr);
  cairo_surface_destroy(surface);
}

int main(void) {
  assert(gtk_init_check(NULL, NULL));
  GtkWidget *check_widget = gtk_check_button_new();
  GtkWidget *radio_widget = gtk_radio_button_new(NULL);
  GtkStyleContext *contexts[] = {
      part(gtk_widget_get_style_context(check_widget), "check", NULL),
      part(gtk_widget_get_style_context(radio_widget), "radio", NULL)};
  int kinds[] = {AppNativeCheck, AppNativeRadio};
  for (int i = 0; i < 2; i++) {
    check(contexts[i], kinds[i], CSS_ENABLED);
    check(contexts[i], kinds[i], CSS_ENABLED | CSS_CHECKED);
    check(contexts[i], kinds[i], CSS_DISABLED);
    check(contexts[i], kinds[i], CSS_DISABLED | CSS_CHECKED);
    check(contexts[i], kinds[i], CSS_ENABLED | CSS_INDETERMINATE);
    g_object_unref(contexts[i]);
  }
  gtk_widget_destroy(check_widget);
  gtk_widget_destroy(radio_widget);
  puts("PASS native GTK indicator surfaces");
  return 0;
}
