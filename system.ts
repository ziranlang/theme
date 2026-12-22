import { service } from "ziran";
import { parse_system_theme, read_system_theme } from "./client.c";
import type { SystemThemeResult } from "./types";

const provider = service("theme");
const previous = {};

export function parseSystemTheme(reply: string): SystemThemeResult {
  return parse_system_theme(reply) as SystemThemeResult;
}

export function readSystemTheme(): SystemThemeResult {
  return read_system_theme(provider, previous) as SystemThemeResult;
}
