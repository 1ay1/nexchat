#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""After `meson install` on the machine itself: the desktop's caches learn of
the icon and the irc:// links. A package (DESTDIR) does this when installed."""
import os
import shutil
import subprocess
from pathlib import Path

share = Path(os.environ["MESON_INSTALL_PREFIX"], "share")
for tool, where in (("gtk-update-icon-cache -qtf", "icons/hicolor"), ("update-desktop-database -q", "applications")):
    command = tool.split()
    if not os.environ.get("DESTDIR") and shutil.which(command[0]):
        subprocess.run([*command, share / where])
