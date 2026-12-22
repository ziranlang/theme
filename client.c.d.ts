export function parse_system_theme(reply: string): unknown;

export function read_system_theme(
  provider: (request: string) => string | undefined,
  previous: object
): unknown;
