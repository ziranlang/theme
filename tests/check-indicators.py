#!/usr/bin/env python3
"""Check offscreen Cairo pixels under real light/dark GTK styles; no input/capture."""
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
    binary = Path(temporary) / "indicator"
    flags = shlex.split(subprocess.check_output([
        "pkg-config", "--cflags", "--libs", "gtk+-3.0", "x11"
    ], text=True))
    subprocess.run([
        "cc", "-std=gnu11", "-O0", "-Wall", "-Wextra", "-Werror", "-Isrc", "-Imodules/host",
        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
        str(module / "tests/indicator.c"), *flags, "-lm", "-o", str(binary),
    ], cwd=sdk, check=True)
    with subprocess.Popen(["Xvfb", "-displayfd", "1", "-screen", "0", "100x100x24",
                           "-nolisten", "tcp"], env=env, stdout=subprocess.PIPE) as display:
        try:
            assert select.select([display.stdout], [], [], 10)[0]
            env["DISPLAY"] = ":" + display.stdout.readline().decode().strip()
            for theme in ("Adwaita", "Adwaita:dark"):
                subprocess.run([str(binary)], cwd=module,
                               env=dict(env, GTK_THEME=theme), timeout=20, check=True)
        finally:
            display.terminate()
            display.wait(timeout=10)
