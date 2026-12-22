// A reply from a host that predates `accentInk` still gives a readable theme.
import { print } from "ziran";
import { parse_system_theme } from "../client.c";

function reply(change: (theme: any) => void): any {
  const theme: any = {
    source: "gtk",
    name: "Adwaita",
    mode: "light",
    highContrast: false,
    reducedMotion: false,
    fontFamily: "Sans",
    fontSize: 14,
    fontWeight: 400,
    colors: {
      window: "#f6f5f4",
      text: "#2e3436",
      surface: "#f6f5f4",
      surfaceContainer: "#eeedeb",
      surfaceRaised: "#ffffff",
      surfaceText: "#2e3436",
      field: "#ffffff",
      fieldText: "#2e3436",
      border: "#cdc7c2",
      accent: "#3584e4",
      accentText: "#ffffff",
      selection: "#3584e4",
      selectionText: "#ffffff",
      disabledText: "#929595"
    },
    metrics: {
      buttonHeight: 38,
      fieldHeight: 40,
      buttonPaddingX: 14,
      buttonPaddingY: 8,
      fieldPaddingX: 12,
      fieldPaddingY: 8
    }
  };
  change(theme);
  return parse_system_theme(JSON.stringify({ state: "ready", theme }));
}

function check(ok: boolean, message: string) {
  if (!ok) {
    throw new Error(message);
  }
}

const older = reply(() => {});
check(older.state === "ready", "a host without accentInk is accepted");
const same = reply((theme) => {
  theme.colors.accentInk = theme.colors.accent;
});
check(older.theme.colors.accentInk === same.theme.colors.accentInk, "ink from accent");
check(older.theme.colors.accent === "#3584e4", "the fill stays");

for (const wrong of [null, "", "blue", 3]) {
  const refused = reply((theme) => {
    theme.colors.accentInk = wrong;
  });
  check(refused.error === "protocol", "a wrong accentInk is an error");
}
const missing = reply((theme) => {
  delete theme.colors.accent;
});
check(missing.error === "protocol", "any other missing color is an error");
print("older host: ok, ink " + older.theme.colors.accentInk);
