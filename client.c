#include <math.h>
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

static int hex_digit(double code) {
  return (int)(code <= '9' ? code - '0' : (code >= 'a' ? code - 'a' : code - 'A') + 10);
}

static void channels(zx_value value, double *out) {
  for (int i = 0; i < 3; i++) {
    out[i] = (hex_digit(zxv_char_code(value, 1 + i * 2)) * 16 +
              hex_digit(zxv_char_code(value, 2 + i * 2))) /
             255.0;
  }
}

static double luminance(const double *rgb) {
  const double weights[] = {0.2126, 0.7152, 0.0722};
  double sum = 0;
  for (int i = 0; i < 3; i++) {
    double c = rgb[i];
    sum += weights[i] * (c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4));
  }
  return sum;
}

static double contrast(double a, double b) {
  return a > b ? (a + 0.05) / (b + 0.05) : (b + 0.05) / (a + 0.05);
}

/* The hue and HSL saturation of rgb at another lightness, in whole 8-bit steps. */
static void relight(const double *rgb, double lightness, double *out) {
  double high = fmax(rgb[0], fmax(rgb[1], rgb[2]));
  double low = fmin(rgb[0], fmin(rgb[1], rgb[2]));
  double old = 1 - fabs(high + low - 1);
  double scale = old > 0 ? (1 - fabs(2 * lightness - 1)) / old : 0;
  for (int i = 0; i < 3; i++) {
    double c = lightness + (rgb[i] - (high + low) / 2) * scale;
    out[i] = round(255 * fmin(1, fmax(0, c))) / 255;
  }
}

static zx_value hex_color(const double *rgb) {
  const char *digits = "0123456789abcdef";
  zx_value value = zxv_string("#");
  for (int i = 0; i < 3; i++) {
    int c = (int)round(rgb[i] * 255);
    value = zxv_concat(value, zxv_char(digits[c / 16]));
    value = zxv_concat(value, zxv_char(digits[c % 16]));
  }
  return value;
}

/* Move the ink's lightness, keeping its hue, by the least amount that reads at
 * 4.5:1 on every background. A palette without such a color uses its text. */
static zx_value readable_ink(zx_value colors) {
  const char *names[] = {"window", "surface", "surfaceContainer", "surfaceRaised",
                         "field"};

  enum { COUNT = sizeof names / sizeof *names };

  double backgrounds[COUNT], ink[3], next[3];
  for (int i = 0; i < COUNT; i++) {
    channels(property(colors, names[i]), next);
    backgrounds[i] = luminance(next);
  }
  channels(property(colors, "accentInk"), ink);
  double middle =
      (fmax(ink[0], fmax(ink[1], ink[2])) + fmin(ink[0], fmin(ink[1], ink[2]))) / 2;
  for (int step = 0; step <= 200; step++) {
    for (int direction = -1; direction <= 1; direction += 2) {
      double lightness = middle + direction * step / 200.0;
      if (lightness < 0 || lightness > 1) {
        continue;
      }
      relight(ink, lightness, next);
      double least = 21;
      for (int i = 0; i < COUNT; i++) {
        least = fmin(least, contrast(luminance(next), backgrounds[i]));
      }
      if (least >= 4.5) {
        return hex_color(next);
      }
    }
  }
  return property(colors, "text");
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
  /* Absent: the host predates this role, and the ink starts from the accent. */
  if (zxv_equal(property(colors, "accentInk"), zxv_undefined())) {
    zxv_set(colors, zxv_string("accentInk"), property(colors, "accent"));
  }
  const char *color_names[] = {
      "window",      "text",      "surface",   "surfaceContainer", "surfaceRaised",
      "surfaceText", "field",     "fieldText", "border",           "accent",
      "accentText",  "accentInk", "selection", "selectionText",    "disabledText"};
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
  /* What only a desktop that draws these controls itself tells. */
  zx_value placeholder = property(colors, "placeholder");
  if (!zxv_equal(placeholder, zxv_undefined()) && !color(placeholder)) {
    return result(zxv_undefined(), "protocol");
  }
  const char *switch_names[] = {"switchWidth", "switchHeight"};
  for (size_t i = 0; i < 2; i++) {
    zx_value size = property(metrics, switch_names[i]);
    if (!zxv_equal(size, zxv_undefined()) && !range(size, 1, 255)) {
      return result(zxv_undefined(), "protocol");
    }
  }
  zxv_set(colors, zxv_string("accentInk"), readable_ink(colors));
  return result(theme, NULL);
}

/* A count is all digits. Any other answer means that the host cannot count changes. */
static int count(zx_value value) {
  if (!zxv_is_string(value) || zxv_length(value) == 0) {
    return 0;
  }
  for (double i = 0; i < zxv_length(value); i++) {
    double code = zxv_char_code(value, i);
    if (code < '0' || code > '9') {
      return 0;
    }
  }
  return 1;
}

/* PREVIOUS keeps the last reply between calls. The host counts appearance changes,
 * so an unchanged count needs no read, and an equal reply keeps the same object.
 * A host that cannot count is read on every call. */
zx_value read_system_theme(zx_value provider, zx_value previous) {
  if (!equal_text(zxv_typeof(provider), "function")) {
    zxv_throw(zxv_string("theme.readSystemTheme requires a provider"));
  }
  /* Ask for the count first: a change during the read is seen on the next call. */
  zx_value revision = zxv_call1(provider, zxv_string("{\"op\":\"revision\"}"));
  if (count(revision) && zxv_equal(revision, property(previous, "revision"))) {
    return property(previous, "result");
  }
  zx_value reply = zxv_call1(provider, zxv_string("{\"op\":\"read\"}"));
  if (zxv_equal(reply, zxv_undefined())) {
    return result(zxv_undefined(), "unavailable");
  }
  if (!zxv_equal(reply, property(previous, "reply"))) {
    zxv_set(previous, zxv_string("result"), parse_system_theme(reply));
    zxv_set(previous, zxv_string("reply"), reply);
  }
  zxv_set(previous, zxv_string("revision"), revision);
  return property(previous, "result");
}

/* The desktop's font for terminals and code. Other hosts answer something else. */
zx_value system_monospace_font(zx_value provider) {
  zx_value reply = zxv_call1(provider, zxv_string("{\"op\":\"monospace\"}"));
  if (!zxv_is_string(reply) || zxv_length(reply) > 1024) {
    return zxv_undefined();
  }
  zx_value font = property(zxv_json_parse_safe(reply), "value");
  return object(font) && text(property(font, "family")) &&
                 range(property(font, "size"), 0, 255)
             ? font
             : zxv_undefined();
}

/* Whether a change of the system theme wakes the window. */
zx_value system_theme_wakes(zx_value provider) {
  return zxv_boolean(
      equal_text(zxv_call1(provider, zxv_string("{\"op\":\"wakes\"}")), "1"));
}
