#!/usr/bin/env python3
"""Check offscreen Cairo pixels under real GTK styles, beside GTK's own; no input/capture."""
import os
from pathlib import Path
import select
import shlex
import subprocess
import tempfile

module = Path(__file__).resolve().parents[1]
sdk = module.parents[1]
env = dict(os.environ, HARMONY_DESKTOP_RECOVERY="0")
for key in ("DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "DBUS_SESSION_BUS_ADDRESS"):
    env.pop(key, None)
with tempfile.TemporaryDirectory(prefix="gtk-indicators-") as temporary:
    binaries = [Path(temporary) / name for name in ("indicator", "controls")]
    flags = shlex.split(subprocess.check_output([
        "pkg-config", "--cflags", "--libs", "gtk+-3.0", "x11"
    ], text=True))
    for binary in binaries:
        subprocess.run([
            "cc", "-std=gnu11", "-O0", "-Wall", "-Wextra", "-Werror", "-Isrc", "-Imodules/host",
            "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
            str(module / f"tests/{binary.name}.c"), *flags, "-lm", "-o", str(binary),
        ], cwd=sdk, check=True)
    with subprocess.Popen(["Xvfb", "-displayfd", "1", "-screen", "0", "100x100x24",
                           "-nolisten", "tcp"], env=env, stdout=subprocess.PIPE) as display:
        try:
            assert select.select([display.stdout], [], [], 10)[0]
            env["DISPLAY"] = ":" + display.stdout.readline().decode().strip()
            for theme in ("Adwaita", "Adwaita:dark", "HighContrast"):
                for binary in binaries:
                    subprocess.run([str(binary), theme], cwd=module,
                                   env=dict(env, GTK_THEME=theme), timeout=20, check=True)
        finally:
            display.terminate()
            display.wait(timeout=10)
