// The desktop's font for terminals, for check-monospace.py.
import { finish } from "../../process/command";
import { systemMonospaceFont } from "../system";

function frame(): boolean {
  finish({ status: 0, output: JSON.stringify(systemMonospaceFont()) + "\n" });
  return false;
}

export default (
  <window title="Monospace font" w={200} h={100}>
    <main onFrame={frame}>Font</main>
  </window>
);
