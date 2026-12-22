#include "services.h"
#include "platform/windows/host.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define THEMES_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes"
#define PERSONALIZE_KEY THEMES_KEY L"\\Personalize"
#define REPLY_LIMIT 16384

/* The host contract rejects replies longer than the buffer, so a full buffer
   means the theme is unreadable instead of silently truncated output. */
typedef struct {
  char text[REPLY_LIMIT + 1];
  size_t length;
  int failed;
} Reply;

static void reply_init(Reply *out) {
  out->text[0] = 0;
  out->length = 0;
  out->failed = 0;
}

static void reply_append(Reply *out, const char *text) {
  for (const char *p = text; *p; p++) {
    if (out->length >= REPLY_LIMIT) {
      out->failed = 1;
      return;
    }
    out->text[out->length++] = *p;
  }
  out->text[out->length] = 0;
}

static void reply_printf(Reply *out, const char *format, ...) {
  char chunk[512];
  va_list arguments;
  va_start(arguments, format);
  int written = vsnprintf(chunk, sizeof chunk, format, arguments);
  va_end(arguments);
  if (written < 0) {
    out->failed = 1;
    return;
  }
  size_t length = (size_t)written < sizeof chunk ? (size_t)written : sizeof chunk - 1;
  if (out->length + length > REPLY_LIMIT) {
    out->failed = 1;
    return;
  }
  memcpy(out->text + out->length, chunk, length);
  out->length += length;
  out->text[out->length] = 0;
}

static void reply_quote(Reply *out, const char *text) {
  reply_append(out, "\"");
  for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
    if (*p == '"' || *p == '\\') {
      reply_append(out, "\\");
    }
    if (*p < 32 || *p == 127) {
      reply_printf(out, "\\u%04x", *p);
    } else {
      char one[2] = {(char)*p, 0};
      reply_append(out, one);
    }
  }
  reply_append(out, "\"");
}

static void reply_color(Reply *out, const char *name, COLORREF value) {
  reply_printf(out, "\"%s\":\"#%02lx%02lx%02lx\"", name, (unsigned long)(value & 0xff),
               (unsigned long)((value >> 8) & 0xff),
               (unsigned long)((value >> 16) & 0xff));
}

static double luminance(COLORREF value) {
  return 0.2126 * (value & 0xff) + 0.7152 * ((value >> 8) & 0xff) +
         0.0722 * ((value >> 16) & 0xff);
}

static int registry_dword(const WCHAR *path, const WCHAR *name, DWORD *value) {
  DWORD data = 0;
  DWORD size = sizeof data;
  LSTATUS status =
      RegGetValueW(HKEY_CURRENT_USER, path, name, RRF_RT_REG_DWORD, NULL, &data, &size);
  if (status != ERROR_SUCCESS || size != sizeof data) {
    return 0;
  }
  *value = data;
  return 1;
}

static int high_contrast(void) {
  HIGHCONTRASTW details = {sizeof details, 0, NULL};
  if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof details, &details, 0)) {
    return 0;
  }
  return (details.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

static int reduced_motion(void) {
  BOOL animation = TRUE;
  if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animation, 0)) {
    return 0;
  }
  return animation ? 0 : 1;
}

static ZxValue unavailable(ZxRuntime *r) {
  return zx_utf8(r, "{\"state\":\"error\",\"error\":\"unavailable\"}");
}

/* Reads the active system appearance from classic Win32 state: non-client
   metrics for the message font, system parameters for contrast and motion,
   GetSysColor for the palette and the Personalize key for the mode and
   accent preference. Nothing is cached; every read reflects the desktop
   right now. */
