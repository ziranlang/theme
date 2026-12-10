import { native, service } from "ziran";
import type { SystemThemeResult } from "./types";

const provider = service("theme");
export const parseSystemTheme: (reply: string) => SystemThemeResult = native(
  "theme.parseSystemTheme"
);
const read: (provider: (request: string) => string | undefined) => SystemThemeResult =
  native("theme.readSystemTheme");

export function readSystemTheme(): SystemThemeResult {
  return read(provider);
}
