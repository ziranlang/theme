#!/usr/bin/env python3
"""Change GTK settings on a private display and check that each change is reported."""
import os
from pathlib import Path
import select
import shlex
import subprocess
import sys
import tempfile

module = Path(__file__).resolve().parents[1]
sdk = module.parents[1]
env = dict(os.environ, HARMONY_DESKTOP_RECOVERY="0", GSETTINGS_BACKEND="memory")
for key in ("DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "DBUS_SESSION_BUS_ADDRESS",
            "GTK_THEME"):
    env.pop(key, None)
with tempfile.TemporaryDirectory(prefix="gtk-changes-") as temporary:
    binary = Path(temporary) / "changes"
    flags = shlex.split(subprocess.check_output([
        "pkg-config", "--cflags", "--libs", "gtk+-3.0", "x11"
    ], text=True))
    subprocess.run([
        "cc", "-std=gnu11", "-O0", "-Wall", "-Wextra", "-Werror", "-Isrc", "-Imodules/host",
        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
        str(module / "tests/changes.c"), *flags, "-lm", "-o", str(binary),
    ], cwd=sdk, check=True)
    with subprocess.Popen(["Xvfb", "-displayfd", "1", "-screen", "0", "100x100x24",
                           "-nolisten", "tcp"], env=env, stdout=subprocess.PIPE) as display:
        try:
            assert select.select([display.stdout], [], [], 10)[0]
            env["DISPLAY"] = ":" + display.stdout.readline().decode().strip()
            subprocess.run([str(binary), *sys.argv[1:2]], cwd=module, env=env, timeout=90,
                           check=True)
        finally:
            display.terminate()
            display.wait(timeout=10)
