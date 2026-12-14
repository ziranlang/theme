#include <stddef.h>
#include <ziran_value.h>

static zx_value property(zx_value object, const char *name) {
  return zxv_get(object, zxv_string(name));
}

static int object(zx_value value) {
  return zxv_equal(zxv_typeof(value), zxv_string("object")) &&
         !zxv_equal(value, zxv_null()) && !zxv_is_array(value);
}

static int equal_text(zx_value value, const char *text) {
  return zxv_equal(value, zxv_string(text));
}

static int text(zx_value value) {
  if (!zxv_is_string(value) || zxv_length(value) == 0 || zxv_length(value) > 256) {
    return 0;
  }
  for (double i = 0; i < zxv_length(value); i++) {
    double unit = zxv_char_code(value, i);
    if (unit < 32 || unit == 127) {
      return 0;
    }
  }
  return 1;
}

static int color(zx_value value) {
  if (!zxv_is_string(value) || zxv_length(value) != 7 ||
      zxv_char_code(value, 0) != '#') {
    return 0;
  }
  for (double i = 1; i < 7; i++) {
    double code = zxv_char_code(value, i);
    if (!((code >= '0' && code <= '9') || (code >= 'a' && code <= 'f') ||
          (code >= 'A' && code <= 'F'))) {
      return 0;
    }
  }
  return 1;
}

static int range(zx_value value, double minimum, double maximum) {
  if (!zxv_is_number(value)) {
    return 0;
  }
  double number = zxv_as_number(value);
  return number >= minimum && number <= maximum;
}

static zx_value result(zx_value theme, const char *error) {
  zx_value value = zxv_object();
  zxv_set(value, zxv_string("state"), zxv_string(error ? "error" : "ready"));
  zxv_set(value, zxv_string(error ? "error" : "theme"),
          error ? zxv_string(error) : theme);
  return value;
}

zx_value parse_system_theme(zx_value reply) {
  if (!zxv_is_string(reply) || zxv_length(reply) > 16384) {
    return result(zxv_undefined(), "protocol");
  }
  zx_value parsed = zxv_json_parse_safe(reply);
  zx_value value = property(parsed, "value");
  if (!zxv_truth(property(parsed, "ok")) || !object(value)) {
    return result(zxv_undefined(), "protocol");
  }
  zx_value state = property(value, "state");
  if (equal_text(state, "error") &&
      equal_text(property(value, "error"), "unavailable")) {
    return result(zxv_undefined(), "unavailable");
  }
  zx_value theme = property(value, "theme");
  if (!equal_text(state, "ready") || !object(theme)) {
    return result(zxv_undefined(), "protocol");
  }
  zx_value source = property(theme, "source"), mode = property(theme, "mode");
  zx_value colors = property(theme, "colors"), metrics = property(theme, "metrics");
  if ((!equal_text(source, "gtk") && !equal_text(source, "windows") &&
       !equal_text(source, "android") && !equal_text(source, "browser")) ||
      !text(property(theme, "name")) ||
      (!equal_text(mode, "light") && !equal_text(mode, "dark")) ||
      !equal_text(zxv_typeof(property(theme, "highContrast")), "boolean") ||
      !equal_text(zxv_typeof(property(theme, "reducedMotion")), "boolean") ||
      !text(property(theme, "fontFamily")) ||
      !range(property(theme, "fontSize"), 1, 255) ||
      !range(property(theme, "fontWeight"), 100, 1000) || !object(colors) ||
      !object(metrics)) {
    return result(zxv_undefined(), "protocol");
  }
  const char *color_names[] = {
      "window",      "text",      "surface",       "surfaceContainer", "surfaceRaised",
      "surfaceText", "field",     "fieldText",     "border",           "accent",
      "accentText",  "selection", "selectionText", "disabledText"};
  for (size_t i = 0; i < sizeof color_names / sizeof *color_names; i++) {
    if (!color(property(colors, color_names[i]))) {
      return result(zxv_undefined(), "protocol");
    }
  }
  const char *metric_names[] = {"buttonHeight",   "fieldHeight",   "buttonPaddingX",
                                "buttonPaddingY", "fieldPaddingX", "fieldPaddingY"};
  for (size_t i = 0; i < sizeof metric_names / sizeof *metric_names; i++) {
    if (!range(property(metrics, metric_names[i]), i < 2 ? 1 : 0, 255)) {
      return result(zxv_undefined(), "protocol");
    }
  }
  return result(theme, NULL);
}

zx_value read_system_theme(zx_value provider) {
  if (!equal_text(zxv_typeof(provider), "function")) {
    zxv_throw(zxv_string("theme.readSystemTheme requires a provider"));
  }
  zx_value reply = zxv_call1(provider, zxv_string("{\"op\":\"read\"}"));
  return zxv_equal(reply, zxv_undefined()) ? result(zxv_undefined(), "unavailable")
                                           : parse_system_theme(reply);
}
