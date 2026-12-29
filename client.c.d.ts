export function parse_system_theme(reply: string): unknown;

export function read_system_theme(
  provider: (request: string) => string | undefined,
  previous: object
): unknown;

export function system_monospace_font(
  provider: (request: string) => string | undefined
): unknown;

export function system_theme_wakes(
  provider: (request: string) => string | undefined
): unknown;
