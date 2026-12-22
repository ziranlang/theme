// CSS system colors are read from a detached, hidden probe that has no app CSS.
// Match-media values are read again for each read request.
export function prepare() {
  const probe = document.createElement("div");
  probe.style.cssText =
    "all:initial;position:fixed;visibility:hidden;pointer-events:none;contain:strict;font:menu";
  document.documentElement.appendChild(probe);
  // The browser reports each change, so an app reads the colors only after one.
  // A page shown again counts too: settings without an event may have changed.
  let revision = 0;
  const listening = new AbortController();
  const changed = () => {
    revision++;
  };
  const queries = [
    "(prefers-color-scheme: dark)",
    "(forced-colors: active)",
    "(prefers-contrast: more)",
    "(prefers-reduced-motion: reduce)",
    "(pointer: coarse)"
  ].map((query) => matchMedia(query));
  for (const query of queries) {
    query.addEventListener("change", changed, { signal: listening.signal });
  }
  document.addEventListener("visibilitychange", changed, { signal: listening.signal });
  // A same-origin embedder may explicitly select a scheme for the app.
  // Chromium keeps the OS media query unchanged in same-origin frames.
  function embedderScheme(): string {
    const frame = window.frameElement;
    return frame ? getComputedStyle(frame).colorScheme : "normal";
  }
  // An embedder's scheme change has no event, so each count request compares it.
  let embedder = embedderScheme();
  function rgb(value: string): string {
    const match =
      /^rgba?\(\s*(\d+(?:\.\d+)?)\s*[, ]\s*(\d+(?:\.\d+)?)\s*[, ]\s*(\d+(?:\.\d+)?)/.exec(
        value
      );
    if (!match) {
      throw Error("Unsupported system color");
    }
    return (
      "#" +
      match
        .slice(1, 4)
        .map((channel) => Math.round(Number(channel)).toString(16).padStart(2, "0"))
        .join("")
    );
  }
  function color(name: string): string {
    probe.style.color = "";
    probe.style.color = name;
    if (!probe.style.color) {
      throw Error("Unavailable system color");
    }
    return rgb(getComputedStyle(probe).color);
  }
  return {
    call: (input: string): string => {
      try {
        const op = JSON.parse(input)?.op;
        if (op === "revision") {
          const now = embedderScheme();
          if (now !== embedder) {
            embedder = now;
            revision++;
          }
          return String(revision);
        }
        if (op !== "read") {
          return '{"state":"error","error":"protocol"}';
        }
        const scheme = embedderScheme();
        const dark =
          scheme === "dark" ||
          (scheme !== "light" && matchMedia("(prefers-color-scheme: dark)").matches);
        const highContrast =
          matchMedia("(forced-colors: active)").matches ||
          matchMedia("(prefers-contrast: more)").matches;
        probe.style.colorScheme = dark ? "dark" : "light";
        const style = getComputedStyle(probe);
        const colors = {
          window: color("Canvas"),
          text: color("CanvasText"),
          surface: color("ButtonFace"),
          surfaceContainer: color("ButtonFace"),
          surfaceRaised: color("Canvas"),
          surfaceText: color("ButtonText"),
          field: color("Field"),
          fieldText: color("FieldText"),
          border: color("ButtonBorder"),
          accent: color("Highlight"),
          accentText: color("HighlightText"),
          accentInk: color("LinkText"),
          selection: color("Highlight"),
          selectionText: color("HighlightText"),
          disabledText: color("GrayText")
        };
        // When the browser exposes the system accent, use its dedicated pair.
        if (
          CSS.supports("color", "AccentColor") &&
          CSS.supports("color", "AccentColorText")
        ) {
          colors.accent = color("AccentColor");
          colors.accentText = color("AccentColorText");
        }
        const touch = matchMedia("(pointer: coarse)").matches;
        return JSON.stringify({
          state: "ready",
          theme: {
            source: "browser",
            name: "Browser system appearance",
            mode: dark ? "dark" : "light",
            highContrast,
            reducedMotion: matchMedia("(prefers-reduced-motion: reduce)").matches,
            fontFamily: style.fontFamily,
            fontSize: parseFloat(style.fontSize),
            fontWeight: Number(style.fontWeight),
            colors,
            metrics: {
              buttonHeight: touch ? 48 : 38,
              buttonPaddingX: 14,
              buttonPaddingY: 8,
              fieldHeight: touch ? 48 : 40,
              fieldPaddingX: 12,
              fieldPaddingY: 8
            }
          }
        });
      } catch {
        return '{"state":"error","error":"unavailable"}';
      }
    },
    dispose: () => {
      listening.abort();
      probe.remove();
    }
  };
}
