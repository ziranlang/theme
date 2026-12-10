#include "zx/json.h"
#include <string.h>

static ZxValue property(ZxRuntime *r, ZxValue object, const char *name) {
  return zx_get(r, object, zx_utf8(r, name));
}

static int equal_text(ZxValue value, const char *text) {
  if (value.type != ZX_STRING || value.heap->length != strlen(text)) {
    return 0;
  }
  for (size_t i = 0; i < value.heap->length; i++) {
    if (value.heap->text[i] != (unsigned char)text[i]) {
      return 0;
    }
  }
  return 1;
}

static int text(ZxValue value) {
  if (value.type != ZX_STRING || !value.heap->length || value.heap->length > 256) {
    return 0;
  }
  for (size_t i = 0; i < value.heap->length; i++) {
    if (value.heap->text[i] < 32 || value.heap->text[i] == 127) {
      return 0;
    }
  }
  return 1;
}

static int color(ZxValue value) {
  if (value.type != ZX_STRING || value.heap->length != 7 ||
      value.heap->text[0] != '#') {
    return 0;
  }
  for (size_t i = 1; i < 7; i++) {
    unsigned code = value.heap->text[i];
    if (!((code >= '0' && code <= '9') || (code >= 'a' && code <= 'f') ||
          (code >= 'A' && code <= 'F'))) {
      return 0;
    }
  }
  return 1;
}

static int range(ZxValue value, double minimum, double maximum) {
  return value.type == ZX_NUMBER && value.number >= minimum && value.number <= maximum;
}

static ZxValue result(ZxRuntime *r, ZxValue theme, const char *error) {
  ZxValue keys[] = {zx_utf8(r, "state"), zx_utf8(r, error ? "error" : "theme")};
  ZxValue values[] = {zx_utf8(r, error ? "error" : "ready"),
                      error ? zx_utf8(r, error) : theme};
  return zx_object(r, keys, values, 2);
}

static ZxValue parse(ZxRuntime *r, ZxValue reply) {
  if (reply.type != ZX_STRING || reply.heap->length > 16384) {
    return result(r, zx_void(), "protocol");
  }
  ZxValue parsed = zx_json_parse(r, reply, 1);
  ZxValue value = property(r, parsed, "value");
  if (!zx_truth(property(r, parsed, "ok")) || value.type != ZX_OBJECT) {
    return result(r, zx_void(), "protocol");
  }
  ZxValue state = property(r, value, "state");
  if (equal_text(state, "error") &&
      equal_text(property(r, value, "error"), "unavailable")) {
    return result(r, zx_void(), "unavailable");
  }
  ZxValue theme = property(r, value, "theme");
  if (!equal_text(state, "ready") || theme.type != ZX_OBJECT) {
    return result(r, zx_void(), "protocol");
  }
  ZxValue source = property(r, theme, "source"), mode = property(r, theme, "mode");
  ZxValue colors = property(r, theme, "colors"),
          metrics = property(r, theme, "metrics");
  if ((!equal_text(source, "gtk") && !equal_text(source, "android") &&
       !equal_text(source, "browser")) ||
      !text(property(r, theme, "name")) ||
      (!equal_text(mode, "light") && !equal_text(mode, "dark")) ||
      property(r, theme, "highContrast").type != ZX_BOOLEAN ||
      property(r, theme, "reducedMotion").type != ZX_BOOLEAN ||
      !text(property(r, theme, "fontFamily")) ||
      !range(property(r, theme, "fontSize"), 1, 255) ||
      !range(property(r, theme, "fontWeight"), 100, 1000) || colors.type != ZX_OBJECT ||
      metrics.type != ZX_OBJECT) {
    return result(r, zx_void(), "protocol");
  }
  const char *color_names[] = {
      "window",      "text",      "surface",       "surfaceContainer", "surfaceRaised",
      "surfaceText", "field",     "fieldText",     "border",           "accent",
      "accentText",  "selection", "selectionText", "disabledText"};
  for (size_t i = 0; i < sizeof color_names / sizeof *color_names; i++) {
    if (!color(property(r, colors, color_names[i]))) {
      return result(r, zx_void(), "protocol");
    }
  }
  const char *metric_names[] = {"buttonHeight",   "fieldHeight",   "buttonPaddingX",
                                "buttonPaddingY", "fieldPaddingX", "fieldPaddingY"};
  for (size_t i = 0; i < sizeof metric_names / sizeof *metric_names; i++) {
    if (!range(property(r, metrics, metric_names[i]), i < 2 ? 1 : 0, 255)) {
      return result(r, zx_void(), "protocol");
    }
  }
  /* Preserve the freshly parsed object, including any additional host fields. */
  return result(r, theme, NULL);
}

static ZxValue parse_theme(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  (void)self;
  return parse(r, count ? args[0] : zx_void());
}

static ZxValue read_theme(ZxRuntime *r, ZxValue self, const ZxValue *args,
                          size_t count) {
  (void)self;
  if (count != 1 || args[0].type != ZX_FUNCTION) {
    zx_error("theme.readSystemTheme requires a provider");
  }
  ZxValue held[] = {args[0], zx_utf8(r, "{\"op\":\"read\"}"), zx_void()};
  ZxRoots root = {.parent = r->roots, .values = held, .count = 3};
  r->roots = &root;
  held[2] = zx_call(r, held[0], &held[1], 1);
  ZxValue out =
      held[2].type == ZX_VOID ? result(r, zx_void(), "unavailable") : parse(r, held[2]);
  r->roots = root.parent;
  return out;
}

void zx_theme_register(ZxRuntime *r, void *host) {
  (void)host;
  zx_register_native(r, "theme.parseSystemTheme", parse_theme);
  zx_register_native(r, "theme.readSystemTheme", read_theme);
}
