// Platform appearance data, independent of a renderer, app or Material theme.
export interface SystemColors {
  window: string;
  text: string;
  surface: string;
  surfaceContainer: string;
  surfaceRaised: string;
  surfaceText: string;
  field: string;
  fieldText: string;
  border: string;
  accent: string;
  accentText: string;
  selection: string;
  selectionText: string;
  disabledText: string;
}

export interface ControlMetrics {
  buttonHeight: number;
  buttonPaddingX: number;
  buttonPaddingY: number;
  fieldHeight: number;
  fieldPaddingX: number;
  fieldPaddingY: number;
}

export interface SystemTheme {
  source: "gtk" | "windows" | "android" | "browser";
  name: string;
  mode: "light" | "dark";
  highContrast: boolean;
  reducedMotion: boolean;
  fontFamily: string;
  fontSize: number;
  fontWeight: number;
  colors: SystemColors;
  metrics: ControlMetrics;
}

export type SystemThemeResult =
  | { state: "ready"; theme: SystemTheme }
  | { state: "error"; error: "unavailable" | "protocol" };
