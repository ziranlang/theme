import { service } from "ziran";
import {
  parse_system_theme,
  read_system_theme,
  system_monospace_font,
  system_theme_wakes
} from "./client.c";
import type { SystemThemeResult } from "./types";

const provider = service("theme");
const previous = {};

export function parseSystemTheme(reply: string): SystemThemeResult {
  return parse_system_theme(reply) as SystemThemeResult;
}

export function readSystemTheme(): SystemThemeResult {
  return read_system_theme(provider, previous) as SystemThemeResult;
}

/**
 * The font that a Linux desktop chose for terminals and code, with its size in
 * pixels, or 0 for none. Undefined on other hosts.
 */
export function systemMonospaceFont(): { family: string; size: number } | undefined {
  return system_monospace_font(provider) as
    { family: string; size: number } | undefined;
}

/** Whether a change of the system theme wakes the window. */
export function systemThemeWakes(): boolean {
  return system_theme_wakes(provider) as boolean;
}