static ZxValue read_theme(ZxRuntime *r) {
  NONCLIENTMETRICSW parameters;
  parameters.cbSize = sizeof parameters;
  if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof parameters, &parameters,
                             0)) {
    return unavailable(r);
  }
  const LOGFONTW *font = &parameters.lfMessageFont;
  char *family = zx_windows_utf8(font->lfFaceName);
  int size = font->lfHeight < 0 ? -font->lfHeight : font->lfHeight;
  int weight = font->lfWeight;
  if (weight < 100 || weight > 1000) {
    weight = 400;
  }
  if (!family || !*family || size < 1 || size > 255) {
    free(family);
    return unavailable(r);
  }
  DWORD light = 1;
  int preference = registry_dword(PERSONALIZE_KEY, L"AppsUseLightTheme", &light);
  DWORD accent = 0;
  int accented = registry_dword(PERSONALIZE_KEY, L"AccentColor", &accent);
  COLORREF window = GetSysColor(COLOR_WINDOW);
  COLORREF text = GetSysColor(COLOR_WINDOWTEXT);
  int dark = preference ? light == 0 : luminance(window) < luminance(text);
  Reply out;
  reply_init(&out);
  reply_printf(&out,
               "{\"state\":\"ready\",\"theme\":{\"source\":\"windows\",\"name\":");
  reply_quote(&out, "Windows system appearance");
  reply_printf(
      &out, ",\"mode\":\"%s\",\"highContrast\":%s,\"reducedMotion\":%s,\"fontFamily\":",
      dark ? "dark" : "light", high_contrast() ? "true" : "false",
      reduced_motion() ? "true" : "false");
  reply_quote(&out, family);
  free(family);
  reply_printf(&out, ",\"fontSize\":%d,\"fontWeight\":%d,\"colors\":{", size, weight);
  reply_color(&out, "window", window);
  reply_append(&out, ",");
  reply_color(&out, "text", text);
  reply_append(&out, ",");
  reply_color(&out, "surface", GetSysColor(COLOR_BTNFACE));
  reply_append(&out, ",");
  reply_color(&out, "surfaceContainer", GetSysColor(COLOR_BTNFACE));
  reply_append(&out, ",");
  reply_color(&out, "surfaceRaised", window);
  reply_append(&out, ",");
  reply_color(&out, "surfaceText", GetSysColor(COLOR_BTNTEXT));
  reply_append(&out, ",");
  reply_color(&out, "field", window);
  reply_append(&out, ",");
  reply_color(&out, "fieldText", text);
  reply_append(&out, ",");
  reply_color(&out, "border", GetSysColor(COLOR_3DSHADOW));
  reply_append(&out, ",");
  reply_color(&out, "accent",
              accented ? (COLORREF)(accent & 0xffffff) : GetSysColor(COLOR_HIGHLIGHT));
  reply_append(&out, ",");
  reply_color(&out, "accentText", GetSysColor(COLOR_HIGHLIGHTTEXT));
  reply_append(&out, ",");
  reply_color(&out, "accentInk",
              accented ? (COLORREF)(accent & 0xffffff) : GetSysColor(COLOR_HOTLIGHT));
  reply_append(&out, ",");
  reply_color(&out, "selection", GetSysColor(COLOR_HIGHLIGHT));
  reply_append(&out, ",");
  reply_color(&out, "selectionText", GetSysColor(COLOR_HIGHLIGHTTEXT));
  reply_append(&out, ",");
  reply_color(&out, "disabledText", GetSysColor(COLOR_GRAYTEXT));
  reply_append(&out, "},\"metrics\":{\"buttonHeight\":23,\"buttonPaddingX\":14,");
  reply_append(&out, "\"buttonPaddingY\":6,\"fieldHeight\":23,\"fieldPaddingX\":12,");
  reply_append(&out, "\"fieldPaddingY\":6}}}");
  if (out.failed) {
    return unavailable(r);
  }
  return zx_utf8(r, out.text);
}

/* Windows broadcasts appearance changes to top-level windows only, so a hidden one
   counts them. */
static unsigned revision;

static LRESULT CALLBACK watch_changes(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_SETTINGCHANGE || message == WM_THEMECHANGED ||
      message == WM_SYSCOLORCHANGE || message == WM_DWMCOLORIZATIONCOLORCHANGED) {
    revision++;
  }
  return DefWindowProcW(window, message, w, l);
}

static ZxValue read_revision(ZxRuntime *r, HWND watcher) {
  MSG message;
  while (PeekMessageW(&message, watcher, 0, 0, PM_REMOVE)) {
    DispatchMessageW(&message);
  }
  char text[16];
  snprintf(text, sizeof text, "%u", revision);
  return zx_utf8(r, text);
}

static ZxValue call(ZxRuntime *r, void *state, ZxValue request) {
  char *text = zx_to_utf8(r, request);
  int read = text && !strcmp(text, "{\"op\":\"read\"}");
  int changes = text && !strcmp(text, "{\"op\":\"revision\"}");
  free(text);
  return read      ? read_theme(r)
         : changes ? read_revision(r, state)
                   : zx_utf8(r, "{\"state\":\"error\",\"error\":\"protocol\"}");
}

static void dispose(void *state) {
  DestroyWindow(state);
}

void zx_theme_prepare(ZxRuntime *r, void *platform) {
  (void)platform;
  WNDCLASSW class = {.lpfnWndProc = watch_changes,
                     .hInstance = GetModuleHandleW(NULL),
                     .lpszClassName = L"ZiranAppearance"};
  RegisterClassW(&class);
  HWND watcher = CreateWindowExW(WS_EX_TOOLWINDOW, class.lpszClassName, L"", WS_POPUP,
                                 0, 0, 0, 0, NULL, NULL, class.hInstance, NULL);
  if (!watcher) {
    zx_error("cannot watch the system appearance");
  }
  zx_register_service(r, "theme", call, watcher, dispose);
}
