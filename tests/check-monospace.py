#!/usr/bin/env python3
"""Read the desktop's font for terminals from Xfce's settings, or else GNOME's."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sdk = Path(__file__).resolve().parents[3]


def font():
    result = subprocess.run([sdk / "build/ziran-run", sys.argv[1]], check=True, timeout=20,
                            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    return json.loads(result.stdout)


if len(sys.argv) > 1:
    gnome = ["gsettings", "set", "org.gnome.desktop.interface", "monospace-font-name"]
    xfce = ["xfconf-query", "-c", "xsettings", "-p", "/Gtk/MonospaceFontName"]
    subprocess.run([*gnome, "DejaVu Sans Mono Bold 9"], check=True)
    assert font() == {"family": "DejaVu Sans Mono", "size": 12}, font()
    subprocess.run([*xfce, "-n", "-t", "string", "-s", "Noto Sans Mono 12"], check=True)
    assert font() == {"family": "Noto Sans Mono", "size": 16}, font()
    print("Desktop monospace fonts passed")
else:
    with tempfile.TemporaryDirectory(prefix="ziran-font-") as home:
        app = Path(home, "font.zx")
        subprocess.run(["make", "-s", "build/ziran-run", "build/zx-view.so", "build/zx-theme.so"],
                       cwd=sdk, check=True)
        subprocess.run([sdk / "ziran", "build", Path(__file__).with_name("monospace.tsx"),
                        "-o", app], check=True, stdout=subprocess.DEVNULL)
        env = dict(os.environ, HOME=home, XDG_CONFIG_HOME=home, GSETTINGS_BACKEND="keyfile",
                   HARMONY_DESKTOP_RECOVERY="0")
        for name in ("DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "DBUS_SESSION_BUS_ADDRESS"):
            env.pop(name, None)
        result = subprocess.run(["xvfb-run", "-a", "dbus-run-session", "--", sys.executable,
                                 __file__, app], env=env, stderr=subprocess.PIPE, text=True,
                                timeout=100)
        if result.returncode:
            sys.exit(result.stderr)
