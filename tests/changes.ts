// An app reads the system theme only after the host reports a change.
import { print } from "ziran";
import { read_system_theme } from "../client.c";

const colors: { [name: string]: string } = {};
for (const name of [
  "window",
  "text",
  "surface",
  "surfaceContainer",
  "surfaceRaised",
  "surfaceText",
  "field",
  "fieldText",
  "border",
  "accent",
  "accentText",
  "accentInk",
  "selection",
  "selectionText",
  "disabledText"
]) {
  colors[name] = name === "window" || name === "field" ? "#ffffff" : "#202020";
}
colors.surface = colors.surfaceContainer = colors.surfaceRaised = "#f0f0f0";

let revision = 0,
  mode = "light",
  reads = 0;

function provider(request: string): string | undefined {
  if (request === '{"op":"revision"}') {
    return String(revision);
  }
  reads++;
  return JSON.stringify({
    state: "ready",
    theme: {
      source: "gtk",
      name: "Test",
      mode,
      highContrast: false,
      reducedMotion: false,
      fontFamily: "Sans",
      fontSize: 14,
      fontWeight: 400,
      colors,
      metrics: {
        buttonHeight: 38,
        fieldHeight: 40,
        buttonPaddingX: 14,
        buttonPaddingY: 8,
        fieldPaddingX: 12,
        fieldPaddingY: 8
      }
    }
  });
}

function check(ok: boolean, message: string) {
  if (!ok) {
    throw new Error(message);
  }
}

const previous = {};
const read = () => read_system_theme(provider, previous) as any;

const first = read();
check(first.state === "ready" && first.theme.mode === "light", "first theme");
for (let i = 0; i < 120; i++) {
  check(read() === first, "an unchanged theme is the same object");
}
check(reads === 1, "120 checks without a change read nothing");

revision++;
check(read() === first && reads === 2, "an equal reply keeps the same object");

revision++;
mode = "dark";
check(read().theme.mode === "dark" && reads === 3, "a change is read at once");
check(read().theme.mode === "dark" && reads === 3, "and only once");

// A host that predates the count answers it with an error, and is always read.
const refusal = '{"state":"error","error":"protocol"}';
const older = (request: string) =>
  request === '{"op":"revision"}' ? refusal : provider(request);
const kept = {};
const start = reads;
const readsSince = () => reads - start;
const before = read_system_theme(older, kept) as any;
check(before.theme.mode === "dark" && readsSince() === 1, "an older host is read");
check(
  read_system_theme(older, kept) === before && readsSince() === 2,
  "and read again"
);
mode = "light";
const after = read_system_theme(older, kept) as any;
check(
  after.theme.mode === "light" && readsSince() === 3,
  "a change on an older host shows"
);
print("theme changes: ok");
