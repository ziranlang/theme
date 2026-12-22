import { service } from "ziran";
import { parse_system_theme, read_system_theme, system_theme_wakes } from "./client.c";
import type { SystemThemeResult } from "./types";

const provider = service("theme");
const previous = {};

export function parseSystemTheme(reply: string): SystemThemeResult {
  return parse_system_theme(reply) as SystemThemeResult;
}

export function readSystemTheme(): SystemThemeResult {
  return read_system_theme(provider, previous) as SystemThemeResult;
}

/** Whether a change of the system theme wakes the window. */
export function systemThemeWakes(): boolean {
  return system_theme_wakes(provider) as boolean;
}
