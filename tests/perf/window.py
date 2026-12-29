#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""What a frame of the window costs with 20,000 lines, 3,000 people and 80 tabs
in it, without a screen (src/fe-mayag/app/bench.hpp).

    window.py NEXCHAT [--check]

--check: exit 1 when typing, a new line, scrolling or pointing takes longer
than a frame of a 60 Hz screen (16.7 ms), median, before anything is drawn."""
import os
import subprocess
import sys
import tempfile
import time

here = os.path.dirname(os.path.abspath(__file__))
with tempfile.TemporaryDirectory() as tmp:
    port, conf = os.path.join(tmp, "port"), os.path.join(tmp, "cfg")
    os.mkdir(conf)
    with open(os.path.join(conf, "hexchat.conf"), "w") as f:
        f.write("gui_slist_skip = 1\nirc_nick1 = tester\nirc_user_name = tester\nirc_real_name = tester\nhex_text_logging = 0\nirc_logging = 0\n")
    ircd = subprocess.Popen([sys.executable, os.path.join(here, "../fake_ircd.py"), "--demo", "--caps", "message-tags", "--timeout", "240",
                             "--log", os.path.join(tmp, "log"), "--portfile", port], stdout=subprocess.DEVNULL)
    try:
        end = time.time() + 10
        while time.time() < end and not (os.path.exists(port) and open(port).read().strip()):
            time.sleep(0.05)
        out = subprocess.run([sys.argv[1], "-a", "-n", "-d", conf, f"irc://127.0.0.1:-{open(port).read().strip()}/#nexchat"],
                             env={**os.environ, "NEXCHAT_SELFTEST": "bench"}, stdout=subprocess.PIPE, text=True, timeout=200)
    finally:
        ircd.kill()
print(out.stdout, end="")
slow = []
if "--check" in sys.argv:
    for line in out.stdout.splitlines()[1:]:
        name, median = line[:24].strip(), float(line[24:33])
        if name not in ("another tab", "the window's edge pulled") and median > 16.7:
            slow.append(name)
    for name in slow:
        print("FAIL: longer than a frame:", name)
sys.exit(out.returncode or bool(slow))
