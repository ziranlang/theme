/* Counts reported GTK appearance changes: none while idle, one or more per change. */
#include "../gtk.c"
#include <assert.h>

static unsigned count(Appearance *a) {
  deliver_changes(a);
  return a->revision;
}

/* The count after changes caused by SETTING it have settled. */
static unsigned settle(Appearance *a) {
  unsigned last = count(a);
  for (int quiet = 0; quiet < 10; quiet++) {
    g_usleep(20000);
    unsigned now = count(a);
    if (now != last) {
      quiet = 0;
      last = now;
    }
  }
  return last;
}

ZxValue zx_utf8(ZxRuntime *r, const char *text) {
  (void)r;
  assert(text && *text);
  return (ZxValue){0};
}

int main(int argc, char **argv) {
  int seconds = argc > 1 ? atoi(argv[1]) : 30;
  Appearance *a = g_new0(Appearance, 1);
  read_theme(NULL, a);
  assert(a->own.window);
  read_theme(NULL, a);
  unsigned before = settle(a);
  for (int i = 0; i < seconds * 4; i++) {
    g_usleep(250000);
    read_revision(NULL, a);
  }
  assert(count(a) == before);
  const char *names[] = {"gtk-font-name", "gtk-theme-name", "gtk-enable-animations",
                         "gtk-xft-dpi", "gtk-application-prefer-dark-theme"};
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    if (i == 0) {
      g_object_set(a->settings, names[i], "Sans 17", NULL);
    } else if (i == 1) {
      g_object_set(a->settings, names[i], "HighContrast", NULL);
    } else {
      int value = 0;
      g_object_get(a->settings, names[i], &value, NULL);
      g_object_set(a->settings, names[i], i == 3 ? 120 * 1024 : !value, NULL);
    }
    unsigned after = settle(a);
    if (after == before) {
      fprintf(stderr, "%s changed without a report\n", names[i]);
      return 1;
    }
    before = after;
  }
  if (a->interface) {
    g_settings_set_string(a->interface, "color-scheme", "prefer-dark");
    g_settings_sync();
    assert(settle(a) != before);
  }
  printf("GTK appearance changes: ok, %d idle seconds without one%s\n", seconds,
         a->interface ? "" : "; no color-scheme setting here");
  dispose(a);
  return 0;
}
