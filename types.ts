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
  /** Text and icons drawn on the accent. */
  accentText: string;
  /**
   * Accent-colored text and icons drawn on the window, surfaces and fields, at
   * least 4.5:1 there. Absent in themes built by hand: `accent` is used.
   */
  accentInk?: string;
  selection: string;
  selectionText: string;
  disabledText: string;
  /** The text of an empty field that says what belongs there. Only from GTK. */
  placeholder?: string;
}

export interface ControlMetrics {
  buttonHeight: number;
  buttonPaddingX: number;
  buttonPaddingY: number;
  fieldHeight: number;
  fieldPaddingX: number;
  fieldPaddingY: number;
  /** The size of a switch that the desktop's theme draws. Only from GTK. */
  switchWidth?: number;
  switchHeight?: number;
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
