# System appearance

`system.ts` reads the live platform appearance through the optional `theme`
service. Importing `types.ts` only is host independent. The provider returns
explicit `ready`, `unavailable` or malformed-protocol results. A missing host is
never reported as a synthetic light theme.

The reader and validation compile from `client.c` into portable ZX. Native,
Android and browser runners execute the same validation; the `theme` service
only supplies the platform appearance data. No native or Wasm reader provider
is required.

The shared contract includes the actual window, text, control, field, border,
accent and selection color pairs, accent-colored text, disabled text, font family/size/weight,
light/dark appearance, high contrast and reduced motion. Colors are opaque sRGB
hex values; sizes use the renderer's logical pixels. The reader validates every
field and never stores a platform object in guest code.

The provider answers two requests. `revision` returns a count of possible changes
and costs almost nothing; `read` builds the whole theme. `readSystemTheme()` asks
for the count and reads only when it moved, so an idle app never builds a theme.
A count is all digits; any other answer means that the host predates `revision`,
and then every call reads the theme.
GTK and GSettings signals, Android configuration callbacks, settings observers and
activity resumes, browser media queries and Windows broadcasts move the count.
On Linux and Android a change also wakes the window; `systemThemeWakes()` tells
whether it does. An app with `systemTheme()` from `ziran/mui` sleeps until its `due()`.
`python3 tests/check-changes.py` and `tests/changes.ts` check this.

`accent` is a fill and `accentText` is drawn on it. `accentInk` is for text and
icons in the accent color: GTK's link color, the browser's `LinkText`, the
Windows accent (or its hot-track color) and Android's accent. The reader moves
its lightness, keeping the hue, until it reaches 4.5:1 on the window, surfaces
and fields. A reply without it comes from a host that predates this role, and the
reader then starts from `accent`. `placeholder`, `switchWidth` and `switchHeight`
come only from GTK. Any other missing field, and any wrong one, is a `protocol` error.

`systemMonospaceFont()` reads the font that a Linux desktop chose for terminals and
code: the one in Xfce's settings, or else GNOME's. It is not part of the theme, so
call it when needed. Other hosts return `undefined`.

* Linux uses GTK 3 settings and computed widget styles. It follows the configured
  GTK theme, named colors and font, XSettings changes, disabled animations and
  high contrast theme names. GNOME's explicit color-scheme preference is honored
  unless `GTK_THEME` supplies an explicit toolkit override. Hidden style probes
  never create a visible GTK window. Toolkit transparency is composited against
  its actual background. GTK paints buttons, entries, dropdowns, checkboxes,
  radio indicators, switches, sliders and progress bars using the active toolkit
  styles. The shared controls expose GTK focus, disabled, hover and pressed states,
  with suggested, destructive and flat button variants. GTK initialization does not
  change numeric locale.
  Indicator marks are painted over the toolkit's background and frame so empty
  checkboxes and radio outlines remain visible. `python3 tests/check-indicators.py`
  checks offscreen Cairo pixels in light/dark GTK styles without input injection
  or window capture, and compares switches, sliders, progress bars and buttons with
  GTK's own widgets.
* Android reads the system Material attributes, font scale, high-text-contrast
  and animator-scale settings. Android 14 and above use the Material 3 system
  primary, surface and container color pairs. Android 12 and 13 use the system
  dynamic tonal palette. Controls use 48 dp minimum touch targets and 56 dp text
  fields in the shared component scope.
* Windows reads the classic Win32 state: the non-client metrics message font,
  system parameters for high contrast and client-area animation, GetSysColor
  palette roles and the Personalize registry values for the light or dark
  preference and accent color. Metrics use the classic control sizes at 96
  logical pixels per inch and colors are opaque system roles. Nothing is
  cached, so each read reflects the current desktop settings.

* Browsers expose CSS system colors, the system menu font and live media queries.
  They may restrict access to the desktop's GTK palette or accent for privacy;
  the provider reports the browser's semantic colors and pointer capabilities.
  The component scope adjusts control dimensions for touch and honors reduced
  motion. Embedded apps honor an explicit light or dark `color-scheme` on a
  same-origin iframe, including changes made while the app is open.
  Browsers that expose `AccentColor` supply its contrast pair.

The adapter in `../mui/system.ts` maps palette, type and control metrics into
shared component tokens and selects the platform stylesheet scope. Ziran
continues to own application layout, control behavior and accessibility.

```tsx
import "../../modules/mui";
import {systemTheme} from "../../modules/mui/system";
const appearance=systemTheme();
export default <window title="App" w={700} h={800}>
  <main className={appearance.className()} style={appearance.style()}
    onFrame={appearance.frame}>...</main>
</window>;
```

The frame callback checks for changes at most every 250 ms while the scope is
rendered; it avoids a reactive redraw when nothing changed. Callers can inspect
`result` for errors and `theme` for the current component mapping. An unavailable
system theme has no generated palette and its scope remains hidden instead of
silently substituting a different theme. A caller's explicit `ThemeOptions.mode`
selects a manually configured Material theme; leaving it absent follows the OS.
